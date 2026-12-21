function Copy-DeskToolsOcrRuntime([string]$RuntimeDirectory, [string]$Destination) {
    $runtime = (Resolve-Path -LiteralPath $RuntimeDirectory).Path
    $null = [IO.Directory]::CreateDirectory($Destination)
    Copy-Item -LiteralPath (Join-Path $runtime 'tesseract.exe') -Destination $Destination
    Get-ChildItem -LiteralPath $runtime -Filter '*.dll' -File | Copy-Item -Destination $Destination
    $models = [IO.Directory]::CreateDirectory((Join-Path $Destination 'tessdata'))
    foreach ($file in 'chi_sim.traineddata','eng.traineddata') {
        Copy-Item -LiteralPath (Join-Path $runtime "tessdata/$file") -Destination $models.FullName
    }
    Copy-Item -LiteralPath (Join-Path $runtime 'licenses') -Destination $Destination -Recurse

    Push-Location -LiteralPath $Destination
    try {
        $languages = @(& '.\tesseract.exe' --list-langs --tessdata-dir tessdata 2>&1)
        if ($LASTEXITCODE -or 'chi_sim' -notin $languages -or 'eng' -notin $languages) {
            throw "The staged Tesseract runtime could not find both OCR models. $($languages -join ' ')"
        }
    } finally {
        Pop-Location
    }
}
