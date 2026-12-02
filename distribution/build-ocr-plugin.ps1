param(
    [Parameter(Mandatory)][string]$RuntimeDirectory,
    [Parameter(Mandatory)][string]$ReleaseRepository,
    [Parameter(Mandatory)][string]$ArtifactKey,
    [string]$Version = '1.0.0',
    [string]$MinHost = '1.0.8',
    [string]$NotesFile,
    [string]$Dotnet = 'dotnet'
)
$ErrorActionPreference = 'Stop'
if ([version]$MinHost -lt [version]'1.0.8') {
    throw 'The screenshot OCR integration requires host version 1.0.8 or later.'
}

$runtime = (Resolve-Path -LiteralPath $RuntimeDirectory).Path
$repo = [IO.Path]::GetFullPath($ReleaseRepository)
$key = (Resolve-Path -LiteralPath $ArtifactKey).Path
$entry = 'tesseract.exe'
$id = 'screenshot-ocr'
$notes = @()
if ($NotesFile) { $notes += (Resolve-Path -LiteralPath $NotesFile).Path }

$tempRoot = [IO.Path]::GetFullPath([IO.Path]::GetTempPath())
$stage = [IO.Directory]::CreateDirectory((Join-Path $tempRoot ('JianAssistantOcr-' + [guid]::NewGuid()))).FullName
try {
    Copy-Item -LiteralPath (Join-Path $runtime $entry) -Destination $stage
    Get-ChildItem -LiteralPath $runtime -Filter '*.dll' -File | Copy-Item -Destination $stage
    $models = New-Item -ItemType Directory -Path (Join-Path $stage 'tessdata')
    foreach ($file in 'chi_sim.traineddata','eng.traineddata') {
        Copy-Item -LiteralPath (Join-Path $runtime "tessdata/$file") -Destination $models.FullName
    }
    Copy-Item -LiteralPath (Join-Path $runtime 'licenses') -Destination $stage -Recurse

    Push-Location -LiteralPath $stage
    try {
        $languages = @(& ".\$entry" --list-langs --tessdata-dir tessdata)
        if ($LASTEXITCODE -or 'chi_sim' -notin $languages -or 'eng' -notin $languages) {
            throw 'The staged Tesseract runtime could not load both OCR models.'
        }
    } finally {
        Pop-Location
    }

    @{id=$id; version=$Version; entry=$entry; minHost=$MinHost; protocol=1} |
        ConvertTo-Json | Set-Content -LiteralPath (Join-Path $stage 'plugin.json') -Encoding utf8
    & $Dotnet build (Join-Path $PSScriptRoot 'Agent/Agent.csproj') -c Release --nologo
    if ($LASTEXITCODE) { throw 'Could not build release tools.' }
    $cli = Join-Path $PSScriptRoot 'Agent/bin/Release/net10.0/UpdateHelper.dll'
    & $Dotnet $cli pack-plugin $stage $repo $id $Version $entry $MinHost '-' $key @notes
    if ($LASTEXITCODE) { throw "Could not package $id." }
} finally {
    if ([IO.Path]::GetDirectoryName($stage) -ieq [IO.Path]::TrimEndingDirectorySeparator($tempRoot)) {
        [IO.Directory]::Delete($stage, $true)
    }
}
