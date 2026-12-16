param([switch]$SkipTests)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$qtTools = if ($env:LUMAWALL_QT_TOOLS) { $env:LUMAWALL_QT_TOOLS } else { 'D:\01_DevTools\QT\Tools' }
$qtPrefix = if ($env:LUMAWALL_QT_PREFIX) { $env:LUMAWALL_QT_PREFIX } else { 'D:\01_DevTools\QT\6.11.0\mingw_64' }
$cmake = Join-Path $qtTools 'CMake_64\bin\cmake.exe'
$ninjaDir = Join-Path $qtTools 'Ninja'
$mingwDir = Join-Path $qtTools 'mingw1310_64\bin'
if (-not (Test-Path $cmake)) { throw "CMake not found: $cmake (set LUMAWALL_QT_TOOLS)" }
if (-not (Test-Path (Join-Path $qtPrefix 'bin\Qt6Core.dll'))) { throw "Qt prefix not found: $qtPrefix (set LUMAWALL_QT_PREFIX)" }
$env:Path = "$mingwDir;$ninjaDir;$(Split-Path $cmake -Parent);$(Join-Path $qtPrefix 'bin');$env:Path"
$build = Join-Path $root 'build'
& $cmake -S $root -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$($qtPrefix -replace '\\', '/')"
if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed' }
& $cmake --build $build
if ($LASTEXITCODE -ne 0) { throw 'Compilation failed' }
if (-not $SkipTests) {
    & (Join-Path $build 'lumawall_tests.exe')
    if ($LASTEXITCODE -ne 0) { throw 'Unit tests failed' }
}
Write-Host "Build OK: $(Join-Path $build 'LumaWall.exe')"

