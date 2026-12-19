param([switch]$Qt)

$ErrorActionPreference = 'Stop'
$required = @('msvcp140.dll', 'vcruntime140.dll', 'vcruntime140_1.dll')
if ($Qt) { $required += 'msvcp140_1.dll', 'msvcp140_2.dll' }

# The v143 compiler can be paired with a newer redistributable in VS 2026.
# Prefer the developer shell's selection, then check versions in the same VS installation.
$roots = @()
if ($env:VCToolsRedistDir) { $roots += $env:VCToolsRedistDir }
if ($env:VSINSTALLDIR) {
    $redist = Join-Path $env:VSINSTALLDIR 'VC/Redist/MSVC'
    $roots += @(Get-ChildItem -LiteralPath $redist -Directory -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -match '^14\.\d+\.\d+(\.\d+)?$' } |
        Sort-Object { [version]$_.Name } -Descending |
        Select-Object -ExpandProperty FullName)
}

foreach ($root in $roots) {
    $folders = Get-ChildItem -LiteralPath (Join-Path $root 'x64') -Directory -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -match '^Microsoft\.VC14[3-9]\.CRT$' } |
        Sort-Object Name -Descending
    foreach ($folder in $folders) {
        $files = foreach ($dll in $required) { Join-Path $folder.FullName $dll }
        if (-not ($files | Where-Object { -not (Test-Path -LiteralPath $_ -PathType Leaf) })) {
            return $files
        }
    }
}
throw "Missing complete Visual C++ x64 runtime ($($required -join ', ')). In Visual Studio Installer, modify or repair the C++ Build Tools installation, including the x64/x86 redistributable files. Then retry preparation."
