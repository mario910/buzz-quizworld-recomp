#requires -Version 7.2
param(
    [Parameter(Mandatory)][string]$Runner,
    [Parameter(Mandatory)][string]$Elf,
    [Parameter(Mandatory)][string]$TestDisc,
    [Parameter(Mandatory)][string]$DevFlash,
    [Parameter(Mandatory)][string]$RunDirectory,
    [ValidateRange(1,3600)][int]$Seconds = 55,
    [string]$BuzzerScript = '',
    [switch]$Interactive,
    [switch]$MenuTest,
    [switch]$TestMailbox,
    [switch]$ParallelJobs = $true,
    [switch]$ParallelLists = $true,
    [switch]$DmaWake,
    [ValidateRange(0,2)][int]$Geometry = 1,
    [ValidateRange(0,2)][int]$Animation = 1,
    [ValidateRange(0,2)][int]$Aux = 1,
    [switch]$Vulkan,
    [switch]$SplitPresent = $true,
    [switch]$BatchTransfers = $true,
    [switch]$GeometryDriver = $true,
    [switch]$LeanDma = $true,
    [switch]$DeferFences,
    [switch]$EarlySubmit = $true,
    [switch]$MixedGeometry = $true,
    [ValidateRange(0,2)][int]$Video = 1,
    [switch]$CheckEntries,
    [switch]$NativePackets = $true,
    [switch]$CompletionPoll,
    [switch]$HostSchedule,
    [switch]$SkinSimd,
    [switch]$FastDescriptors,
    [switch]$ParkRetry = $true,
    [switch]$GcmNotify = $true,
    [switch]$WideTextureKey,
    [switch]$FrameTimes,
    [switch]$FrameProfile,
    [switch]$JobProfile,
    [ValidateRange(0,3599)][int]$TraceStart = 0,
    [ValidateRange(0,60)][int]$TraceSeconds = 0,
    [switch]$SampleFrames,
    [ValidateRange(0,1)][int]$Jobs = 1,
    [ValidateRange(0,2)][int]$Locals = 1,
    [switch]$Capture
)
$ErrorActionPreference = 'Stop'
if ($TraceSeconds -and $TraceStart + $TraceSeconds -ge $Seconds) {
    throw 'Leave time after the trace for the SDK to write the capture.'
}
if (($FrameTimes -or $SampleFrames -or $FrameProfile -or $JobProfile -or $TraceSeconds) -and (!$Vulkan -or $Interactive)) {
    throw 'Frame timing and sampling require a timed Vulkan run.'
}
if ($Locals -eq 2 -and ($Geometry -ne 1 -or $Animation -ne 1)) {
    throw 'Check locals with -Geometry 1 -Animation 1. Run arithmetic comparisons separately.'
}
if ((Get-FileHash -LiteralPath $Elf).Hash -ne '83c333d44a36f2c6fc7b3f3dcf56df2ce7899b39ea5b89170205e831f441bab9') {
    throw 'Expected the reviewed Quiz TV BCES00305 ELF.'
}
if (!(Test-Path -LiteralPath "$TestDisc/PS3_GAME/USRDIR/GAME/BCES00305") -or
    !(Test-Path -LiteralPath "$DevFlash/sys/external/flashATRAC.pic")) {
    throw 'Check the private test disc and firmware roots.'
}
if ($MenuTest -and (!$Vulkan -or $Interactive -or $Seconds -lt 15)) {
    throw 'The menu test needs a timed Vulkan run of at least 15 seconds.'
}
if ($Interactive) {
    # Keep profiles and paired phones across runs. Never truncate earlier logs.
    $run = [IO.Directory]::CreateDirectory($ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($RunDirectory))
} else {
    if (Test-Path -LiteralPath $RunDirectory) { throw 'Use an empty new path for a timed test.' }
    $run = New-Item -ItemType Directory -Path $RunDirectory
}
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
    BUZZ_IMAGE7=[string]$Video
    QUIZTV_LOCALS=[string]$Locals
    QUIZTV_JOBS=[string]$Jobs
    SPURS_GUARD_POLL_ONLY='0'
    SPURS_JTS_WAKE='1'
    SPURS_JTS_DMA_WAKE='1'
    QUIZTV_GEOMETRY=[string]$Geometry
    QUIZTV_AUX=[string]$Aux
    QUIZTV_ANIMATION=[string]$Animation
    SPU_INTERP_UNLIFTED='1'
    SPURS_JOB_ABI_MIN_IMAGE='32'
    SPURS_JOB_CACHE_ENV='1'
    SPURS_CHAIN_WORKERS='1'
    SPURS_POOL_SPIN_US='50'
    PS3_USLEEP_TIMER_TAIL_US='150'
    PS3_SHORT_SLEEP_SPIN_US='10'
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
    GCM_STRICT_PARK='1'
    GCM_FIFO_STOP_AT_FLIP='1'
}
$settings.QUIZTV_DRIVER = if ($GeometryDriver) { '1' } else { '0' }
$settings.BUZZ_SPU_JOB_RETURN = $settings.QUIZTV_DRIVER
if (!$LeanDma) { $settings.SPU_DMA_FULL='1' }
if ($Vulkan) {
    $settings.QUIZTV_DEFER_FENCES = if ($DeferFences) { '1' } else { '0' }
    $settings.QUIZTV_EARLY_SUBMIT = if ($EarlySubmit) { '1' } else { '0' }
    if (!$Interactive) { $settings.PS3RECOMP_VK_PROFILE='1' }
    $settings.QUIZTV_BATCH_TRANSFERS = if ($BatchTransfers) { '1' } else { '0' }
    # Interactive ImGui and Win32 input share the window thread.
    $settings.QUIZTV_PRESENT_THREAD = if ($SplitPresent -and !$Interactive -and !$MenuTest) { '1' } else { '0' }
    $settings.PS3RECOMP_VK_WINDOW='1'
    $settings.PS3RECOMP_VK_GUEST_PROGRAMS='1'
    $settings.PS3RECOMP_RSX_ENGINE='dispatch'
    $settings.QUIZTV_GCM_NOTIFY = if ($GcmNotify -and !$DmaWake) { '1' } else { '0' }
    if ($DmaWake) { $settings.QUIZTV_DMA_WAKE='1' }
    $settings.PS3RECOMP_GCM_PPU_PUT_KICK='1'
    $settings.PS3RECOMP_GCM_SPU_PUT_KICK='1'
    if ($JobProfile) { $settings.SPURS_JOB_PHASEPROF='1' }
    if ($FrameProfile -or $JobProfile) {
        $FrameTimes=$true
        $settings.QUIZTV_FRAME_PROFILE='1'
        $settings.PS3_POLLTOP='5'
        $settings.PS3RECOMP_RSX_ENGINE_PROFILE='1'
    }
    $settings.QUIZTV_COMPLETION_POLL = if ($CompletionPoll) { '1' } else { '0' }
    $settings.QUIZTV_HOST_SCHEDULE = if ($HostSchedule) { '1' } else { '0' }
    $settings.QUIZTV_SKIN_SIMD = if ($SkinSimd) { '1' } else { '0' }
    $settings.QUIZTV_FAST_DESCRIPTORS = if ($FastDescriptors) { '1' } else { '0' }
    $settings.QUIZTV_PACKETS = if ($NativePackets) { '1' } else { '0' }
    $settings.QUIZTV_PARK_RETRY = if ($ParkRetry) { '1' } else { '0' }
    $settings.PS3RECOMP_ENG_PROGRAM_PAIR_ONCE='1'
    $settings.PS3RECOMP_ENG_VERTEX_BULK='1'
    $settings.PS3RECOMP_ENG_TEXTURE_ROWS='1'
    if ($WideTextureKey) { $settings.QUIZTV_TEXTURE_KEY='1' }
    $settings.PS3RECOMP_VK_DRAW_BATCH='512'
    $settings.PS3RECOMP_VK_DRAW_RING='1'
    $settings.PS3RECOMP_VK_DRAW_PASSES='1'
    $settings.PS3RECOMP_VK_DRAW_CLEARS='1'
    $settings.PS3RECOMP_VK_DRAW_ASYNC='1'
    $settings.PS3RECOMP_VK_PRESENT_MODE='mailbox'
    $settings.PS3RECOMP_VK_PRESENT_READBACK='0'
    $settings.PS3RECOMP_VK_TEXTURE_REUSE='1'
}
if ($Interactive) { $settings.PS3_TITLE = "Quiz TV BCES00305" }
if ($MenuTest) { $settings.BUZZ_PC_MENU_TEST='tabs' }
if ($TestMailbox) { $settings.BUZZ_TEST_INPUT_FILE = "$($run.FullName)/input.txt" }
if ($ParallelJobs) {
    $settings.QUIZTV_MIXED_GEOMETRY = if ($MixedGeometry) { '1' } else { '0' }
    $settings.SPURS_MERGE_READY_LISTS='1'
    $settings.SPURS_MERGE_EXTRA_IMAGES='39'
    $settings.SPURS_JOB_LIST_WORKERS='4'
    $settings.SPURS_JOB_LIST_IMAGE='34'
    # Only homogeneous lists may use these additional images.
    # Keep cross-list merging restricted to geometry.
    $settings.SPURS_JOB_LIST_EXTRA_IMAGES = if ($ParallelLists) { '39,32,36,37' } else { '39' }
    $settings.SPURS_JOB_LS_EXCHANGE='1'
    $settings.SPURS_JOB_LS_PUBLISH='mbox'
    $settings.SPURS_POOL_SEQUENCE='1'
}
if ($TraceSeconds) {
    $settings.PS3_FTRACE = "${TraceStart}:${TraceSeconds}:$($run.FullName)/dependencies.trace"
    $settings.PS3_FTRACE_MIN_US = '10'
}
if ($CheckEntries) { $settings.SPU_INTERP_ENTRIES='1' }
if ($FrameTimes) { $settings.QUIZTV_FRAME_TIMES='1' }
if ($SampleFrames) {
    $settings.PS3RECOMP_VK_DUMP="$($run.FullName)/frame.ppm"
    $settings.PS3RECOMP_VK_DUMP_ONCE_AT_MS='3000'
    $settings.QUIZTV_SAMPLE_FRAMES='1'
} elseif ($Capture -and $Vulkan) {
    $settings.PS3RECOMP_VK_DUMP="$($run.FullName)/frame.ppm"
    $settings.PS3RECOMP_VK_DUMP_ONCE_AT_MS=[string][Math]::Max(500, ($Seconds-4)*1000)
} elseif ($Capture) {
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
$p=$outFile=$errFile=$null
try {
    $suffix = if ($Interactive) { '-' + [DateTime]::UtcNow.Ticks } else { '' }
    $outFile=[IO.File]::Create("$run/guest$suffix.log")
    $errFile=[IO.File]::Create("$run/runtime$suffix.log")
    $p=[Diagnostics.Process]::Start($info)
    $stdout=$p.StandardOutput.BaseStream.CopyToAsync($outFile)
    $stderr=$p.StandardError.BaseStream.CopyToAsync($errFile)
    if ($Interactive) {
        $p.WaitForExit()
        $ended=$true
    } else {
        if ($SampleFrames) {
            $timer=[Diagnostics.Stopwatch]::StartNew()
            $prev=0
            while ($timer.Elapsed.TotalSeconds -lt $Seconds -and !$p.WaitForExit(250)) {
                $file=Get-Item "$run/frame.ppm" -ErrorAction SilentlyContinue
                if ($file -and $file.Length -gt 0 -and $prev -ne $file.LastWriteTimeUtc.Ticks) {
                    # Skip a PPM still being written by the renderer.
                    try {
                        $frame=[IO.File]::Open($file.FullName, 'Open', 'Read', 'None')
                    } catch [IO.IOException] { continue }
                    $frame.Dispose()
                    $prev=$file.LastWriteTimeUtc.Ticks
                    $t=[int]$timer.Elapsed.TotalSeconds
                    Copy-Item "$run/frame.ppm" "$run/frame-$t.ppm"
                }
            }
            $ended=$p.HasExited
        } else {
            $ended=$p.WaitForExit($Seconds * 1000)
        }
    }
    if (!$ended) { $p.Kill(); $p.WaitForExit() }
    [Threading.Tasks.Task]::WaitAll(@($stdout,$stderr))
    if ($ended -and (!$Interactive -or $p.ExitCode -ne 0)) { throw "Early exit with code $($p.ExitCode)" }
} finally {
    if ($p -and !$p.HasExited) { $p.Kill(); $p.WaitForExit() }
    if ($p) { $p.Dispose() }
    if ($outFile) { $outFile.Dispose() }
    if ($errFile) { $errFile.Dispose() }
}
if (!$Interactive) {
    Select-String -LiteralPath "$run/runtime.log" -Pattern '^\[quiztv\]|dispatch MISS|UNRESOLVED NID' |
        ForEach-Object Line
    $checks = @('inflate jobs=[1-9]')
    if ($MenuTest) {
        foreach ($step in 'Display','Graphics','Bindings','Controls-back','Phone-seats','Phones-back','Player-2-keys','HUD-save-resume') {
            $checks += "\[pc-menu\] test: tabs $step PASS"
        }
    }
    if ($Vulkan) { $checks += '\[RSX vulkan\] batch draws=[1-9]' }
    else { $checks += '\[RSX\] DRAW_INDEX_ARRAY .*count=[1-9]' }
    if ($FrameTimes) { $checks += '\[quiztv-frame\] [0-9]+' }
    if ($SampleFrames) { $checks += 'frame dump complete' }
    if ($Locals -eq 2) { $checks += '\[quiztv-locals\] verified job=(34|39)', '\[quiztv-locals\] verified job=(32|33|40)' }
    if ($Geometry -eq 2) { $checks += '\[quiztv-fp-(34|39)\] .* checked ' }
    if ($Animation -eq 2) { $checks += '\[quiztv-fp-(32|33|40)\] .* checked ' }
    if ($CheckEntries) {
        # Job 36 deliberately keeps its interpreter tail. Its first visit
        # confirms the SDK diagnostic was active during this test.
        $checks += '\[spu-interp-entry\] img=36 pc=0x00BF8'
        $miss = Select-String -LiteralPath "$run/runtime.log" -Pattern '\[spu-interp-entry\] img=(32|33|34|39|40) ' |
            Select-Object -First 1
        if ($miss) { throw "Unexpected geometry or animation fallback $($miss.Line)" }
    }
    if ($Video -eq 2) {
        $checks += '\[quiztv-video\] optimized=[1-9]'
        if (Select-String -LiteralPath "$run/runtime.log" -Pattern '\[image7\] (MISMATCH|compare allocation failed)' -Quiet) {
            throw 'Quiz TV video conversion did not match the reference.'
        }
    }
    foreach ($pattern in $checks) {
        if (!(Select-String -LiteralPath "$run/runtime.log" -Pattern $pattern -Quiet)) {
            throw "Missing runtime evidence for $pattern"
        }
    }
}
