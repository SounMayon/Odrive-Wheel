param(
    [string]$RepoRoot = (Get-Location).Path
)
$ErrorActionPreference = 'Stop'
$RepoRoot = (Resolve-Path $RepoRoot).Path
if (Test-Path (Join-Path $RepoRoot 'Odrive-Wheel/src/t300_buttons.cpp')) {
    $Project = Join-Path $RepoRoot 'Odrive-Wheel'
} elseif (Test-Path (Join-Path $RepoRoot 'src/t300_buttons.cpp')) {
    $Project = $RepoRoot
} else {
    throw "Cannot find Odrive-Wheel/src/t300_buttons.cpp under $RepoRoot"
}
$Cxx = Get-Command c++ -ErrorAction SilentlyContinue
if (-not $Cxx) { $Cxx = Get-Command g++ -ErrorAction SilentlyContinue }
if (-not $Cxx) { throw 'No c++/g++ found. Run this test in WSL or install a C++ compiler.' }
$Here = Split-Path -Parent $MyInvocation.MyCommand.Path
$Tmp = [System.IO.Path]::GetTempPath()
$DecodeExe = Join-Path $Tmp 'test_t300_decode_repo.exe'
& $Cxx.Source -std=c++17 -Wall -Wextra -Werror `
    -I (Join-Path $Project 'inc') `
    (Join-Path $Here 'test_t300_decode.cpp') -o $DecodeExe
if ($LASTEXITCODE -ne 0) { throw 'Decoder test compilation failed.' }
& $DecodeExe
if ($LASTEXITCODE -ne 0) { throw 'Decoder test failed.' }
$DriverExe = Join-Path $Tmp 'test_t300_driver_repo.exe'
& $Cxx.Source -std=c++17 -Wall -Wextra -Werror `
    -I (Join-Path $Here 'stubs') `
    -I (Join-Path $Project 'inc') `
    (Join-Path $Project 'src/t300_buttons.cpp') `
    (Join-Path $Here 'test_t300_driver_native.cpp') -o $DriverExe
if ($LASTEXITCODE -ne 0) { throw 'Driver integration test compilation failed.' }
& $DriverExe
if ($LASTEXITCODE -ne 0) { throw 'Driver integration test failed.' }
