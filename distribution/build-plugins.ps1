param(
    [Parameter(Mandatory)][string]$ReleaseRepository,
    [Parameter(Mandatory)][string]$ArtifactKey,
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
    & $Dotnet $compiler /noconfig /nologo /nostdlib+ /optimize+ /target:winexe /platform:x64 "/out:$exe" "/win32icon:$icon" @references (Join-Path $distribution 'Plugins/PluginWindow.cs') (Join-Path $distribution ('Plugins/' + $plugin.Name + '.cs'))
    if ($LASTEXITCODE) { throw "Could not build $($plugin.Id)" }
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
