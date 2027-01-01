param(
    [Parameter(Mandatory)][string]$Port,
    [Parameter(Mandatory)][string]$Build,
    [Parameter(Mandatory)][string]$Tools,
    [Parameter(Mandatory)][string]$OptionsFile,
    [ValidateSet('BuzzQuizWorldRecomp','MyGameRecomp')][string]$Target = 'BuzzQuizWorldRecomp',
    [Parameter(Mandatory)][int]$Jobs
)

$ErrorActionPreference = 'Stop'
& (Join-Path $PSScriptRoot 'build-windows.ps1') -CheckTools

$runtimeFiles = & (Join-Path $PSScriptRoot 'find-vc-runtime.ps1')
$cmake = Join-Path $Tools 'cmake/bin/cmake.exe'
$ninja = Join-Path $Tools 'ninja/ninja.exe'
$clang = Join-Path $Tools 'llvm/bin/clang-cl.exe'
foreach ($tool in @($cmake, $ninja, $clang)) {
    if (-not (Test-Path -LiteralPath $tool -PathType Leaf)) { throw "Missing native build tool: $tool" }
}
$options = @(Get-Content -LiteralPath $OptionsFile -Encoding UTF8 -Raw | ConvertFrom-Json)
& $cmake -S $Port -B $Build -G Ninja "-DCMAKE_MAKE_PROGRAM=$ninja" "-DCMAKE_C_COMPILER=$clang" "-DCMAKE_CXX_COMPILER=$clang" @options
if ($LASTEXITCODE) { exit $LASTEXITCODE }
& $cmake --build $Build --target $Target --parallel $Jobs
if ($LASTEXITCODE) { exit $LASTEXITCODE }

Copy-Item -LiteralPath $runtimeFiles -Destination $Build
