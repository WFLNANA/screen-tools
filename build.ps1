param(
    [Parameter(Mandatory)][string]$QtRoot,
    [Parameter(Mandatory)][string]$FFmpeg,
    [string]$BuildDir=(Join-Path $env:LOCALAPPDATA 'DeskToolsBuild'),
    [string]$Output=(Join-Path (Split-Path $PSScriptRoot) '屏幕工具.exe')
)
$ErrorActionPreference='Stop'
$vswhere=Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs=& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$cm=Get-Command cmake.exe -ErrorAction SilentlyContinue
if($cm){$cm=$cm.Source}else{$cm=Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'}
& $cm -S $PSScriptRoot -B $BuildDir -G 'Visual Studio 17 2022' -A x64 "-DCMAKE_PREFIX_PATH=$QtRoot"
if($LASTEXITCODE){throw 'CMake configure failed'}
& $cm --build $BuildDir --config Release --parallel 6
if($LASTEXITCODE){throw 'C++ build failed'}
if(!((& $FFmpeg -hide_banner -encoders 2>&1 | Out-String) -match '\blibx264\b')){throw 'FFmpeg needs libx264'}
$stage=Join-Path $BuildDir ('stage-'+[guid]::NewGuid().ToString('n'))
$null=New-Item -Type Directory -Path $stage,(Join-Path $stage 'platforms'),(Join-Path $stage 'licenses')
Copy-Item (Join-Path $BuildDir 'Release\ScreenDesk.exe') $stage
foreach($name in 'Qt6Core','Qt6Gui','Qt6Widgets'){Copy-Item (Join-Path $QtRoot "bin\$name.dll") $stage}
Copy-Item (Join-Path $QtRoot 'plugins\platforms\qwindows.dll') (Join-Path $stage 'platforms')
Copy-Item $FFmpeg (Join-Path $stage 'ffmpeg.exe')
$crt=Get-ChildItem (Join-Path $vs 'VC\Redist\MSVC\*\x64\Microsoft.VC*.CRT') -Directory | Sort-Object FullName -Descending | Select-Object -First 1
if(!$crt){throw 'Visual C++ x64 Redistributable directory missing'}
Copy-Item (Join-Path $crt.FullName '*.dll') $stage
Copy-Item (Join-Path $PSScriptRoot 'package\licenses\*') (Join-Path $stage 'licenses')
python (Join-Path $PSScriptRoot 'package\package.py') $stage $Output
if($LASTEXITCODE){throw 'Portable packaging failed'}
Get-Item $Output | Select-Object FullName,Length

