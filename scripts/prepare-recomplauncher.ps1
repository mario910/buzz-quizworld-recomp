param(
    [string]$Game = '',
    [string]$Firmware = '',
    [string]$Keys = '',
    [string]$Update = '',
    [switch]$SdkCheck
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$env:PYTHONIOENCODING = 'utf-8'
$env:BUZZ_BUILD_ACTIVITY_LOG = '1'

function Test-CurrentPreparedGame {
    if (-not $env:RECOMPLAUNCHER_DATA -or -not [IO.Path]::IsPathRooted($env:RECOMPLAUNCHER_DATA)) { return $false }
    $gameHome = Join-Path $env:RECOMPLAUNCHER_DATA 'game'
    $exe = Join-Path $gameHome 'BuzzQuizWorldRecomp.exe'
    $elf = Join-Path $gameHome 'runtime/EBOOT.elf'
    foreach ($file in @($exe, $elf, (Join-Path $gameHome 'runtime/disc/PS3_GAME/PARAM.SFO'))) {
        if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { return $false }
    }
    if (-not (Test-Path -LiteralPath (Join-Path $gameHome 'runtime/dev_flash') -PathType Container)) { return $false }
    try {
        $manifest = Get-Content -LiteralPath (Join-Path $gameHome 'game-build.json') -Raw | ConvertFrom-Json
        $bundle = Get-Content -LiteralPath (Join-Path $root 'release-sources.json') -Raw | ConvertFrom-Json
        if ($manifest.standalone -ne $true -or $manifest.renderer -ne 'vulkan' -or
            -not $manifest.source_revision -or -not $bundle.revision) { return $false }
        $installed = $bundle.game_build_fingerprints.PSObject.Properties[$manifest.source_revision].Value
        $target = $bundle.game_build_fingerprints.PSObject.Properties[$bundle.revision].Value
        if ($installed -cnotmatch '^[0-9a-f]{64}$' -or $installed -cne $target) { return $false }
        return ((Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash -eq $manifest.exe_sha256 -and
                (Get-FileHash -LiteralPath $elf -Algorithm SHA256).Hash -eq $manifest.elf_sha256)
    } catch {
        return $false
    }
}

try {
    if ($SdkCheck) {
        & (Join-Path $PSScriptRoot 'build-windows.ps1') -CheckTools
        exit 0
    }

    if (-not $Game -and (Test-CurrentPreparedGame)) {
        Write-Output 'progress 1 Already built'
        exit 0
    }

    Write-Output 'progress 0.02 Checking the Windows C++ build tools and SDK'
    # Visual Studio's developer shell imports a cmd.exe environment. Keep it
    # out of this process so player paths in the launcher environment stay intact.
    & (Join-Path $PSHOME 'powershell.exe') -NoProfile -NonInteractive -ExecutionPolicy Bypass -File $PSCommandPath -SdkCheck
    if ($LASTEXITCODE) { exit $LASTEXITCODE }

    $venv = Join-Path $root 'toolenv/Scripts/python.exe'
    $python = ''
    if (-not (Test-Path -LiteralPath $venv -PathType Leaf)) {
        $launcher = Get-Command py.exe -CommandType Application -ErrorAction SilentlyContinue
        $probe = 'import sys; assert sys.version_info >= (3, 11) and sys.maxsize > 2**32; print(sys.executable)'
        if ($launcher) {
            $candidate = & $launcher.Source -3 -c $probe
            if ($LASTEXITCODE -eq 0) { $python = ($candidate | Select-Object -Last 1) }
        }
        if (-not $python) {
            $command = Get-Command python.exe -CommandType Application -ErrorAction SilentlyContinue
            if ($command -and $command.Source -notlike '*\Microsoft\WindowsApps\*') {
                $candidate = & $command.Source -c $probe
                if ($LASTEXITCODE -eq 0) { $python = ($candidate | Select-Object -Last 1) }
            }
        }
        if (-not $python) {
            throw 'Install 64-bit Python 3.11 or newer from python.org, then retry Easy Setup.'
        }
    }

    Write-Output 'progress 0.05 Preparing the local Python build tools'
    # Setup-Buzz reuses an existing tool environment and verifies the pinned requirements.
    & (Join-Path $PSScriptRoot 'Setup-Buzz.ps1') -BuildOnly -Python $python
    $env:BUZZ_TOOL_ENV = Join-Path $root 'toolenv'
    Write-Output 'progress 0.1 Reading the selected inputs and preparing Buzz'
    $arguments = @('--recomplauncher', '--dist')
    if ($Game) { $arguments += "--game=$Game" }
    if ($Firmware) { $arguments += "--firmware=$Firmware" }
    if ($Keys) { $arguments += "--keys=$Keys" }
    if ($Update) { $arguments += "--update=$Update" }
    & $venv (Join-Path $root 'tools/prepare-game.py') @arguments
    exit $LASTEXITCODE
} catch {
    [Console]::Error.WriteLine($_.Exception.Message)
    exit 1
}
