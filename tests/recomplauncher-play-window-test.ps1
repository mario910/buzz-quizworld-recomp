param([Parameter(Mandatory = $true)][string]$Package)
$ErrorActionPreference = 'Stop'
$root = Join-Path ([IO.Path]::GetTempPath()) ('buzz-launch-window-' + [guid]::NewGuid().ToString('N'))
$game = Join-Path $root 'build-files/dist'
New-Item -ItemType Directory -Path $game | Out-Null
Set-Content -LiteralPath (Join-Path $root 'build-files/release-sources.json') -Value '{}'
$packageRoot = (Resolve-Path -LiteralPath $Package).Path
foreach ($name in 'BuzzSetup.exe', 'BuzzPrepare.exe', 'Qt6Core.dll', 'Qt6Gui.dll', 'Qt6Widgets.dll', 'Qt6Network.dll') {
    Copy-Item -LiteralPath (Join-Path $packageRoot $name) -Destination $root
}
# The probe runs where the real game would. It checks Win32 startup state
# without opening a window or requiring disc, firmware, or graphics hardware.
Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public class GameLaunchProbe {
    [StructLayout(LayoutKind.Sequential)]
    struct StartupInfo {
        public uint Size;
        public IntPtr Reserved, Desktop, Title;
        public uint X, Y, XSize, YSize, XCount, YCount, Fill, Flags;
        public ushort ShowWindow, ReservedSize;
        public IntPtr ReservedBytes, Input, Output, Error;
    }

    [DllImport("kernel32.dll")]
    static extern IntPtr GetConsoleWindow();

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
    static extern void GetStartupInfo(out StartupInfo info);

    public static int Main(string[] args) {
        if (GetConsoleWindow() != IntPtr.Zero) return 21;
        if (!String.Equals(AppDomain.CurrentDomain.BaseDirectory.TrimEnd('\\'),
                           Environment.CurrentDirectory, StringComparison.OrdinalIgnoreCase)) return 23;
        StartupInfo info;
        GetStartupInfo(out info);
        if ((info.Flags & 1) == 0 || info.ShowWindow != 1) return 22;
        if (args.Length == 0) return 0;
        // A distinct exit code also checks that the launcher receives the game's status.
        return args.Length == 1 && args[0] == "game file.elf" ? 37 : 24;
    }
}
"@ -OutputAssembly (Join-Path $game 'BuzzQuizWorldRecomp.exe') -OutputType ConsoleApplication

function Test-Play([string]$layout, [string]$arguments = '--launcher-play', [int]$expectedExit = 0) {
    $options = @{}
    if ($arguments) { $options.ArgumentList = $arguments }
    $child = Start-Process -FilePath (Join-Path $root 'BuzzSetup.exe') @options -WindowStyle Hidden -PassThru
    try {
        if (-not $child.WaitForExit(15000)) { throw 'Packaged Play did not finish in time.' }
        if ($child.ExitCode -eq 21) { throw 'The packaged Play command gave the game a console window.' }
        if ($child.ExitCode -eq 22) { throw 'The packaged Play command did not give the game a normal window startup state.' }
        if ($child.ExitCode -eq 23) { throw 'The packaged Play command used the wrong working directory.' }
        if ($child.ExitCode -ne $expectedExit) { throw "Packaged Play failed for ${layout}: $($child.ExitCode)" }
        Write-Output "Packaged Play launched the $layout game with no console and a normal window state."
    } finally {
        if (-not $child.HasExited) { Stop-Process -Id $child.Id }
    }
}

$previousData = $env:RECOMPLAUNCHER_DATA
$previousLauncher = $env:RECOMPLAUNCHER
$previousMode = $env:RECOMPLAUNCHER_MODE
try {
    Remove-Item Env:RECOMPLAUNCHER_DATA -ErrorAction SilentlyContinue
    Test-Play 'legacy'
    $portable = Join-Path $root 'game'
    Move-Item -LiteralPath $game -Destination $portable
    Test-Play 'standalone'
    $env:RECOMPLAUNCHER_DATA = Join-Path $root 'recompdata'
    New-Item -ItemType Directory -Path $env:RECOMPLAUNCHER_DATA | Out-Null
    Move-Item -LiteralPath $portable -Destination (Join-Path $env:RECOMPLAUNCHER_DATA 'game')
    Test-Play 'managed'
    $env:RECOMPLAUNCHER = '1'
    $env:RECOMPLAUNCHER_MODE = 'desktop'
    Test-Play 'saved setup executable' '--no-gui'
    Test-Play 'legacy Play command with launcher switch' '--launcher-play --no-gui'
    Test-Play 'game argument after launcher switch' '--no-gui "game file.elf"' 37
    $env:RECOMPLAUNCHER_MODE = 'bigpicture'
    Test-Play 'Big Picture without arguments' ''
} finally {
    $env:RECOMPLAUNCHER_DATA = $previousData
    $env:RECOMPLAUNCHER = $previousLauncher
    $env:RECOMPLAUNCHER_MODE = $previousMode
}
