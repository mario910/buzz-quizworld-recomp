$ErrorActionPreference = 'Stop'
if (-not [Environment]::UserInteractive) {
    Write-Output 'SDK installation offers require an interactive Windows session; skipping the consent fixture.'
    return
}
$root = Join-Path ([IO.Path]::GetTempPath()) ('buzz-sdk-recovery-' + [guid]::NewGuid().ToString('N'))
$installer = Join-Path $root 'Microsoft Visual Studio/Installer'
$dev = Join-Path $root 'Common7/Tools'
$call = Join-Path $root 'sdk-install.log'
New-Item -ItemType Directory -Path $installer, $dev | Out-Null
$env:BUZZ_TEST_SDK_ROOT = $root
$env:PATH = "$root;$env:PATH"
${env:ProgramFiles(x86)} = $root
Add-Type -OutputAssembly (Join-Path $installer 'vswhere.exe') -OutputType ConsoleApplication -TypeDefinition @"
using System;
public class FixtureLocator {
    public static void Main() { Console.WriteLine(Environment.GetEnvironmentVariable("BUZZ_TEST_SDK_ROOT")); }
}
"@
Add-Type -OutputAssembly (Join-Path $root 'winget.exe') -OutputType ConsoleApplication -TypeDefinition @"
using System;
using System.IO;
public class FixtureWinGet {
    public static int Main(string[] args) {
        string root = Environment.GetEnvironmentVariable("BUZZ_TEST_SDK_ROOT");
        File.AppendAllText(Path.Combine(root, "sdk-install.log"), String.Join(" ", args) + Environment.NewLine);
        if (Environment.GetEnvironmentVariable("WindowsSDKVersion") != null) return 94;
        string mode = Environment.GetEnvironmentVariable("BUZZ_TEST_SDK_MODE");
        if (mode == "WinGet error") return 7;
        if (mode == "Missing files after install") return 0;
        foreach (string file in new [] { "Include/10.0.22621.0/um/Windows.h", "Include/10.0.22621.0/ucrt/stdio.h",
            "Lib/10.0.22621.0/um/x64/kernel32.lib", "Lib/10.0.22621.0/ucrt/x64/ucrt.lib",
            "bin/10.0.22621.0/x64/rc.exe", "bin/10.0.22621.0/x64/mt.exe" }) {
            string target = Path.Combine(root, file);
            Directory.CreateDirectory(Path.GetDirectoryName(target));
            File.WriteAllText(target, "");
        }
        return 0;
    }
}
"@
Add-Type -TypeDefinition @"
using System;
namespace System.Windows.Forms {
    public enum DialogResult { Yes, No }
    public static class MessageBox {
        public static DialogResult Show(string message, string title, string buttons, string icon, string defaultButton, string desktop) {
            if (defaultButton != "Button2" || !message.Contains("incomplete Windows SDK 10.0.26100.0") ||
                !message.Contains("kernel32.lib") || !message.Contains("Windows 11 SDK (10.0.22621)") ||
                !message.Contains("Free space")) throw new Exception(message);
            string mode = Environment.GetEnvironmentVariable("BUZZ_TEST_SDK_MODE");
            if (mode == "Decline") return DialogResult.No;
            if (mode == "No offer" || mode == "Reuse") throw new Exception("Unexpected installation offer.");
            return DialogResult.Yes;
        }
    }
}
"@
@'
param([string]$Arch, [string]$HostArch, [switch]$SkipAutomaticLocation)
$env:WindowsSdkDir = $env:BUZZ_TEST_SDK_ROOT
$env:WindowsSDKVersion = '10.0.26100.0'
$env:VCToolsVersion = '14.44.0'
'@ | Set-Content -LiteralPath (Join-Path $dev 'Launch-VsDevShell.ps1')
function Add-Type { param([string]$AssemblyName) }
function Import-Module {
    param([string]$Name)
    if ($Name -notlike '*Microsoft.VisualStudio.DevShell.dll') { throw "Unexpected module: $Name" }
}
function Enter-VsDevShell {
    param([string]$VsInstallPath, [string]$Arch, [string]$HostArch, [switch]$SkipAutomaticLocation, [string]$DevCmdArguments)
    if ($env:WindowsSDKVersion -or $DevCmdArguments -ne '-winsdk=10.0.22621.0') { throw 'Expected a fresh x64 SDK selection.' }
    $env:WindowsSdkDir = $env:BUZZ_TEST_SDK_ROOT
    $env:WindowsSDKVersion = '10.0.22621.0'
    $env:VCToolsVersion = '14.44.0'
    $env:PATH = "$(Join-Path $env:WindowsSdkDir 'bin/10.0.22621.0/x64');$env:PATH"
}
$script = Join-Path (Split-Path -Parent $PSScriptRoot) 'scripts/build-windows.ps1'
foreach ($case in @(
    @{ Name = 'No offer'; Error = 'selected incomplete Windows SDK' }
    @{ Name = 'Decline'; Error = 'In Visual Studio Installer' }
    @{ Name = 'WinGet error'; Error = 'exit code 7'; Installs = $true }
    @{ Name = 'Missing files after install'; Error = 'installation finished, but the SDK check still failed'; Installs = $true }
    @{ Name = 'Install'; Installs = $true }
    @{ Name = 'Reuse' }
)) {
    $env:BUZZ_TEST_SDK_MODE = $case.Name
    Remove-Item -LiteralPath $call -ErrorAction SilentlyContinue
    Remove-Item Env:WindowsSDKVersion, Env:WindowsSDKLibVersion, Env:WindowsSdkDir, Env:UniversalCRTSdkDir, Env:UCRTVersion -ErrorAction SilentlyContinue
    $failure = $null
    try {
        $output = & $script -CheckTools -OfferBuildTools:($case.Name -ne 'No offer')
    } catch {
        $failure = $_
    }
    if ($case.Error) {
        if ("$failure" -notlike "*$($case.Error)*") { throw "Expected $($case.Error); received $failure" }
    } elseif ($failure -or "$output" -notmatch 'Windows SDK selected by Visual Studio: 10\.0\.22621\.0') {
        throw "SDK check did not succeed: $failure $output"
    }
    if ($case.Installs) {
        $commands = @(Get-Content -LiteralPath $call)
        if ($commands.Count -ne 1 -or $commands[0] -ne 'install --exact --source winget --disable-interactivity --id Microsoft.WindowsSDK.10.0.22621 --no-upgrade --override /q /norestart /features OptionId.DesktopCPPx64') {
            throw "Expected one SDK-only install, received: $commands"
        }
    } elseif (Test-Path -LiteralPath $call) {
        throw "Unexpected install in $($case.Name)."
    }
    Write-Output "SDK recovery passed: $($case.Name)"
}
