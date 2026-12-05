param([Parameter(Mandatory = $true)][string]$Package)
$ErrorActionPreference = 'Stop'
$root = Join-Path ([IO.Path]::GetTempPath()) ('buzz-missing-sdk-' + [guid]::NewGuid().ToString('N'))
$installer = Join-Path $root 'Microsoft Visual Studio/Installer'
$vs = Join-Path $root 'Fixture Visual Studio'
$dev = Join-Path $vs 'Common7/Tools'
New-Item -ItemType Directory -Path $installer, $dev | Out-Null
# A private VS fixture exercises the actual packaged entry point without removing a real SDK.
Add-Type -TypeDefinition @"
using System;
public class VsWhere {
    public static void Main() {
        Console.WriteLine(Environment.GetEnvironmentVariable("BUZZ_TEST_VS_ROOT"));
    }
}
"@ -OutputAssembly (Join-Path $installer 'vswhere.exe') -OutputType ConsoleApplication
@('param([string]$Arch, [string]$HostArch, [switch]$SkipAutomaticLocation)',
  'Remove-Item Env:WindowsSdkDir, Env:WindowsSDKVersion -ErrorAction SilentlyContinue') |
    Set-Content -LiteralPath (Join-Path $dev 'Launch-VsDevShell.ps1')

${env:ProgramFiles(x86)} = $root
$env:BUZZ_TEST_VS_ROOT = $vs
$log = Join-Path $root 'output.log'
$err = Join-Path $root 'error.log'
$exe = Join-Path (Resolve-Path -LiteralPath $Package).Path 'BuzzSetup.exe'
$previousData = $env:RECOMPLAUNCHER_DATA
$managed = Join-Path $root 'Launcher data'
try {
    $env:RECOMPLAUNCHER_DATA = $managed
    $child = Start-Process -FilePath $exe -ArgumentList '--launcher-prepare' -WindowStyle Hidden -PassThru -Wait `
        -RedirectStandardOutput $log -RedirectStandardError $err
} finally {
    $env:RECOMPLAUNCHER_DATA = $previousData
}
$output = (Get-Content -LiteralPath $log, $err -Raw) -join "`n"
if ($child.ExitCode -ne 1 -or $output -notmatch 'did not select a Windows SDK for the x64 build' -or
    $output -notmatch 'Visual Studio Installer' -or $output -notmatch 'Windows 11 SDK \(10\.0\.26100\)' -or
    $output -match 'Preparing the local Python build tools') {
    throw "Expected an actionable SDK error before Python or game preparation. Output: $output"
}
$saved = Get-Content -LiteralPath (Join-Path $managed 'logs/buzz-setup.log') -Raw
if ($saved -notmatch 'did not select a Windows SDK for the x64 build') {
    throw 'The packaged Easy Setup error was missing from the shared log folder.'
}
Write-Output 'Packaged Easy Setup reported the missing SDK in the launcher and in its saved setup log.'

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
