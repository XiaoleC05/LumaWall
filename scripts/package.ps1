param([switch]$SkipBuild)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
if (-not $SkipBuild) {
    & (Join-Path $PSScriptRoot 'build.ps1')
    if ($LASTEXITCODE -ne 0) { throw 'build.ps1 failed' }
}
$qtTools = if ($env:LUMAWALL_QT_TOOLS) { $env:LUMAWALL_QT_TOOLS } else { 'D:\01_DevTools\QT\Tools' }
$qtPrefix = if ($env:LUMAWALL_QT_PREFIX) { $env:LUMAWALL_QT_PREFIX } else { 'D:\01_DevTools\QT\6.11.0\mingw_64' }
$windeployqt = Join-Path $qtPrefix 'bin\windeployqt.exe'
if (-not (Test-Path $windeployqt)) { throw "windeployqt not found: $windeployqt" }
$version = '1.0.0'
$distRoot = Join-Path $root 'dist'
$dist = Join-Path $distRoot 'LumaWall'
$zip = Join-Path $distRoot "LumaWall-$version-win64.zip"
if (Test-Path -LiteralPath $dist) { Remove-Item -LiteralPath $dist -Recurse -Force }
New-Item -ItemType Directory -Force -Path $dist, (Join-Path $dist 'engine'), (Join-Path $dist 'licenses\frame-rust'), (Join-Path $dist 'docs') | Out-Null
Copy-Item (Join-Path $root 'build\LumaWall.exe') (Join-Path $dist 'LumaWall.exe') -Force
Copy-Item (Join-Path $root 'third_party\frame-rust\bin\frame-tools.exe') (Join-Path $dist 'engine\frame-tools.exe') -Force
Copy-Item (Join-Path $root 'third_party\frame-rust\bin\libmpv-2.dll') (Join-Path $dist 'engine\libmpv-2.dll') -Force
& $windeployqt --release --no-translations --no-system-d3d-compiler --no-opengl-sw --compiler-runtime --dir $dist (Join-Path $dist 'LumaWall.exe') 2>&1 | Select-Object -Last 8
if ($LASTEXITCODE -ne 0) { throw 'windeployqt failed' }
Copy-Item (Join-Path $root 'README.md') (Join-Path $dist 'README.md') -Force
Copy-Item (Join-Path $root 'docs\*') (Join-Path $dist 'docs') -Recurse -Force
$licSrc = Join-Path $root 'third_party\frame-rust'
$licDst = Join-Path $dist 'licenses\frame-rust'
foreach ($name in @('ORIGIN.md','LICENSE-MIT','LICENSE-APACHE','LICENSE-LGPL-2.1.txt','LICENSE-MPL-2.0.txt','THIRD_PARTY_NOTICES.txt')) {
    Copy-Item (Join-Path $licSrc $name) (Join-Path $licDst $name) -Force
}
if (Test-Path -LiteralPath $zip) { Remove-Item -LiteralPath $zip -Force }
Compress-Archive -Path $dist -DestinationPath $zip -CompressionLevel Optimal
$hash = (Get-FileHash $zip -Algorithm SHA256).Hash.ToLower()
"$hash  LumaWall-$version-win64.zip" | Set-Content (Join-Path $distRoot 'SHA256SUMS.txt') -Encoding ASCII
$folderMb = [math]::Round(((Get-ChildItem $dist -Recurse -File | Measure-Object Length -Sum).Sum) / 1MB, 1)
$zipMb = [math]::Round((Get-Item $zip).Length / 1MB, 1)
Write-Host "Package OK: $dist ($folderMb MB)"
Write-Host "Archive: $zip ($zipMb MB)"
Write-Host "SHA256: $hash"

