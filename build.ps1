param(
    [Parameter(Mandatory)][string]$QtRoot,
    [Parameter(Mandatory)][string]$FFmpeg,
    [string]$BuildDir=(Join-Path $env:LOCALAPPDATA 'DeskToolsBuild'),
    [string]$Output=(Join-Path (Split-Path $PSScriptRoot) '简助手.exe'),
    [string]$Version='1.0.0',
    [ValidateRange(1,2147483647)][int]$MinBootstrap=2,
    [switch]$Setup,
    [string]$ReleaseRepository,
    [string]$ReleaseTrust,
    [string]$ArtifactKey,
    [string]$NotesFile,
    [string]$Dotnet='dotnet',
    [string]$InnoCompiler,
    [string]$InnoChinese,
    [string]$CertificateThumbprint,
    [string]$SignTool,
    [switch]$Development,
    [string]$OcrRuntime=(Join-Path $PSScriptRoot '.local-env/ocr-runtime')
)
$ErrorActionPreference = 'Stop'
if ($Version -notmatch '^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$') { throw 'Use a version like 1.0.0' }
if ([IO.Path]::GetFileName($Output) -eq '简助手-免安装测试版.exe' -and !$ReleaseTrust) {
    throw '生成免安装测试版时，请传入预览渠道的 -ReleaseTrust 以打包插件助手。'
}
. (Join-Path $PSScriptRoot 'package/qt-runtime.ps1')
. (Join-Path $PSScriptRoot 'package/ocr-runtime.ps1')
if (!(Test-Path -LiteralPath (Join-Path $OcrRuntime 'tesseract.exe') -PathType Leaf)) {
    throw '请用 -OcrRuntime 指定包含 tesseract.exe、tessdata 和 licenses 的离线识别目录，详见 distribution/README.md。'
}
$tools = Get-DeskToolsBuildTools
$cm = $tools.CMake
$generator = $tools.Generator

function Sign-Binary([string]$File) {
    if (!$CertificateThumbprint) { return }
    if (!$SignTool) { throw 'SignTool is required when a signing certificate is provided' }
    & $SignTool sign /sha1 $CertificateThumbprint /fd SHA256 /tr 'http://timestamp.digicert.com' /td SHA256 $File
    if ($LASTEXITCODE) { throw "Code signing failed: $File" }
}

if ($ReleaseTrust) { $ReleaseTrust = (Resolve-Path -LiteralPath $ReleaseTrust).Path }
if ($Setup) {
    if (!$ReleaseRepository -or !$ReleaseTrust -or !$ArtifactKey -or !$NotesFile) {
        throw 'Setup requires ReleaseRepository, ReleaseTrust, ArtifactKey and NotesFile'
    }
    if (!$Development -and !$CertificateThumbprint) { throw 'A release setup requires a code signing certificate. Use -Development for local tests.' }
    $ReleaseRepository = [IO.Path]::GetFullPath($ReleaseRepository)
    $ArtifactKey = (Resolve-Path -LiteralPath $ArtifactKey).Path
    $NotesFile = (Resolve-Path -LiteralPath $NotesFile).Path
    if (!$InnoCompiler) {
        $candidates = @(
            (Join-Path $env:LOCALAPPDATA 'Programs/Inno Setup 6/ISCC.exe'),
            (Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Inno Setup 6/ISCC.exe')
        )
        $InnoCompiler = $candidates | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
    }
    if (!$InnoCompiler -or !(Test-Path -LiteralPath $InnoCompiler)) { throw 'Inno Setup 6 is required' }
    if ($InnoChinese) {
        $InnoChinese = (Resolve-Path -LiteralPath $InnoChinese).Path
    } elseif (!(Test-Path -LiteralPath (Join-Path (Split-Path $InnoCompiler) 'Languages/ChineseSimplified.isl'))) {
        throw '安装包需要 Inno Setup 的简体中文语言文件 ChineseSimplified.isl，请通过 -InnoChinese 指定。'
    }
}

& $cm -S $PSScriptRoot -B $BuildDir -G $generator -A x64 "-DCMAKE_PREFIX_PATH=$QtRoot" "-DDESKTOOLS_VERSION=$Version"
if ($LASTEXITCODE) { throw 'CMake configure failed' }
& $cm --build $BuildDir --config Release --target ScreenDesk --parallel 6
if ($LASTEXITCODE) { throw 'C++ build failed' }
if (!((& $FFmpeg -hide_banner -encoders 2>&1 | Out-String) -match '\blibx264\b')) { throw 'FFmpeg needs libx264' }

$stage = Join-Path $BuildDir ('stage-' + [guid]::NewGuid().ToString('n'))
$null = New-Item -ItemType Directory -Path $stage,(Join-Path $stage 'licenses')
$desktop = Join-Path $stage 'ScreenDesk.exe'
Copy-Item (Join-Path $BuildDir 'Release/ScreenDesk.exe') $desktop
Sign-Binary $desktop
Copy-DeskToolsQtRuntime $QtRoot $stage $tools.VisualStudio
Copy-DeskToolsOcrRuntime $OcrRuntime (Join-Path $stage 'ocr')
Copy-Item $FFmpeg (Join-Path $stage 'ffmpeg.exe')
Copy-Item (Join-Path $PSScriptRoot 'package/licenses/*') (Join-Path $stage 'licenses')
$portableExtras = @()
if ($ReleaseTrust) {
    $distribution = Join-Path $PSScriptRoot 'distribution'
    $agent = Join-Path $distribution 'Agent/Agent.csproj'
    $installerStage = Join-Path $BuildDir ('installer-' + [guid]::NewGuid().ToString('n'))
    $null = New-Item -ItemType Directory -Path $installerStage
    & $Dotnet publish $agent -c Release -r win-x64 -o $installerStage --self-contained true `
        -p:PublishSingleFile=true -p:PublishTrimmed=true -p:EnableCompressionInSingleFile=true `
        -p:IncludeNativeLibrariesForSelfExtract=true -p:DebugType=None -p:DebugSymbols=false -p:DesktopBootstrap=true
    if ($LASTEXITCODE) { throw 'Update helper build failed' }
    $helper = Join-Path $installerStage 'UpdateHelper.exe'
    Sign-Binary $helper
    $portableTrust = Join-Path $installerStage 'release-trust.json'
    Copy-Item -LiteralPath $ReleaseTrust -Destination $portableTrust
    $portableExtras = @($helper, $portableTrust)
}

$null = [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($Output)))
python (Join-Path $PSScriptRoot 'package/package.py') $stage $Output @portableExtras
if ($LASTEXITCODE) { throw 'Portable packaging failed' }
Sign-Binary $Output
Get-Item $Output | Select-Object FullName,Length

if ($Setup) {
    & $Dotnet build $agent -c Release --nologo
    if ($LASTEXITCODE) { throw 'Release command build failed' }
    $cli = Join-Path $distribution 'Agent/bin/Release/net10.0/UpdateHelper.dll'
    Copy-Item -LiteralPath $desktop -Destination (Join-Path $stage '简助手.exe')
    $launcher = Join-Path $installerStage 'Launcher.exe'
    $csc = Join-Path $env:WINDIR 'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
    & $csc /nologo /codepage:65001 /target:winexe /platform:x64 /optimize+ /r:System.Windows.Forms.dll `
        "/win32icon:$(Join-Path $PSScriptRoot 'package/app.ico')" "/out:$launcher" (Join-Path $distribution 'Installer/Launcher.cs')
    if ($LASTEXITCODE) { throw 'Installed launcher build failed' }
    Sign-Binary $launcher

    & $Dotnet $cli pack-tool $stage $ReleaseRepository $Version $NotesFile ([string]$MinBootstrap)
    if ($LASTEXITCODE) { throw 'Release objects could not be built' }
    $releaseFolder = Join-Path $ReleaseRepository "releases/$Version"
    $innoArgs = @("/DBuildVersion=$Version", "/DAppStage=$stage", "/DOutputPath=$releaseFolder",
                  "/DLauncherPath=$launcher", "/DHelperPath=$helper", "/DTrustPath=$ReleaseTrust",
                  "/DInitialManifestPath=$(Join-Path $releaseFolder 'layout.json')")
    if ($InnoChinese) { $innoArgs += "/DChinesePath=$InnoChinese" }
    $innoArgs += Join-Path $distribution 'Installer/Setup.iss'
    & $InnoCompiler @innoArgs
    if ($LASTEXITCODE) { throw 'Inno Setup compilation failed' }
    $installer = Join-Path $releaseFolder "DeskTools-Setup-$Version-x64.exe"
    Sign-Binary $installer
    & $Dotnet $cli seal-tool $ReleaseRepository $Version $installer $ArtifactKey
    if ($LASTEXITCODE) { throw 'Tool manifest signing failed' }
    $bundle = Join-Path $ReleaseRepository "DeskTools-$Version-release.zip"
    python (Join-Path $distribution 'Installer/bundle.py') $ReleaseRepository $Version $bundle
    if ($LASTEXITCODE) { throw 'Tool release upload package failed' }
    Get-Item $installer,$bundle | Select-Object FullName,Length
}
