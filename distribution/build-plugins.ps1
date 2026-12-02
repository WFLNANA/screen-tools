param(
    [Parameter(Mandatory)][string]$ReleaseRepository,
    [Parameter(Mandatory)][string]$ArtifactKey,
    [string]$QtRoot = $env:QT_ROOT,
    [string]$Version = '1.0.0',
    [string]$MinHost = '1.0.0',
    [string]$NotesFile,
    [string]$Dotnet = 'dotnet',
    [string]$BuildDir = (Join-Path $env:LOCALAPPDATA 'DeskToolsBuild/plugins'),
    [string]$CertificateThumbprint,
    [string]$SignTool
)
$ErrorActionPreference = 'Stop'
$distribution = $PSScriptRoot
$source = Split-Path $distribution
if (!$QtRoot) { throw 'Provide the Qt MSVC x64 SDK through -QtRoot or QT_ROOT.' }
. (Join-Path $source 'package/qt-runtime.ps1')
$tools = Get-DeskToolsBuildTools
$qtBuild = Join-Path $BuildDir 'qt'
& $tools.CMake -S $source -B $qtBuild -G $tools.Generator -A x64 "-DCMAKE_PREFIX_PATH=$QtRoot" "-DDESKTOOLS_VERSION=$Version" -DDESK_BUILD_SEARCH_PLUGIN=ON
if ($LASTEXITCODE) { throw 'Could not configure the file search plugin' }
& $tools.CMake --build $qtBuild --config Release --target FileSearch --parallel 6
if ($LASTEXITCODE) { throw 'Could not build the file search plugin' }
$repo = [IO.Path]::GetFullPath($ReleaseRepository)
$artifact = (Resolve-Path -LiteralPath $ArtifactKey).Path
$agent = Join-Path $distribution 'Agent/Agent.csproj'
& $Dotnet build $agent -c Release --nologo
if ($LASTEXITCODE) { throw 'Could not build release tools' }
$cli = Join-Path $distribution 'Agent/bin/Release/net10.0/UpdateHelper.dll'
$sdkVersion = & $Dotnet --version | Select-Object -Last 1
$sdkLine = & $Dotnet --list-sdks | Where-Object { $_.StartsWith("$sdkVersion [") } | Select-Object -First 1
if ($sdkLine -notmatch '\[(.+)\]') { throw 'Could not locate the .NET SDK compiler' }
$compiler = Join-Path $Matches[1] "$sdkVersion/Roslyn/bincore/csc.dll"
$refs = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Reference Assemblies/Microsoft/Framework/.NETFramework/v4.8'
if (!(Test-Path -LiteralPath (Join-Path $refs 'mscorlib.dll'))) {
    $refs = Join-Path $env:WINDIR 'Microsoft.NET/Framework64/v4.0.30319'
}
$references = @('mscorlib','System','System.Core','System.Drawing','System.Windows.Forms') | ForEach-Object {
    "/reference:$(Join-Path $refs "$_.dll")"
}
$staging = Join-Path $BuildDir ([guid]::NewGuid().ToString('n'))
$icon = Join-Path $distribution '../package/app.ico'
$notes = @()
if ($NotesFile) { $notes += (Resolve-Path -LiteralPath $NotesFile).Path }
foreach ($plugin in @(@{Id='batch-rename'; Name='RenameFiles'}, @{Id='file-search'; Name='FileSearch'})) {
    $directory = Join-Path $staging $plugin.Id
    $null = New-Item -ItemType Directory -Path $directory -Force
    $exe = Join-Path $directory ($plugin.Name + '.exe')
    if ($plugin.Id -eq 'file-search') {
        Copy-Item -LiteralPath (Join-Path $qtBuild 'Release/FileSearch.exe') -Destination $exe
        Copy-DeskToolsQtRuntime $QtRoot $directory $tools.VisualStudio
        $licenses = Join-Path $directory 'licenses'
        $null = New-Item -ItemType Directory -Path $licenses
        foreach ($file in 'LGPL-3.0.txt','GPL-3.0.txt') {
            Copy-Item -LiteralPath (Join-Path $source "package/licenses/$file") -Destination $licenses
        }
    } else {
        & $Dotnet $compiler /noconfig /nologo /nostdlib+ /optimize+ /target:winexe /platform:x64 "/out:$exe" "/win32icon:$icon" @references (Join-Path $distribution 'Plugins/PluginWindow.cs') (Join-Path $distribution 'Plugins/RenameFiles.cs')
        if ($LASTEXITCODE) { throw "Could not build $($plugin.Id)" }
    }
    if ($CertificateThumbprint) {
        if (!$SignTool) { throw 'SignTool is required with a signing certificate' }
        & $SignTool sign /sha1 $CertificateThumbprint /fd SHA256 /tr 'http://timestamp.digicert.com' /td SHA256 $exe
        if ($LASTEXITCODE) { throw "Could not sign $exe" }
    }
    @{
        id=$plugin.Id; version=$Version; entry=($plugin.Name + '.exe'); minHost=$MinHost; protocol=1
    } | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $directory 'plugin.json') -Encoding utf8
    & $Dotnet $cli pack-plugin $directory $repo $plugin.Id $Version ($plugin.Name + '.exe') $MinHost '-' $artifact @notes
    if ($LASTEXITCODE) { throw "Could not package $($plugin.Id)" }
}
