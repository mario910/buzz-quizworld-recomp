# Installs the Real-ESRGAN texture upscaler for automatic texture upscaling
# (texture_auto_upscale) into runtime\textures\upscaler. Downloads the pinned
# release (45 MB, GitHub) once, verified by SHA-256; -Archive installs from a
# local copy of that release instead. Preparation can do the same: tick the
# upscaler option in Prepare-Buzz.
param([string]$Runtime = '', [string]$Archive = '', [string]$Python = '')
$projectRoot = (Split-Path -Parent $PSScriptRoot)

$ErrorActionPreference = 'Stop'
$launcherArguments = @()
if (-not $Python) {
    $launcher = Get-Command py.exe -CommandType Application -ErrorAction SilentlyContinue
    if ($launcher) {
        $Python = $launcher.Source
        $launcherArguments += '-3'
    } else {
        $interpreter = Get-Command python.exe -CommandType Application -ErrorAction SilentlyContinue
        if ($interpreter -and $interpreter.Source -notlike '*\Microsoft\WindowsApps\*') {
            $Python = $interpreter.Source
        }
    }
}
if (-not $Python) {
    $previousTools = $env:BUZZ_TOOL_ENV
    if (-not $previousTools) { $previousTools = Join-Path $projectRoot 'toolenv' }
    $previousPython = Join-Path $previousTools 'Scripts/python.exe'
    if (Test-Path -LiteralPath $previousPython -PathType Leaf) { $Python = $previousPython }
}
if (-not $Python) { throw 'Install Python for the optional upscaler, or pass -Python with its full path.' }
$command = Get-Command $Python -CommandType Application
$arguments = @('-S', '-m', 'launcher', '--install-upscaler')
if ($Runtime) { $arguments += @('--runtime', (Resolve-Path -LiteralPath $Runtime).Path) }
if ($Archive) { $arguments += @('--archive', (Resolve-Path -LiteralPath $Archive).Path) }
Push-Location $projectRoot
try {
    & $command.Source @launcherArguments @arguments
    if ($LASTEXITCODE) { throw 'Upscaler install failed.' }
}
finally { Pop-Location }
