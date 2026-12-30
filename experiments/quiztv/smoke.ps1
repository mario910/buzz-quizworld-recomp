#requires -Version 7.2
param(
    [Parameter(Mandatory)][string]$Runner,
    [Parameter(Mandatory)][string]$Elf,
    [Parameter(Mandatory)][string]$TestDisc,
    [Parameter(Mandatory)][string]$DevFlash,
    [Parameter(Mandatory)][string]$RunDirectory,
    [ValidateRange(1,300)][int]$Seconds = 55,
    [string]$BuzzerScript = '',
    [switch]$ParallelJobs,
    [switch]$Capture
)
$ErrorActionPreference = 'Stop'
if ((Get-FileHash -LiteralPath $Elf).Hash -ne '83c333d44a36f2c6fc7b3f3dcf56df2ce7899b39ea5b89170205e831f441bab9') {
    throw 'Expected the reviewed Quiz TV BCES00305 ELF.'
}
if (!(Test-Path -LiteralPath "$TestDisc/PS3_GAME/USRDIR/GAME/BCES00305") -or
    !(Test-Path -LiteralPath "$DevFlash/sys/external/flashATRAC.pic")) {
    throw 'Check the private test disc and firmware roots.'
}
$run = New-Item -ItemType Directory -Path $RunDirectory
$disc = (Resolve-Path -LiteralPath $TestDisc).Path
[void][IO.Directory]::CreateDirectory("$disc/game/BCES00305/USRDIR")
$settings = @{
    PS3_VFS_ROOT=$disc
    PS3_DEV_FLASH=(Resolve-Path -LiteralPath $DevFlash).Path
    PS3_GAMEDATA_ROOT=$run.FullName
    PS3_TITLE='Quiz TV BCES00305 smoke'
    PS3_LANG='pl'
    PS3_MUTE='1'
    PS3_VERBOSE='0'
    PS3RECOMP_FULLSCREEN='0'
    PS3RECOMP_VK_FULLSCREEN='0'
    RSX_WINDOW_BACKGROUND='1'
    PAD_NO_KEYBOARD='1'
    BUZZ_SCRIPT=$BuzzerScript
    SPU_INTERP_UNLIFTED='1'
    SPURS_JOB_ABI_MIN_IMAGE='32'
    SPURS_JOB_CACHE_ENV='1'
    SPURS_CHAIN_WORKERS='1'
    RSX_CACHE_ENV='1'
    RSX_PIPELINE_CAPACITY='1024'
    RSX_TEXTURE_CAPACITY='256'
    RSX_DRAW_CAPACITY='8192'
    RSX_VERTEX_CAPACITY='1048576'
    CULL_FLIP='1'
    RSX_TRACK_ZETA='1'
    RSX_GUEST_SAMPLERS='1'
    RSX_PIXEL_WINDOW='1'
    RSX_FLIP_BOUNDARY='1'
    GCM_FIFO_STOP_AT_FLIP='1'
}
if ($ParallelJobs) {
    $settings.SPURS_LIST_PROFILE='1'
    $settings.SPURS_JOB_LIST_WORKERS='4'
    $settings.SPURS_JOB_LIST_IMAGE='34'
    $settings.SPURS_JOB_LIST_EXTRA_IMAGES='39'
    $settings.SPURS_JOB_LS_EXCHANGE='1'
    $settings.SPURS_JOB_LS_PUBLISH='mbox'
    $settings.SPURS_POOL_SEQUENCE='1'
}
if ($Capture) {
    $settings.CELLMARK_DUMP_DIR=$run.FullName
    $settings.CELLMARK_DUMP='16'
    $settings.CELLMARK_DUMP_SKIP='750'
    $settings.CELLMARK_DUMP_EVERY='65'
    $settings.CELLMARK_DUMP_MINDRAWS='1'
}
$info = [Diagnostics.ProcessStartInfo]::new((Resolve-Path -LiteralPath $Runner).Path)
$info.ArgumentList.Add((Resolve-Path -LiteralPath $Elf).Path)
$info.WorkingDirectory=$run.FullName
$info.UseShellExecute=$false
$info.CreateNoWindow=$true
$info.WindowStyle='Hidden'
$info.RedirectStandardOutput=$true
$info.RedirectStandardError=$true
foreach ($key in @($info.Environment.Keys)) {
    if ($key -match '^(PS3|SPURS_|SPU_|BUZZ_|PAD_|RSX_|GCM_|CELLMARK_|PPU_|QUIZTV_)') {
        [void]$info.Environment.Remove($key)
    }
}
foreach ($key in $settings.Keys) { $info.Environment[$key]=$settings[$key] }
$p = [Diagnostics.Process]::Start($info)
try {
    $stdout=$p.StandardOutput.ReadToEndAsync()
    $stderr=$p.StandardError.ReadToEndAsync()
    $ended=$p.WaitForExit($Seconds * 1000)
    if (!$ended) { $p.Kill(); $p.WaitForExit() }
    $stdout.Result | Set-Content -LiteralPath "$run/guest.log"
    $stderr.Result | Set-Content -LiteralPath "$run/runtime.log"
    Select-String -LiteralPath "$run/runtime.log" -Pattern '^\[quiztv\]|dispatch MISS|UNRESOLVED NID' |
        ForEach-Object Line
    if ($ended) { throw "Early exit with code $($p.ExitCode)" }
    if ($stderr.Result -notmatch 'inflate jobs=[1-9]') { throw 'No completed inflate jobs' }
} finally {
    if (!$p.HasExited) { $p.Kill() }
    $p.Dispose()
}
