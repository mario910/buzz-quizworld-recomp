# Return the newest Visual Studio instance that includes the C++ toolchain.
$installer = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio/Installer'
$vswhere = Join-Path $installer 'vswhere.exe'
if (Test-Path -LiteralPath $vswhere -PathType Leaf) {
    & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
}
