# Developer helper; BuzzPrepare itself is a compiled program without Python.
param([string]$QtPrefix = $env:QT_ROOT_DIR, [ValidateRange(1,64)][int]$Jobs = 6)
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
if (-not $QtPrefix -or -not (Test-Path -LiteralPath (Join-Path $QtPrefix 'lib/cmake/Qt6/Qt6Config.cmake'))) {
    throw 'Pass -QtPrefix <Qt6 MSVC x64 directory>, or set QT_ROOT_DIR.'
}
$QtPrefix = (Resolve-Path -LiteralPath $QtPrefix).Path
. (Join-Path $PSScriptRoot 'windows-qt-tools.ps1')
$env:PATH = "$(Join-Path $QtPrefix 'bin');$env:PATH"
$build = Join-Path $projectRoot 'build-preparation/windows'
& $cmake -S (Join-Path $projectRoot 'preparation') -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$QtPrefix" @ninjaOption
if ($LASTEXITCODE) { throw 'Preparation configuration failed.' }
& $cmake --build $build --parallel $Jobs
if ($LASTEXITCODE) { throw 'Preparation build failed.' }
& $ctest --test-dir $build --output-on-failure
if ($LASTEXITCODE) { throw 'Preparation tests failed.' }

$dist = Join-Path $projectRoot 'dist-preparation'
& $cmake --install $build --prefix $dist
if ($LASTEXITCODE) { throw 'Preparation installation failed.' }
$wizard = Join-Path $dist 'bin/BuzzSetup.exe'
& (Join-Path $QtPrefix 'bin/windeployqt.exe') --release --no-translations --no-compiler-runtime $wizard
if ($LASTEXITCODE) { throw 'Qt deployment failed.' }
$runtimeFiles = & (Join-Path $PSScriptRoot 'find-vc-runtime.ps1') -Qt
Copy-Item -LiteralPath $runtimeFiles -Destination (Split-Path -Parent $wizard)
Write-Output "Preparation ready: $wizard"
