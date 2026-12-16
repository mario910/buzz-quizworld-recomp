param([Parameter(Mandatory = $true)][string]$Package)
$ErrorActionPreference = 'Stop'
$root = Join-Path ([IO.Path]::GetTempPath()) ('buzz-missing-sdk-' + [guid]::NewGuid().ToString('N'))
$installer = Join-Path $root 'Microsoft Visual Studio/Installer'
$vs = Join-Path $root 'Fixture Visual Studio'
$dev = Join-Path $vs 'Common7/Tools'
New-Item -ItemType Directory -Path $installer, $dev | Out-Null
# A private VS fixture exercises the packaged entry point without modifying installed tools.
Add-Type -TypeDefinition @"
using System;
public class VsWhere {
    public static void Main(string[] args) {
        int versionIndex = Array.IndexOf(args, "-version");
        string version = versionIndex >= 0 && versionIndex + 1 < args.Length ? args[versionIndex + 1] : "";
        if (Environment.GetEnvironmentVariable("BUZZ_TEST_VS2026_ONLY") == "1") {
            // This install has the default 2026 toolset but lacks the v143 component.
            if (version != "[17.0,18.0)" && !Array.Exists(args, arg => arg == "Microsoft.VisualStudio.Component.VC.14.44.17.14.x86.x64"))
                Console.WriteLine(Environment.GetEnvironmentVariable("BUZZ_TEST_VS_ROOT"));
        } else if (version == "[17.0,18.0)") {
            Console.WriteLine(Environment.GetEnvironmentVariable("BUZZ_TEST_VS_ROOT"));
        }
    }
}
"@ -OutputAssembly (Join-Path $installer 'vswhere.exe') -OutputType ConsoleApplication
@('param([string]$Arch, [string]$HostArch, [switch]$SkipAutomaticLocation)',
  # Keep SDK recovery inside the empty fixture instead of discovering the runner's installed kits.
  '$env:WindowsSdkDir = $PSScriptRoot',
  'Remove-Item Env:WindowsSDKVersion -ErrorAction SilentlyContinue') |
    Set-Content -LiteralPath (Join-Path $dev 'Launch-VsDevShell.ps1')

$previousProgramFiles = ${env:ProgramFiles(x86)}
$env:BUZZ_TEST_VS_ROOT = $vs
$log = Join-Path $root 'output.log'
$err = Join-Path $root 'error.log'
$exe = Join-Path (Resolve-Path -LiteralPath $Package).Path 'BuzzSetup.exe'
$previousData = $env:RECOMPLAUNCHER_DATA
$previousVs2026Only = $env:BUZZ_TEST_VS2026_ONLY
try {
    foreach ($case in @(
        @{ Name = 'missing vswhere'; Expected = "Visual Studio Installer's vswhere.exe is missing"; Fix = 'https://aka.ms/vs/17/release/vs_buildtools.exe' }
        @{ Name = 'missing SDK'; Vs2026Only = '0'; Expected = 'did not select a Windows SDK for the x64 build'; Fix = 'Windows 11 SDK (10.0.26100)' }
        @{ Name = 'missing v143'; Vs2026Only = '1'; Expected = 'A compatible MSVC v143 toolset was not found'; Fix = 'v14.44-17.14' }
    )) {
        $env:RECOMPLAUNCHER_DATA = Join-Path $root $case.Name
        $env:BUZZ_TEST_VS2026_ONLY = $case.Vs2026Only
        ${env:ProgramFiles(x86)} = if ($case.Name -eq 'missing vswhere') { Join-Path $root 'No VS Installer' } else { $root }
        $child = Start-Process -FilePath $exe -ArgumentList '--launcher-prepare' -WindowStyle Hidden -PassThru -Wait `
            -RedirectStandardOutput $log -RedirectStandardError $err
        $output = (Get-Content -LiteralPath $log, $err -Raw) -join "`n"
        if ($child.ExitCode -ne 1 -or $output -notmatch [regex]::Escape($case.Expected) -or $output -notmatch 'Visual Studio Installer' -or
            $output -notmatch [regex]::Escape($case.Fix) -or $output -match 'Reading the selected inputs and preparing Buzz') {
            throw "Expected an actionable $($case.Name) error before game preparation. Output: $output"
        }
        $saved = Get-Content -LiteralPath (Join-Path $env:RECOMPLAUNCHER_DATA 'logs/buzz-setup.log') -Raw
        if ($saved -notmatch [regex]::Escape($case.Expected)) {
            throw "The packaged Easy Setup $($case.Name) error was missing from the shared log folder."
        }
        Write-Output "Packaged Easy Setup reported $($case.Name) in the launcher and in its saved setup log."
    }
} finally {
    ${env:ProgramFiles(x86)} = $previousProgramFiles
    $env:RECOMPLAUNCHER_DATA = $previousData
    $env:BUZZ_TEST_VS2026_ONLY = $previousVs2026Only
}
$previousTools = $env:BUZZ_NATIVE_TOOLS
try {
    $env:BUZZ_NATIVE_TOOLS = Join-Path $root 'missing-native-tools'
    $env:RECOMPLAUNCHER_DATA = Join-Path $root 'Incomplete installation'
    $child = Start-Process -FilePath $exe -ArgumentList '--launcher-prepare' -WindowStyle Hidden -PassThru -Wait `
        -RedirectStandardOutput $log -RedirectStandardError $err
} finally {
    $env:BUZZ_NATIVE_TOOLS = $previousTools
    $env:RECOMPLAUNCHER_DATA = $previousData
}
$output = (Get-Content -LiteralPath $log, $err -Raw) -join "`n"
if ($child.ExitCode -ne 1 -or $output -notmatch 'Extract the complete BuzzSetup Windows ZIP' -or
    $output -match 'Python|Checking the Windows C\+\+ build tools') {
    throw "Expected an incomplete package diagnostic before starting a build. Output: $output"
}
Write-Output 'Packaged Easy Setup reported the missing native tools.'
