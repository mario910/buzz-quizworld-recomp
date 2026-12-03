param([Parameter(Mandatory = $true)][string]$Package)
$ErrorActionPreference = 'Stop'
$root = Join-Path ([IO.Path]::GetTempPath()) ('buzz-launch-window-' + [guid]::NewGuid().ToString('N'))
$game = Join-Path $root 'build-files/dist'
New-Item -ItemType Directory -Path $game | Out-Null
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

    public static int Main() {
        if (GetConsoleWindow() != IntPtr.Zero) return 21;
        StartupInfo info;
        GetStartupInfo(out info);
        if ((info.Flags & 1) == 0 || info.ShowWindow != 1) return 22;
        return 0;
    }
}
"@ -OutputAssembly (Join-Path $game 'BuzzQuizWorldRecomp.exe') -OutputType ConsoleApplication

$child = Start-Process -FilePath (Join-Path $root 'BuzzSetup.exe') -ArgumentList '--launcher-play' `
    -WindowStyle Hidden -PassThru
try {
    if (-not $child.WaitForExit(15000)) { throw 'Packaged Play did not finish in time.' }
    if ($child.ExitCode -eq 21) { throw 'The packaged Play command gave the game a console window.' }
    if ($child.ExitCode -eq 22) { throw 'The packaged Play command did not give the game a normal window startup state.' }
    if ($child.ExitCode -ne 0) { throw "Packaged Play failed: $($child.ExitCode)" }
    Write-Output 'Packaged Play started the Windows game with no console and a normal window state.'
} finally {
    if (-not $child.HasExited) { Stop-Process -Id $child.Id }
}
