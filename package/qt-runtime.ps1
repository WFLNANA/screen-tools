function Get-DeskToolsBuildTools {
    $vswhere = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio/Installer/vswhere.exe'
    $vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -format json | ConvertFrom-Json
    if (!$vs) { throw 'Visual Studio with x64 C++ tools is required' }
    $generator = if ([version]$vs.installationVersion -ge [version]'18.0') { 'Visual Studio 18 2026' } else { 'Visual Studio 17 2022' }
    $cm = Get-Command cmake.exe -ErrorAction SilentlyContinue
    $cmake = if ($cm) { $cm.Source } else {
        Join-Path $vs.installationPath 'Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
    }
    [pscustomobject]@{ CMake = $cmake; Generator = $generator; VisualStudio = $vs.installationPath }
}

function Copy-DeskToolsQtRuntime([string]$QtRoot, [string]$Destination, [string]$VisualStudio) {
    $platforms = Join-Path $Destination 'platforms'
    $null = New-Item -ItemType Directory -Path $platforms -Force
    foreach ($name in 'Qt6Core','Qt6Gui','Qt6Widgets') {
        Copy-Item -LiteralPath (Join-Path $QtRoot "bin/$name.dll") -Destination $Destination
    }
    Copy-Item -LiteralPath (Join-Path $QtRoot 'plugins/platforms/qwindows.dll') -Destination $platforms
    $crt = Get-ChildItem (Join-Path $VisualStudio 'VC/Redist/MSVC/*/x64/Microsoft.VC*.CRT') -Directory |
        Sort-Object FullName -Descending | Select-Object -First 1
    if (!$crt) { throw 'Visual C++ x64 Redistributable directory missing' }
    Copy-Item (Join-Path $crt.FullName '*.dll') $Destination
}
