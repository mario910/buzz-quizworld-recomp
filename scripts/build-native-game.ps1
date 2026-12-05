param(
    [Parameter(Mandatory)][string]$Port,
    [Parameter(Mandatory)][string]$Build,
    [Parameter(Mandatory)][string]$Tools,
    [Parameter(Mandatory)][string]$OptionsFile,
    [Parameter(Mandatory)][int]$Jobs
)

$ErrorActionPreference = 'Stop'
& (Join-Path $PSScriptRoot 'build-windows.ps1') -CheckTools

$cmake = Join-Path $Tools 'cmake/bin/cmake.exe'
$ninja = Join-Path $Tools 'ninja/ninja.exe'
$clang = Join-Path $Tools 'llvm/bin/clang-cl.exe'
foreach ($tool in @($cmake, $ninja, $clang)) {
    if (-not (Test-Path -LiteralPath $tool -PathType Leaf)) { throw "Missing native build tool: $tool" }
}
$options = @(Get-Content -LiteralPath $OptionsFile -Encoding UTF8 -Raw | ConvertFrom-Json)
& $cmake -S $Port -B $Build -G Ninja "-DCMAKE_MAKE_PROGRAM=$ninja" "-DCMAKE_C_COMPILER=$clang" "-DCMAKE_CXX_COMPILER=$clang" @options
if ($LASTEXITCODE) { exit $LASTEXITCODE }
& $cmake --build $Build --target BuzzQuizWorldRecomp --parallel $Jobs
if ($LASTEXITCODE) { exit $LASTEXITCODE }

if (-not $env:VCToolsRedistDir) { throw 'The Visual C++ redistributable files are missing from the C++ workload.' }
$crt = Join-Path $env:VCToolsRedistDir 'x64/Microsoft.VC143.CRT'
foreach ($dll in @('msvcp140.dll', 'vcruntime140.dll', 'vcruntime140_1.dll')) {
    Copy-Item -LiteralPath (Join-Path $crt $dll) -Destination $Build
}
