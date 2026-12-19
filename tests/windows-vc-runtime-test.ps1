$ErrorActionPreference = 'Stop'
$finder = Join-Path $PSScriptRoot '../scripts/find-vc-runtime.ps1'
$root = Join-Path ([IO.Path]::GetTempPath()) ('buzz-crt-' + [guid]::NewGuid().ToString('N'))
$previousVS = $env:VSINSTALLDIR
$previousRedist = $env:VCToolsRedistDir
try {
    $env:VSINSTALLDIR = $root
    $env:VCToolsRedistDir = Join-Path $root 'VC/Redist/MSVC/14.52.37025'
    $current = Join-Path $env:VCToolsRedistDir 'x64/Microsoft.VC145.CRT'
    $older = Join-Path $root 'VC/Redist/MSVC/14.44.35112/x64/Microsoft.VC143.CRT'
    $x86 = Join-Path $env:VCToolsRedistDir 'x86/Microsoft.VC143.CRT'
    foreach ($directory in $older, $x86, $current) {
        foreach ($dll in 'msvcp140.dll', 'vcruntime140.dll', 'vcruntime140_1.dll') {
            New-Item -ItemType File -Force -Path (Join-Path $directory $dll) | Out-Null
        }
    }
    $files = @(& $finder)
    if ($files.Count -ne 3 -or ($files | Where-Object { (Split-Path -Parent $_) -ne $current })) {
        throw 'Expected the complete VS 2026 x64 runtime.'
    }
    foreach ($dll in 'msvcp140_1.dll', 'msvcp140_2.dll') {
        New-Item -ItemType File -Path (Join-Path $older $dll) | Out-Null
    }
    $files = @(& $finder -Qt)
    if ($files.Count -ne 5 -or ($files | Where-Object { (Split-Path -Parent $_) -ne $older })) {
        throw 'Expected all Qt runtime files from the same complete VS 2022 directory.'
    }
    Remove-Item -LiteralPath (Join-Path $current 'msvcp140.dll'), (Join-Path $older 'vcruntime140.dll')
    try {
        & $finder
        throw 'Accepted mixed or x86 runtime files.'
    } catch {
        if ($_ -notmatch 'Missing complete Visual C\+\+ x64 runtime') { throw }
    }
    Write-Output 'Visual C++ runtime discovery passed.'
} finally {
    $env:VSINSTALLDIR = $previousVS
    $env:VCToolsRedistDir = $previousRedist
    if ((Resolve-Path -LiteralPath $root).Path -eq $root) {
        Remove-Item -LiteralPath $root -Recurse -Force
    }
}
