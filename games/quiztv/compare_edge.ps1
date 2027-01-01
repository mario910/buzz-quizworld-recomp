#requires -Version 7.2
# Supply the renderer elapsed seconds of the first and last sampled screens.
param(
    [Parameter(Mandatory)][string]$Log,
    [Parameter(Mandatory)][double]$StartSeconds,
    [Parameter(Mandatory)][double]$EndSeconds,
    [ValidateRange(0,11)][int]$Warmup = 3
)
$ErrorActionPreference = 'Stop'
$times = [Collections.Generic.List[long]]::new()
$order = [Collections.Generic.List[int]]::new()
$samples = foreach ($line in [IO.File]::ReadLines((Resolve-Path -LiteralPath $Log).Path)) {
    if ($line -match '\[quiztv-frame\] (\d+)') {
        $times.Add([long]$Matches[1])
    } elseif ($line -match '\[edge-block\] (\d+) ([012])') {
        if ([int]$Matches[1] -ne $times.Count -or $times.Count -ne 12*$order.Count) {
            throw "Discontinuous EDGE trace at frame $($times.Count)"
        }
        $order.Add([int]$Matches[2])
    } elseif ($line -match 'one-shot frame dump complete frame=\d+ elapsed_ms=([\d.]+)') {
        [pscustomobject]@{ Seconds = [double]$Matches[1]/1000; Index = $times.Count }
    }
}
if (!$order.Count -or !$samples -or $EndSeconds -le $StartSeconds) {
    throw 'Expected an EDGE benchmark with sampled screens and increasing round boundaries'
}
$start, $end = foreach ($s in $StartSeconds,$EndSeconds) {
    $nearest = $samples | Sort-Object { [math]::Abs($_.Seconds - $s) } | Select-Object -First 1
    if ([math]::Abs($nearest.Seconds - $s) -gt 2) { throw "Missing sample near $s seconds" }
    $nearest.Index
}
# Each trio visits the same scene in three nearby windows. Only include
# complete trios and charge intervals to the mode at their starting marker.
$ms = 0..2 | ForEach-Object { ,([Collections.Generic.List[double]]::new()) }
for ($i = [int](36*[math]::Ceiling($start/36)); $i+36 -lt $end; $i+=36) {
    $mask = 0
    for ($j = $i; $j -lt $i+36; $j+=12) {
        $mode = $order[$j/12]
        $mask = $mask -bor (1 -shl $mode)
        for ($k = $j+$Warmup; $k -lt $j+12; ++$k) {
            $dt = $times[$k+1] - $times[$k]
            if ($dt -le 0) { throw "Invalid timestamp at frame $k" }
            $ms[$mode].Add($dt/1e6)
        }
    }
    if ($mask -ne 7) { throw "Incomplete EDGE cycle at frame $i" }
}
if (!$ms[0].Count) { throw 'No complete EDGE cycles in range' }
foreach ($mode in 0,2,1) {
    $v = $ms[$mode]
    $v.Sort()
    [pscustomobject]@{
        Mode = $mode
        Frames = $v.Count
        FPS = [math]::Round(1000/($v | Measure-Object -Average).Average,3)
        P95ms = [math]::Round($v[[math]::Floor(0.95*$v.Count)],3)
        MaxMs = [math]::Round($v[-1],3)
    }
}
