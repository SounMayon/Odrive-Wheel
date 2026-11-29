$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$Cxx = Get-Command c++ -ErrorAction SilentlyContinue
if (-not $Cxx) { $Cxx = Get-Command g++ -ErrorAction SilentlyContinue }
if (-not $Cxx) { throw 'No c++/g++ found. Run this test in WSL or install a C++ compiler.' }

$DecodeOut = Join-Path $env:TEMP 'test_t300_decode.exe'
& $Cxx.Source -std=c++17 -Wall -Wextra -Werror `
  -I (Join-Path $Root 'files/Odrive-Wheel/inc') `
  (Join-Path $Root 'tests/test_t300_decode.cpp') `
  -o $DecodeOut
if ($LASTEXITCODE -ne 0) { throw 'Decoder test compilation failed.' }
& $DecodeOut
if ($LASTEXITCODE -ne 0) { throw 'Decoder test failed.' }

$DriverOut = Join-Path $env:TEMP 'test_t300_driver_native.exe'
& $Cxx.Source -std=c++17 -Wall -Wextra -Werror `
  -I (Join-Path $Root 'tests/stubs') `
  -I (Join-Path $Root 'files/Odrive-Wheel/inc') `
  (Join-Path $Root 'files/Odrive-Wheel/src/t300_buttons.cpp') `
  (Join-Path $Root 'tests/test_t300_driver_native.cpp') `
  -o $DriverOut
if ($LASTEXITCODE -ne 0) { throw 'Driver integration test compilation failed.' }
& $DriverOut
if ($LASTEXITCODE -ne 0) { throw 'Driver integration test failed.' }
