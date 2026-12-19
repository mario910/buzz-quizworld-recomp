param([switch]$WithoutCTest)

# Shared by the Windows BuzzSetup and Question Studio developer builds.
$vsRoot = $env:VSINSTALLDIR
if (-not (Get-Command cl.exe -CommandType Application -ErrorAction SilentlyContinue) -or -not $vsRoot) {
    $vsRoot = & (Join-Path $PSScriptRoot 'find-visual-studio.ps1')
    if (-not (Get-Command cl.exe -CommandType Application -ErrorAction SilentlyContinue)) {
        if (-not $vsRoot) { throw 'Install Visual Studio C++ Build Tools.' }
        & (Join-Path $vsRoot 'Common7/Tools/Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
    }
}

function Find-QtBuildTool($name, $relativePath) {
    $command = Get-Command $name -CommandType Application -TotalCount 1 -ErrorAction SilentlyContinue
    if ($command) { return $command.Source }
    if ($vsRoot) {
        $candidate = Join-Path $vsRoot "Common7/IDE/CommonExtensions/Microsoft/CMake/$relativePath"
        if (Test-Path -LiteralPath $candidate -PathType Leaf) { return $candidate }
    }
    throw "Cannot find $name. Add it to PATH or install C++ CMake tools for Windows in Visual Studio Installer."
}

$cmake = Find-QtBuildTool 'cmake.exe' 'CMake/bin/cmake.exe'
if (-not $WithoutCTest) { $ctest = Find-QtBuildTool 'ctest.exe' 'CMake/bin/ctest.exe' }
$ninja = Find-QtBuildTool 'ninja.exe' 'Ninja/ninja.exe'
$ninjaOption = @("-DCMAKE_MAKE_PROGRAM=$ninja")
