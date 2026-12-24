param(
    [switch]$CheckTools,
    [switch]$OfferBuildTools,
    [string]$CompilerDirectory = '',
    [int]$Jobs = 6,
    [switch]$VulkanExperimental,
    [switch]$Standalone,
    [switch]$DesktopOptimizations,
    [switch]$Research,
    [switch]$PrintBuildPlan,
    [ValidateSet('sse2','sse41','avx2','avx512')][string]$SpuIsa = 'avx2',
    [switch]$NativeSpuFloat = $true,
    [switch]$HotPpu = $true,
    [switch]$MergeGeometry,
    [switch]$FusedGeometry,
    [switch]$StageF,
    [switch]$NativeGeometry,
    [switch]$GeometryIndexCache,
    [switch]$GeometryHostCommands,
    [switch]$GeometryZeroVertexPadding,
    [switch]$SpuJobReturn,
    [switch]$GeometryShufflePlans,
    [switch]$DirectGeometryLS,
    [switch]$ResultGuardFP,
    [switch]$VideoTrace,
    [switch]$ProducerTrace,
    [switch]$NativeCompletion,
    [switch]$NativeImage40,
    [switch]$NativeImage39,
    [switch]$NativeImage39Request,
    [switch]$NativeImage39Bounds,
    [switch]$NativeImage36,
    [switch]$NativeImage7,
    [switch]$MStreamModules,
    [switch]$ReferenceOnly,
    [switch]$SpuLsDebugHooks,
    [ValidateSet('-O2','-O3')][string]$SpuOpt = '-O2'
)
$projectRoot = (Split-Path -Parent $PSScriptRoot)

$ErrorActionPreference = 'Stop'
$toolEnvironment = if($env:BUZZ_TOOL_ENV){$env:BUZZ_TOOL_ENV}else{Join-Path $projectRoot 'toolenv'}
$toolScripts = Join-Path $toolEnvironment 'Scripts'
if (-not $CheckTools) {
    if (-not (Test-Path -LiteralPath (Join-Path $toolScripts 'python.exe'))) { throw 'Run .\scripts\Setup-Buzz.ps1 first.' }
    $env:PATH = "$toolScripts;$env:PATH"
}
# Direct builds (including standalone QA copies) use the same verified
# compiler plan as Build-Buzz. Keep isolated experiments and tool checks
# independent of the installed game and its firmware.
if (!$CheckTools -and !$ReferenceOnly -and !$Research) {
    $profilePython = Join-Path $toolScripts 'python.exe'
    $plan = & $profilePython (Join-Path $projectRoot 'tools/verify-game.py') --build-options
    if ($LASTEXITCODE) { throw 'Game validation failed. Cannot select the desktop build profile.' }
    if (!$PSBoundParameters.ContainsKey('VulkanExperimental')) { $VulkanExperimental = $true }
    if (!$PSBoundParameters.ContainsKey('DesktopOptimizations')) { $DesktopOptimizations = $true }
    foreach ($option in ($plan | ConvertFrom-Json).PSObject.Properties) {
        $parameter = $MyInvocation.MyCommand.Parameters[$option.Name]
        if ($option.Value -isnot [bool] -or $parameter.ParameterType -ne [switch]) {
            throw "Invalid game profile option: $($option.Name)"
        }
        if (!$PSBoundParameters.ContainsKey($option.Name)) {
            Set-Variable -Name $option.Name -Value ([switch]$option.Value)
        }
    }
}
if ($NativeImage39Request -and !$NativeImage39) {
    throw 'NativeImage39Request requires NativeImage39 and a verified image 39 profile.'
}
if ($NativeImage39Bounds -and !$NativeImage39) {
    throw 'NativeImage39Bounds requires NativeImage39 and a verified image 39 profile.'
}
if($ReferenceOnly) {
    if($NativeCompletion -or $NativeImage40 -or $NativeImage39 -or $NativeImage39Request -or $NativeImage39Bounds -or $NativeImage36 -or $NativeImage7 -or $MStreamModules -or $StageF -or $NativeGeometry -or $GeometryIndexCache -or $GeometryHostCommands -or $GeometryZeroVertexPadding -or $SpuJobReturn -or $MergeGeometry -or $FusedGeometry) {
        throw 'ReferenceOnly cannot be combined with version-specific native adapters.'
    }
    $NativeSpuFloat=[System.Management.Automation.SwitchParameter]::new($false)
}
if ($SpuIsa -notin @('avx2','avx512') -and -not $PSBoundParameters.ContainsKey('NativeSpuFloat')) {
    $NativeSpuFloat = [System.Management.Automation.SwitchParameter]::new($false)
}
$experimentRoot = $projectRoot
$buildName=if($VulkanExperimental){'build-vulkan-windows'}else{'build-windows'}
if ($PrintBuildPlan) {
    $resolved = [ordered]@{BuildDirectory=$buildName;SpuIsa=$SpuIsa;SpuOpt=$SpuOpt}
    foreach ($parameter in $MyInvocation.MyCommand.Parameters.Values) {
        if ($parameter.ParameterType -eq [switch]) {
            $resolved[$parameter.Name] = [bool](Get-Variable -Name $parameter.Name -ValueOnly)
        }
    }
    $resolved | ConvertTo-Json
    return
}
$expectedExe = Join-Path $experimentRoot ($buildName+'\BuzzQuizWorldRecomp.exe')
if (Get-Process -Name BuzzQuizWorldRecomp -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $expectedExe }) {
    throw 'Close this checkout''s running game before building; it will not be stopped for you.'
}
# VsDevCmd.bat runs under cmd.exe, whose 8191-character line limit a duplicated PATH overflows (issue #9).
$pathSeen = @{}
$env:PATH = (($env:PATH -split ';') | ForEach-Object { $_.Trim() } | Where-Object {
    $key = $_.TrimEnd('\','/').ToLowerInvariant()
    $key -and -not $pathSeen.ContainsKey($key) -and ($pathSeen[$key] = $true)
}) -join ';'
# A certificate override pointing at a missing file breaks Python TLS and the compiler download.
foreach ($name in 'SSL_CERT_FILE','SSL_CERT_DIR','REQUESTS_CA_BUNDLE','CURL_CA_BUNDLE') {
    $value = [Environment]::GetEnvironmentVariable($name, 'Process')
    if ($value -and -not (Test-Path -LiteralPath $value)) {
        Write-Warning "Ignoring $name; it points to a missing path: $value"
        Remove-Item -LiteralPath "Env:$name"
    }
}
$programFilesX86 = ${env:ProgramFiles(x86)}
if (-not $programFilesX86) { $programFilesX86 = [Environment]::GetFolderPath('ProgramFilesX86') }
$installerDirectory = Join-Path $programFilesX86 'Microsoft Visual Studio/Installer'
$vswhere = Join-Path $installerDirectory 'vswhere.exe'
$toolsetHelp = 'Install Visual Studio 2022 Build Tools with MSVC v143 x64/x86 and a Windows 10 or 11 SDK. For Visual Studio 2026, open Individual components in Visual Studio Installer and install MSVC v143 - VS 2022 C++ x64/x86 build tools (v14.44-17.14).'

function Get-WindowsKitsRoot {
    $kitsRoot = Join-Path $programFilesX86 'Windows Kits/10'
    $kitsRegistry = [Microsoft.Win32.RegistryKey]::OpenBaseKey('LocalMachine', 'Registry32')
    try {
        $installedRoots = $kitsRegistry.OpenSubKey('SOFTWARE\Microsoft\Windows Kits\Installed Roots')
        if ($installedRoots) {
            try {
                $registeredRoot = $installedRoots.GetValue('KitsRoot10')
                if ($registeredRoot) { $kitsRoot = $registeredRoot }
            } finally {
                $installedRoots.Dispose()
            }
        }
    } finally {
        $kitsRegistry.Dispose()
    }
    return $kitsRoot
}

function Test-WindowsSdkTool($kitsRoot, $version, $tool) {
    return (Test-Path -LiteralPath (Join-Path $kitsRoot "bin/$version/x64/$tool") -PathType Leaf) -or
           (Test-Path -LiteralPath (Join-Path $kitsRoot "bin/x64/$tool") -PathType Leaf)
}

function Find-CompleteWindowsSdk($kitsRoot) {
    Get-ChildItem -LiteralPath (Join-Path $kitsRoot 'Include') -Directory -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -match '^10\.0\.\d+\.\d+$' } |
        Sort-Object { [version]$_.Name } -Descending |
        Where-Object {
            $version = $_.Name
            $files = "Include/$version/um/Windows.h", "Include/$version/ucrt/stdio.h",
                     "Lib/$version/um/x64/kernel32.lib", "Lib/$version/ucrt/x64/ucrt.lib"
            $missingFiles = $files | Where-Object { -not (Test-Path -LiteralPath (Join-Path $kitsRoot $_) -PathType Leaf) }
            -not $missingFiles -and @("bin/$version/x64", 'bin/x64').Where({
                (Test-Path -LiteralPath (Join-Path $kitsRoot "$_/rc.exe") -PathType Leaf) -and
                (Test-Path -LiteralPath (Join-Path $kitsRoot "$_/mt.exe") -PathType Leaf)
            }, 'First').Count -ne 0
        } | Select-Object -First 1 -ExpandProperty Name
}

function Get-InstallDiskStatus($kitsRoot) {
    $driveRoots = @($env:SystemRoot, $env:ProgramFiles, $programFilesX86, $kitsRoot, $env:ProgramData, $env:TEMP) |
        Where-Object { $_ } | ForEach-Object { [IO.Path]::GetPathRoot($_) } | Sort-Object -Unique
    $diskStatus = foreach ($driveRoot in $driveRoots) {
        try {
            $drive = [IO.DriveInfo]::new($driveRoot)
            '{0}  {1:N1} GiB free' -f $driveRoot, ($drive.AvailableFreeSpace / 1GB)
        } catch {
            "$driveRoot  free space unavailable"
        }
    }
    if (-not $diskStatus) { $diskStatus = 'Free space unavailable.' }
    return $diskStatus
}

function Invoke-ToolInstall($installing, $arguments, $installHelp) {
    Write-Output "progress 0.03 Installing $installing"
    $startInfo = [Diagnostics.ProcessStartInfo]::new()
    $startInfo.FileName = $winget.Source
    $startInfo.Arguments = "install --exact --source winget --disable-interactivity --id $arguments"
    $startInfo.UseShellExecute = $false
    $startInfo.CreateNoWindow = $true
    # Give WinGet no interactive input and preserve its inherited output streams in the hidden process.
    $startInfo.RedirectStandardInput = $true
    try {
        $installer = [Diagnostics.Process]::Start($startInfo)
    } catch {
        throw "Could not run WinGet: $($_.Exception.Message) $installHelp"
    }
    try {
        $installer.StandardInput.Close()
        $elapsed = [Diagnostics.Stopwatch]::StartNew()
        while (-not $installer.WaitForExit(15000)) {
            $duration = '{0:hh\:mm\:ss}' -f $elapsed.Elapsed
            Write-Output "`nprogress 0.03 Waiting for $installing ($duration elapsed)"
        }
        $installerExitCode = $installer.ExitCode
    } finally {
        $installer.Dispose()
    }
    if ($installerExitCode -ne 0) {
        throw "WinGet could not complete installation of $installing (exit code $installerExitCode). Restart Windows if the installer requests it. $installHelp"
    }
}

$canOfferTools = $CheckTools -and $OfferBuildTools -and [Environment]::UserInteractive
$winget = if ($canOfferTools) { Get-Command winget.exe -CommandType Application -TotalCount 1 -ErrorAction SilentlyContinue }

if (-not (Test-Path -LiteralPath $vswhere -PathType Leaf)) {
    $buildToolsUrl = 'https://aka.ms/vs/17/release/vs_buildtools.exe'
    $installHelp = "Download Visual Studio 2022 Build Tools from $buildToolsUrl. Select 'Desktop development with C++', MSVC v143 x64/x86, and a Windows 10 or 11 SDK. If Visual Studio is already installed, update or repair it in Visual Studio Installer. Then retry preparation."
    $missingVswhere = "Visual Studio Installer's vswhere.exe is missing from '$vswhere'."
    Write-Output $missingVswhere
    $installerExists = Test-Path -LiteralPath (Join-Path $installerDirectory 'setup.exe') -PathType Leaf
    if (-not $installerExists -and $winget) {
        $kitsRoot = Get-WindowsKitsRoot
        $existingSdk = Find-CompleteWindowsSdk $kitsRoot

        $options = '--passive --wait --norestart --nocache --add Microsoft.VisualStudio.Component.VC.Tools.x86.x64'
        $installing = 'Microsoft C++ Build Tools'
        if ($existingSdk) {
            $sdkStatus = "Windows SDK $existingSdk was detected and will be reused."
        } else {
            $sdkStatus = 'No usable Windows SDK was detected. WinGet will install Windows 11 SDK (10.0.26100).'
            $options += ' --add Microsoft.VisualStudio.Component.Windows11SDK.26100'
            $installing += ' and Windows SDK'
        }
        $diskStatus = Get-InstallDiskStatus $kitsRoot

        Add-Type -AssemblyName System.Windows.Forms
        $message = @"
Windows tools needed to prepare Buzz

- Visual Studio Installer (vswhere.exe) was not found.
- MSVC v143 x64/x86 could not be verified. WinGet will install it with Visual Studio 2022 Build Tools.
- $sdkStatus

Allow about 10 GiB of free space for the tool installation. This is a planning estimate. The Microsoft installer determines the actual download and disk usage.

Free space on the installation and temporary drives
$($diskStatus -join "`n")

Install the required tools now? Windows may ask for administrator approval.
"@
        $choice = [Windows.Forms.MessageBox]::Show($message, 'Buzz! Setup',
            'YesNo', 'Question', 'Button2', 'DefaultDesktopOnly')
        if ($choice -eq [Windows.Forms.DialogResult]::Yes) {
            Invoke-ToolInstall $installing ('Microsoft.VisualStudio.2022.BuildTools --override "' + $options + '"') $installHelp
            Write-Output "`nprogress 0.04 Rechecking the Windows C++ build tools and SDK"
        }
    }
    if (-not (Test-Path -LiteralPath $vswhere -PathType Leaf)) { throw $installHelp }
}
# The bundled Clang 21 builds with v143. The default MSVC 14.52 headers require Clang 22.
$vsRoot = & $vswhere -latest -products '*' -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$useSideBySideToolset = -not $vsRoot
if ($useSideBySideToolset) {
    $vsRoot = & $vswhere -latest -products '*' -version '[18.0,19.0)' -requires Microsoft.VisualStudio.Component.VC.14.44.17.14.x86.x64 -property installationPath
}
if (-not $vsRoot) { throw "A compatible MSVC v143 toolset was not found. $toolsetHelp" }
$sdkRepair = 'In Visual Studio Installer, modify the selected installation and install or repair Windows 11 SDK (10.0.26100) or another Windows 10 or 11 SDK. Then retry preparation.'
function Get-WindowsSdkProblem {
    if (-not $env:WindowsSdkDir -or -not $env:WindowsSDKVersion) {
        return "Visual Studio at '$vsRoot' did not select a Windows SDK for the x64 build (WindowsSdkDir or WindowsSDKVersion is empty)."
    }
    $sdkVersion = $env:WindowsSDKVersion.TrimEnd('\', '/')
    $sdkLibVersion = if ($env:WindowsSDKLibVersion) { $env:WindowsSDKLibVersion.TrimEnd('\', '/') } else { $sdkVersion }
    $ucrtRoot = if ($env:UniversalCRTSdkDir) { $env:UniversalCRTSdkDir } else { $env:WindowsSdkDir }
    $ucrtVersion = if ($env:UCRTVersion) { $env:UCRTVersion.TrimEnd('\', '/') } else { $sdkVersion }
    $sdkFiles = @(
        (Join-Path $env:WindowsSdkDir "Include/$sdkVersion/um/Windows.h")
        (Join-Path $env:WindowsSdkDir "Lib/$sdkLibVersion/um/x64/kernel32.lib")
        (Join-Path $ucrtRoot "Include/$ucrtVersion/ucrt/stdio.h")
        (Join-Path $ucrtRoot "Lib/$ucrtVersion/ucrt/x64/ucrt.lib")
    )
    $missing = @($sdkFiles | Where-Object { -not (Test-Path -LiteralPath $_ -PathType Leaf) })
    foreach ($tool in 'rc.exe', 'mt.exe') {
        if (-not (Test-WindowsSdkTool $env:WindowsSdkDir $sdkVersion $tool)) {
            $missing += "$tool (missing from the selected Windows SDK's x64 tools)"
        } elseif (-not (Get-Command $tool -CommandType Application -ErrorAction SilentlyContinue)) {
            $missing += "$tool (missing from the Visual Studio build environment's PATH)"
        }
    }
    if ($missing.Count) {
        return "Visual Studio at '$vsRoot' selected incomplete Windows SDK $sdkVersion. The x64 build is missing:`n  $($missing -join "`n  ")"
    }
}

# VsDevShell mutates PATH, INCLUDE, LIB and SDK variables. Each retry must start from the same environment.
$originalEnvironment = [Environment]::GetEnvironmentVariables('Process')
function Reset-BuildEnvironment {
    foreach ($name in [Environment]::GetEnvironmentVariables('Process').Keys) {
        if (-not $originalEnvironment.Contains($name)) {
            [Environment]::SetEnvironmentVariable($name, $null, 'Process')
        }
    }
    foreach ($name in $originalEnvironment.Keys) {
        [Environment]::SetEnvironmentVariable($name, $originalEnvironment[$name], 'Process')
    }
}

function Initialize-BuildEnvironment($sdkOverride) {
    if ($useSideBySideToolset -or $sdkOverride) {
        $devArguments = @()
        if ($useSideBySideToolset) { $devArguments += '-vcvars_ver=14.44' }
        if ($sdkOverride) { $devArguments += "-winsdk=$sdkOverride" }
        Import-Module (Join-Path $vsRoot 'Common7/Tools/Microsoft.VisualStudio.DevShell.dll')
        Enter-VsDevShell -VsInstallPath $vsRoot -Arch amd64 -HostArch amd64 -SkipAutomaticLocation -DevCmdArguments ($devArguments -join ' ')
    } else {
        & (Join-Path $vsRoot 'Common7/Tools/Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
    }
}

$installedSdk = $false
$sdkOverride = $null
while ($true) {
    $shellFailure = $null
    try {
        Initialize-BuildEnvironment $sdkOverride
    } catch {
        $shellFailure = "Could not initialize the x64 build environment from '$vsRoot': $($_.Exception.Message)"
    }
    $sdkProblem = Get-WindowsSdkProblem
    if (-not $shellFailure) {
        if ($useSideBySideToolset -and ($env:VCToolsVersion -notlike '14.44.*' -or
            -not $env:VCToolsInstallDir -or -not $env:VCToolsInstallDir.StartsWith($vsRoot + '\', [StringComparison]::OrdinalIgnoreCase))) {
            throw "Visual Studio at '$vsRoot' did not select its MSVC v143 (14.44) toolset. $toolsetHelp"
        }
        if (-not $sdkProblem) { break }
    } elseif (-not $sdkProblem) {
        throw "$shellFailure $toolsetHelp"
    }

    $kitsRoot = if ($env:WindowsSdkDir) { $env:WindowsSdkDir } else { Get-WindowsKitsRoot }
    $completeSdk = Find-CompleteWindowsSdk $kitsRoot
    if ($completeSdk -and -not $sdkOverride) {
        Write-Output $sdkProblem
        Write-Output "Retrying the build environment with Windows SDK $completeSdk"
        $sdkOverride = $completeSdk
        Reset-BuildEnvironment
        continue
    }

    if ($shellFailure) { Write-Output $shellFailure }
    if ($installedSdk) { throw "Windows SDK installation finished, but the SDK check still failed. $sdkProblem $sdkRepair" }
    if (-not $winget -or $completeSdk) { throw "$sdkProblem $sdkRepair" }

    # The standalone 26100 package requires Windows 11 24H2. Install a supported SDK
    # side by side when an incomplete 26100 SDK is already on disk.
    $sdkBuild = '26100'
    if ([Environment]::OSVersion.Version.Build -lt 26100 -or
        ($env:WindowsSDKVersion -like '10.0.26100.*') -or
        (@('Include', 'Lib', 'bin').Where({ Test-Path -LiteralPath (Join-Path $kitsRoot "$_/10.0.26100.0") }, 'First').Count -ne 0)) {
        $sdkBuild = '22621'
    }
    $diskStatus = Get-InstallDiskStatus $kitsRoot
    $sdkName = "Windows 11 SDK (10.0.$sdkBuild)"
    Write-Output $sdkProblem
    Add-Type -AssemblyName System.Windows.Forms
    $message = @"
Windows SDK needed to prepare Buzz

$sdkProblem

MSVC v143 is already installed. WinGet will install the x64 desktop C++ components of $sdkName alongside any existing SDKs. Buzz will check the x64 SDK again when installation finishes.

Allow about 5 GiB of free space. This is a planning estimate. The Microsoft installer determines the actual download and disk usage.

Free space on the installation and temporary drives
$($diskStatus -join "`n")

Install the Windows SDK now? Windows may ask for administrator approval.
"@
    $choice = [Windows.Forms.MessageBox]::Show($message, 'Buzz! Setup',
        'YesNo', 'Question', 'Button2', 'DefaultDesktopOnly')
    if ($choice -ne [Windows.Forms.DialogResult]::Yes) { throw "$sdkProblem $sdkRepair" }

    Reset-BuildEnvironment
    Invoke-ToolInstall $sdkName ('Microsoft.WindowsSDK.10.0.' + $sdkBuild + ' --no-upgrade --override "/q /norestart /features OptionId.DesktopCPPx64"') $sdkRepair
    Write-Output "`nprogress 0.04 Rechecking the Windows C++ build tools and SDK"
    $installedSdk = $true
    $sdkOverride = $null
}
Write-Output "MSVC toolset selected by Visual Studio: $env:VCToolsVersion ($vsRoot)"
Write-Output "Windows SDK selected by Visual Studio: $($env:WindowsSDKVersion.TrimEnd('\', '/')) ($env:WindowsSdkDir)"
if ($CheckTools) { return }
if ($Standalone) { $runtimeFiles = & (Join-Path $PSScriptRoot 'find-vc-runtime.ps1') }
if (-not $CompilerDirectory) {
    $CompilerDirectory = & (Join-Path $toolScripts 'python.exe') -c 'from clang_tool_chain.wrapper import get_platform_binary_dir; print(get_platform_binary_dir())'
    if ($LASTEXITCODE -or -not $CompilerDirectory) {
        throw 'The Clang/LLVM toolchain could not be downloaded or installed; see the Python error above. Check the internet connection, proxy and antivirus, then retry.'
    }
    $CompilerDirectory = ($CompilerDirectory | Select-Object -Last 1).Trim()
}
$env:PATH = "$CompilerDirectory;$env:PATH"
$compiler = Join-Path $CompilerDirectory 'clang-cl.exe'
if (-not (Test-Path -LiteralPath $compiler)) { throw "clang-cl missing: $compiler" }
$sdk = Join-Path $experimentRoot 'ps3recomp'
$port = Join-Path $experimentRoot 'port'
$build = Join-Path $experimentRoot $buildName
$geometryOverride = ''
$geometryJobProfile = $false
$animationJobProfile = $false
$nativeRuntimeProfile = 'eu100-vulkan-native-v1'
$hostProfile = ''
$generationPath=Join-Path $experimentRoot 'analysis\game-generation.json'
if(Test-Path -LiteralPath $generationPath) {
    $generation=Get-Content -LiteralPath $generationPath -Raw | ConvertFrom-Json
    . (Join-Path $experimentRoot 'scripts/buzz-paths.ps1')
    $buildElf=(Get-BuzzPaths).eboot_elf
    if((Get-BuzzFileSha256 -Path $buildElf) -ne $generation.elf_sha256) {
        throw 'Generated translations belong to another executable. Generate in a separate preparation workspace.'
    }
    if($generation.family -in @('quizworld-eu100','quizworld-us100')) {
        $hostProfile=Join-Path $experimentRoot 'analysis\host-disc100\port'
    } elseif($generation.family -ne 'quizworld-102-verified') {throw 'Unknown generation family'}
}
$completionOverride = ''
$image40Override = ''
$image39Override = ''
$videoOverride = ''
$producerOverride = ''
if ($VideoTrace) {
    & (Join-Path $toolScripts 'python.exe') (Join-Path $experimentRoot 'tools/codegen/generate-video-probe.py')
    if ($LASTEXITCODE) { throw 'Video probe generation failed' }
    $videoOverride = Join-Path $experimentRoot 'analysis\video-probe\ppu_recomp_019.cpp'
}
$mstreamDir = ''
if ($MStreamModules) {
    . (Join-Path $experimentRoot 'scripts/buzz-paths.ps1')
    $devFlash = (Get-BuzzPaths).dev_flash
    & (Join-Path $toolScripts 'python.exe') (Join-Path $experimentRoot 'tools/codegen/generate-mstream-modules.py') --dev-flash $devFlash
    if ($LASTEXITCODE) { throw 'MultiStream module lift failed' }
    $mstreamDir = Join-Path $experimentRoot 'analysis\mstream-modules'
}
$image7Override = ''
$image36Override = ''
if ($NativeImage36) {
    & (Join-Path $toolScripts 'python.exe') (Join-Path $experimentRoot 'tools/codegen/generate-image36-native.py')
    if ($LASTEXITCODE) { throw 'Image 36 generation failed' }
    $image36Override = Join-Path $experimentRoot 'analysis\native-image36\spu_recomp.c'
}
if ($NativeImage7) {
    & (Join-Path $toolScripts 'python.exe') (Join-Path $experimentRoot 'tools/codegen/generate-image7-native.py')
    if ($LASTEXITCODE) { throw 'Image 7 generation failed' }
    $image7Override = Join-Path $experimentRoot 'analysis\native-image7\spu_recomp.c'
}
if ($NativeImage39) {
    & (Join-Path $toolScripts 'python.exe') (Join-Path $experimentRoot 'tools/codegen/generate-image39-native.py')
    if ($LASTEXITCODE) { throw 'Image 39 generation failed' }
    & (Join-Path $toolScripts 'python.exe') (Join-Path $experimentRoot 'tools/codegen/generate-image39-kernels.py')
    if ($LASTEXITCODE) { throw 'Image 39 kernel wrapping failed' }
    $image39Override = Join-Path $experimentRoot 'analysis\native-image39-kernels\spu_recomp.c'
}
if ($NativeImage40) {
    & (Join-Path $toolScripts 'python.exe') (Join-Path $experimentRoot 'tools/codegen/generate-image40-native.py')
    if ($LASTEXITCODE) { throw 'Image 40 generation failed' }
    $image40Override = Join-Path $experimentRoot 'analysis\native-image40\spu_recomp.c'
}
if ($NativeCompletion) {
    & (Join-Path $toolScripts 'python.exe') (Join-Path $experimentRoot 'tools/codegen/generate-native-completion.py')
    if ($LASTEXITCODE) { throw 'Native completion generation failed' }
    $completionProfile = Get-Content (Join-Path $experimentRoot 'analysis\native-completion\profile.json') -Raw | ConvertFrom-Json
    if($completionProfile.source -notin @('ppu_recomp_013.cpp','ppu_recomp_014.cpp','ppu_recomp_015.cpp')) { throw 'Unexpected completion source profile' }
    $completionOverride = Join-Path $experimentRoot ('analysis\native-completion\' + $completionProfile.source)
    if($ProducerTrace -and $completionProfile.version -ne '102') { throw 'Producer trace is only validated on 1.02.' }
}
if ($ProducerTrace) {
    $producerArguments=@((Join-Path $experimentRoot 'tools/codegen/generate-producer-probe.py'))
    if($completionOverride){$producerArguments+=@('--completion-source',$completionOverride)}
    & (Join-Path $toolScripts 'python.exe') @producerArguments
    if($LASTEXITCODE){throw 'Producer probe generation failed'}
    $producerOverride=Join-Path $experimentRoot 'analysis\producer-probe'
}
if ($DirectGeometryLS -and $GeometryShufflePlans) { throw 'Keep geometry experiments independent' }
if ($GeometryShufflePlans -and $SpuIsa -ne 'avx2') { throw 'Prepared geometry plans currently require the verified AVX2 build' }
if ($DirectGeometryLS -or $GeometryShufflePlans) { $NativeGeometry = [System.Management.Automation.SwitchParameter]::new($true) }
if (@($MergeGeometry,$NativeGeometry,$FusedGeometry,$StageF | Where-Object { $_ }).Count -gt 1) { throw 'Choose only one geometry experiment' }
if ($NativeGeometry) {
    $geometryArguments=@((Join-Path $experimentRoot 'tools/codegen/generate-geometry-native.py'))
    if ($DirectGeometryLS) { $geometryArguments+='--direct-ls' }
    if ($GeometryShufflePlans) { $geometryArguments+='--shuffle-plans' }
    & (Join-Path $toolScripts 'python.exe') @geometryArguments
    if ($LASTEXITCODE) { throw "Native geometry generation failed: $LASTEXITCODE" }
    $geometryOverride = Join-Path $experimentRoot $(if($GeometryShufflePlans){'analysis\native-geometry-plans\spu_recomp.c'}elseif($DirectGeometryLS){'analysis\native-geometry-direct-ls\spu_recomp.c'}else{'analysis\native-geometry\spu_recomp.c'})
}
if ($FusedGeometry) {
    & (Join-Path $toolScripts 'python.exe') (Join-Path $experimentRoot 'tools/codegen/generate-geometry-fused.py')
    if ($LASTEXITCODE) { throw "Fused geometry generation failed: $LASTEXITCODE" }
    $geometryOverride = Join-Path $experimentRoot 'analysis\fused-geometry\spu_recomp.c'
}
$updateGeometry = $StageF -and $generation.family -eq 'quizworld-102-verified' -and $DesktopOptimizations -and
    $VulkanExperimental -and $NativeSpuFloat -and $ResultGuardFP -and $SpuIsa -eq 'avx2' -and
    -not $SpuLsDebugHooks -and -not $ProducerTrace -and -not $VideoTrace
if ($StageF) {
    $geometryLift = Join-Path $experimentRoot 'port/spu/buzz_job_6eba/spu_recomp.c'
    $geometryPhase2 = $NativeSpuFloat.IsPresent -and $SpuIsa -in @('avx2','avx512') -and
        (Get-BuzzFileSha256 -Path $geometryLift) -eq '5368d1c2e3cdea0e6e3eb594e69cc7404b46980977aadbcbc3b5b9db6edff812'
    # Content-identical disc SPU adapters share this renderer/FP/ISA gate;
    # each family retains its own PPU bindings. US job replay/live validation
    # does not imply the EU profile's earlier FPS/CPU measurements apply to US.
    $geometryJobProfile = $geometryPhase2 -and $VulkanExperimental -and
        (($generation.family -eq 'quizworld-eu100' -and
          $generation.elf_sha256 -eq '6b07344c81a669174586ea637634f3b522eb91a7824e9e88623581b88d0405a8') -or
         ($generation.family -eq 'quizworld-us100' -and
          $generation.elf_sha256 -eq 'fb78b9e6d30ba5eaa76b7e31bc3afa838736dcb5cde40fc602a628f2305ebb5d')) -and
        $SpuIsa -eq 'avx2' -and -not $VideoTrace -and -not $ProducerTrace -and -not $SpuLsDebugHooks -and
        $ResultGuardFP -and $HotPpu -and $SpuOpt -eq '-O2' -and -not $MergeGeometry -and
        $NativeCompletion -and $NativeImage40 -and $NativeImage39 -and
        $NativeImage36 -and $NativeImage7 -and $MStreamModules
    $geometryGenerator = if ($geometryJobProfile) { 'generate-geometry-phase3.py' } elseif ($geometryPhase2) { 'generate-geometry-phase2.py' } else { 'generate-geometry-stagef.py' }
    $geometryArgs = @()
    if ($updateGeometry) { $geometryArgs += '--update-host' }
    & (Join-Path $toolScripts 'python.exe') (Join-Path $experimentRoot "tools/codegen/$geometryGenerator") @geometryArgs
    if ($LASTEXITCODE) { throw "Stage F/geometry generation failed: $LASTEXITCODE" }
    $geometryOverride = Join-Path $experimentRoot $(if ($geometryJobProfile) { 'analysis/native-geometry/phase3/spu_recomp.c' } elseif ($geometryPhase2) { 'analysis/native-geometry/phase2/spu_recomp.c' } else { 'analysis/stagef-geometry/spu_recomp.c' })
}
if ($MergeGeometry) {
    & (Join-Path $toolScripts 'python.exe') (Join-Path $experimentRoot 'tools/codegen/generate-geometry-merged.py')
    if ($LASTEXITCODE) { throw "Merged geometry generation failed: $LASTEXITCODE" }
    $geometryOverride = Join-Path $experimentRoot 'analysis\merged-geometry\spu_recomp.c'
}
$updateAnimation = $generation.family -eq 'quizworld-102-verified' -and $DesktopOptimizations -and
    $VulkanExperimental -and $NativeImage40 -and $NativeSpuFloat -and $ResultGuardFP -and
    $SpuIsa -eq 'avx2' -and -not $SpuLsDebugHooks -and -not $ProducerTrace -and -not $VideoTrace
if ($geometryJobProfile -or $updateAnimation) {
    # The same qualified build now includes the whole animation job. Keep
    # every generated adapter/evidence binding immutable across rebuilds.
    $animationAdapter = Join-Path $experimentRoot ('analysis/native-geometry/phase4/runtime-adapter-build-' + [guid]::NewGuid().ToString('N'))
    & (Join-Path $toolScripts 'python.exe') (Join-Path $experimentRoot 'tools/codegen/generate-animation-job-runtime.py') --fallback $image40Override --output $animationAdapter
    if ($LASTEXITCODE) { throw 'Native animation job adapter generation failed' }
    $image40Override = Join-Path $animationAdapter 'spu_recomp.c'
    $animationJobProfile = $true
    if($generation.family -eq 'quizworld-us100'){$nativeRuntimeProfile='us100-vulkan-native-v1'}
}
$configureOptions=@(
    "-DPS3RECOMP_DIR=$sdk", "-DCMAKE_C_COMPILER=$compiler", "-DCMAKE_CXX_COMPILER=$compiler",
    "-DPython3_EXECUTABLE=$(Join-Path $toolScripts 'python.exe')",
    "-DBUZZ_STANDALONE=$($Standalone.IsPresent)",
    "-DBUZZ_DISC_COMPLETION=$($generation.family -in @('quizworld-eu100','quizworld-us100'))",
    "-DBUZZ_EXPERIMENTAL_VULKAN=$($VulkanExperimental.IsPresent)",
    "-DPORT_HOST_PROFILE_DIR=$hostProfile", "-DPORT_SPU_ISA=$SpuIsa",
    "-DPORT_NATIVE_SPU_FLOAT=$($NativeSpuFloat.IsPresent)", "-DPORT_RTZ_RESULT_GUARD=$($ResultGuardFP.IsPresent)",
    "-DPORT_NATIVE_JOB_DEFAULTS=$geometryJobProfile", "-DPORT_ANIMATION_JOB_DEFAULT=$(if ($updateAnimation) { 1 })",
    "-DPORT_NATIVE_JOB_PROFILE=$nativeRuntimeProfile",
    "-DPORT_SPU_LS_DEBUG_HOOKS=$($SpuLsDebugHooks.IsPresent)", "-DPORT_SPU_OPT=$SpuOpt",
    "-DPORT_OPTIMIZE_PPU_HOT_PATHS=$($HotPpu.IsPresent)", "-DPORT_GEOMETRY_SOURCE=$geometryOverride",
    "-DPORT_COMPLETION_SOURCE=$completionOverride", "-DPORT_IMAGE40_SOURCE=$image40Override",
    "-DPORT_IMAGE39_SOURCE=$image39Override", "-DPORT_IMAGE7_SOURCE=$image7Override",
    "-DBUZZ_SPU_JOB_RETURN=$($SpuJobReturn.IsPresent)",
    "-DPORT_MSTREAM_DIR=$mstreamDir", "-DPORT_IMAGE36_SOURCE=$image36Override",
    "-DPORT_VIDEO_SOURCE=$videoOverride", "-DPORT_PRODUCER_PROBE_DIR=$producerOverride",
    '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_C_FLAGS_RELEASE=/O1 /DNDEBUG', '-DCMAKE_CXX_FLAGS_RELEASE=/O1 /DNDEBUG',
    # Populate FetchContent dependencies in-process: the old sub-build nests
    # stamp files 168 characters below the workspace, past MAX_PATH for
    # installations in ordinary folders ("Build step for ps3_vk_headers failed").
    '-DCMAKE_POLICY_DEFAULT_CMP0168=NEW'
)
# Generate the same portable scene, renderer, geometry and media paths as Linux.
# The renderer is independent of the version-specific job bindings.
$desktopVulkan = $DesktopOptimizations -and $VulkanExperimental
$optimizedVulkan = $DesktopOptimizations -and $geometryJobProfile
$adapterArgs = @()
if ($DesktopOptimizations -and $generation.family -eq 'quizworld-eu100') { $adapterArgs += '--scene' }
if ($DesktopOptimizations -and !$ProducerTrace -and $generation.family -in @('quizworld-us100','quizworld-102-verified')) {
    $adapterArgs += '--studio'
    if ($completionOverride) { $adapterArgs += @('--completion', $completionOverride) }
}
$updateMedia = $desktopVulkan -and $generation.family -eq 'quizworld-102-verified' -and $MStreamModules -and $SpuIsa -in @('avx2','avx512')
if ($desktopVulkan -and $generation.family -eq 'quizworld-102-verified') { $adapterArgs += '--native-video' }
if ($updateGeometry) { $adapterArgs += '--update-geometry' }
if ($updateMedia) { $adapterArgs += '--update-audio' }
if ($desktopVulkan) { $adapterArgs += '--renderer' }
if ($optimizedVulkan) { $adapterArgs += '--optimized-vulkan' }
$optionFile = [IO.Path]::GetTempFileName()
try {
    & (Join-Path $toolScripts 'python.exe') (Join-Path $experimentRoot 'tools/desktop_adapters.py') @adapterArgs --output $optionFile
    if ($LASTEXITCODE) { throw 'Desktop adapter generation failed' }
    $configureOptions += Get-Content -LiteralPath $optionFile -Encoding UTF8
} finally {
    Remove-Item -LiteralPath $optionFile
}
$configureOptions += @(
    "-DBUZZ_DMA_DIAGNOSTICS_OPTIN=$desktopVulkan", "-DBUZZ_GEOMETRY_SCALAR_GATHER=$($optimizedVulkan -or $updateGeometry)",
    "-DBUZZ_AUDIO_X86_RTZ=$($optimizedVulkan -or $updateMedia)", "-DBUZZ_SPU_DIRECT_HOPS=$desktopVulkan",
    "-DBUZZ_GEOMETRY_CULL_COMPACT=ON",
    "-DBUZZ_GEOMETRY_INDEX_CACHE=$($optimizedVulkan -or $updateGeometry -or $GeometryIndexCache)",
    "-DBUZZ_GEOMETRY_HOST_COMMANDS=$($optimizedVulkan -or $updateGeometry -or $GeometryHostCommands)",
    "-DBUZZ_GEOMETRY_ZERO_VERTEX_PADDING=$($optimizedVulkan -or $updateGeometry -or $GeometryZeroVertexPadding)",
    "-DBUZZ_IMAGE39_NATIVE_REQUEST=$($optimizedVulkan -or ($updateGeometry -and $NativeImage39) -or $NativeImage39Request)",
    "-DBUZZ_IMAGE39_NATIVE_BOUNDS=$($optimizedVulkan -or ($updateGeometry -and $NativeImage39) -or $NativeImage39Bounds)"
)
& cmake -S $port -B $build -G Ninja @configureOptions
if ($LASTEXITCODE) { throw "CMake configuration failed: $LASTEXITCODE" }
& cmake --build $build --parallel $Jobs
if ($LASTEXITCODE) { throw "Build failed: $LASTEXITCODE" }
if ($Standalone) {
    Copy-Item -LiteralPath $runtimeFiles -Destination $build
}
if($generation) {
    $runtimePlan = & (Join-Path $toolScripts 'python.exe') (Join-Path $experimentRoot 'tools/verify-game.py') --runtime-options
    if($LASTEXITCODE){throw 'Cannot bind runtime defaults to the validated build'}
    # The renderer is a property of the EXE. Launchers select its runtime set
    # from here, not from the directory name of a copied/frozen build.
    $renderer=if($VulkanExperimental){'vulkan'}else{'d3d12'}
    $boundRuntimeDefaults=$runtimePlan | ConvertFrom-Json
    $buildManifest=@{family=$generation.family;elf_sha256=$generation.elf_sha256;exe_sha256=(Get-BuzzFileSha256 -Path $expectedExe);renderer=$renderer;standalone=$Standalone.IsPresent;runtime_defaults=$boundRuntimeDefaults}
    if ($updateGeometry) { $buildManifest.geometry_job_profile='update-host-geometry-v3' }
    if($geometryJobProfile) {
        $buildManifest.geometry_job_profile='host-groups-v1'
    }
    if($animationJobProfile) {
        $buildManifest.animation_job_profile='host-soa-v1'
        if ($geometryJobProfile) {
            $buildManifest.runtime_defaults=@{}
            $buildManifest.embedded_runtime_profile=$nativeRuntimeProfile
        }
    }
    $buildManifest |
        ConvertTo-Json | Set-Content -LiteralPath (Join-Path $build 'game-build.json') -Encoding UTF8
}
