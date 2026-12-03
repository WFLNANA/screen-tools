param(
    [Parameter(Mandatory)][string]$ReleaseRepository,
    [Parameter(Mandatory)][string]$ArtifactKey,
    [string]$QtRoot = $env:QT_ROOT,
    [string]$Version = '1.0.2',
    [string]$MinHost = '1.0.0',
    [string]$NotesFile,
    [string]$Dotnet = 'dotnet',
    [string]$BuildDir = (Join-Path $env:LOCALAPPDATA 'DeskToolsBuild/calendar'),
    [string]$CertificateThumbprint,
    [string]$SignTool
)

$ErrorActionPreference = 'Stop'
if (!$QtRoot) { throw 'Provide the Qt MSVC x64 SDK through -QtRoot or QT_ROOT.' }
if ($CertificateThumbprint -and !$SignTool) { throw 'SignTool is required with a signing certificate.' }
. (Join-Path $PSScriptRoot '../package/qt-runtime.ps1')
$tools = Get-DeskToolsBuildTools
$source = Join-Path $PSScriptRoot 'Plugins/calendar'
$build = Join-Path $BuildDir 'qt'
& $tools.CMake -S $source -B $build -G $tools.Generator -A x64 "-DCMAKE_PREFIX_PATH=$QtRoot" "-DDESKTOOLS_CALENDAR_VERSION=$Version"
if ($LASTEXITCODE) { throw 'Could not configure the calendar plugin.' }
& $tools.CMake --build $build --config Release --target DeskCalendar --parallel 6
if ($LASTEXITCODE) { throw 'Could not build the calendar plugin.' }

$stage = Join-Path $BuildDir ('stage-' + [guid]::NewGuid().ToString('n'))
$licenses = Join-Path $stage 'licenses'
$formats = Join-Path $stage 'imageformats'
$null = New-Item -ItemType Directory -Path $stage,$licenses,$formats
$entry = 'DeskCalendar.exe'
$exe = Join-Path $stage $entry
Copy-Item -LiteralPath (Join-Path $build "Release/$entry") -Destination $exe
Copy-DeskToolsQtRuntime $QtRoot $stage $tools.VisualStudio
Copy-Item -LiteralPath (Join-Path $QtRoot 'plugins/imageformats/qjpeg.dll') -Destination $formats
foreach ($file in 'LGPL-3.0.txt','GPL-3.0.txt') {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot "../package/licenses/$file") -Destination $licenses
}
if ($CertificateThumbprint) {
    & $SignTool sign /sha1 $CertificateThumbprint /fd SHA256 /tr 'http://timestamp.digicert.com' /td SHA256 $exe
    if ($LASTEXITCODE) { throw 'Could not sign the calendar plugin.' }
}

@{id='calendar'; version=$Version; entry=$entry; minHost=$MinHost; protocol=1} |
    ConvertTo-Json | Set-Content -LiteralPath (Join-Path $stage 'plugin.json') -Encoding utf8
& $Dotnet build (Join-Path $PSScriptRoot 'Agent/Agent.csproj') -c Release --nologo
if ($LASTEXITCODE) { throw 'Could not build release tools.' }
$helper = Join-Path $PSScriptRoot 'Agent/bin/Release/net10.0/UpdateHelper.dll'
$notes = @()
if ($NotesFile) { $notes += (Resolve-Path -LiteralPath $NotesFile).Path }
$key = (Resolve-Path -LiteralPath $ArtifactKey).Path
& $Dotnet $helper pack-plugin $stage $ReleaseRepository calendar $Version $entry $MinHost '-' $key @notes
if ($LASTEXITCODE) { throw 'Could not package the calendar plugin.' }
