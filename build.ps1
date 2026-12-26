# Configure, build and test the add-ons.   powershell -ExecutionPolicy Bypass -File build.ps1 [Debug|Release]
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'scripts\devenv.ps1')

$config = if ($args[0]) { $args[0] } else { 'Release' }
$dir    = Join-Path $PSScriptRoot "build\$config"
# Never the mini player for one app only: package.py ships what is built here.
cmake -G Ninja -S $PSScriptRoot -B $dir "-DCMAKE_BUILD_TYPE=$config" "-DMINI_PLAYER_ONLY_APP="
if ($LASTEXITCODE -ne 0) { throw "cmake configure failed ($LASTEXITCODE)" }
cmake --build $dir
if ($LASTEXITCODE -ne 0) { throw "build failed ($LASTEXITCODE)" }
ctest --test-dir $dir --output-on-failure
if ($LASTEXITCODE -ne 0) { throw "tests failed ($LASTEXITCODE)" }
Write-Host "`nbuilt $dir"
