# Test profile -> compiler parameter compatibility, without game data/building.
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$toolEnvironment = if ($env:BUZZ_TOOL_ENV) { $env:BUZZ_TOOL_ENV } else { Join-Path $root 'toolenv' }
$python=Join-Path $toolEnvironment 'Scripts\python.exe'
Push-Location $root
try {
    $plans=& $python -c 'import json; from launcher.game_profiles import PROFILES; print(json.dumps({p.key:p.compiler_options() for p in PROFILES}))'
    if($LASTEXITCODE){throw 'Profile query failed'}
    $command=Get-Command (Join-Path $root 'scripts/build-windows.ps1')
    # Exercise the actual PowerShell parameter binding without game data or a compiler.
    $fixture=Join-Path ([IO.Path]::GetTempPath()) ("buzz-profile-"+[guid]::NewGuid().ToString('N'))
    $savedPath=$env:PATH
    $savedTools=$env:BUZZ_TOOL_ENV
    try {
        New-Item -ItemType Directory "$fixture/scripts","$fixture/tools" | Out-Null
        $build=Join-Path $fixture 'scripts/build-windows.ps1'
        Copy-Item -LiteralPath $command.Path -Destination $build
        $env:BUZZ_TOOL_ENV=$toolEnvironment
        foreach ($plan in ($plans | ConvertFrom-Json).PSObject.Properties) {
            $options = $plan.Value | ConvertTo-Json -Compress
            Set-Content "$fixture/tools/verify-game.py" "print('$options')" -Encoding ascii
            $normal=& $build -Standalone -PrintBuildPlan | ConvertFrom-Json
            if (!$normal.DesktopOptimizations -or !$normal.VulkanExperimental) {
                throw "Missing desktop defaults for $($plan.Name)"
            }
            foreach ($property in $plan.Value.PSObject.Properties) {
                $name=$property.Name
                if ($property.Value -isnot [bool] -or !$command.Parameters.ContainsKey($name) -or
                    $command.Parameters[$name].ParameterType -ne [System.Management.Automation.SwitchParameter]) {
                    throw "Invalid compiler switch for $($plan.Name): $name"
                }
                if ($normal.$name -ne $property.Value) { throw "Missing default for $($plan.Name): $name" }
            }
        }
        $overrides=& $build -VulkanExperimental:$false -StageF:$false -PrintBuildPlan | ConvertFrom-Json
        if ($overrides.StageF -or $overrides.VulkanExperimental -or !$overrides.NativeImage40) { throw 'Explicit override lost' }
        Set-Content "$fixture/tools/verify-game.py" 'raise SystemExit(1)' -Encoding ascii
        $failed=$false
        try { & $build -PrintBuildPlan } catch { $failed=$true }
        if (!$failed) { throw 'Invalid game silently accepted' }
        foreach ($mode in 'Research','ReferenceOnly','CheckTools') {
            $switches=@{$mode=$true}
            $raw=& $build @switches -PrintBuildPlan | ConvertFrom-Json
            if ($raw.StageF -or $raw.NativeImage40 -or $raw.DesktopOptimizations) { throw "Unexpected profile in $mode" }
        }
    } finally {
        $env:PATH=$savedPath
        $env:BUZZ_TOOL_ENV=$savedTools
        foreach ($file in 'scripts/build-windows.ps1','tools/verify-game.py','scripts','tools','') {
            Remove-Item -LiteralPath (Join-Path $fixture $file) -ErrorAction SilentlyContinue
        }
    }
    'PASS: verified desktop defaults, overrides, validation and research builds.'
} finally {Pop-Location}
