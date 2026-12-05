$ErrorActionPreference = 'Stop'
$testDir = $PSScriptRoot
$gcc = 'D:\baiduziyuan\鹏哥VScode安装包w64devkit\w64devkit\bin\gcc.exe'
if (-not (Test-Path -LiteralPath $gcc)) { $gcc='gcc' }
foreach ($test in @('test_measure_demo','test_hmi_app')) {
    & $gcc '-std=c99' '-Wall' '-Wextra' '-Werror' '-I' "$testDir\stubs" "$testDir\$test.c" "$testDir\..\User\measure_demo.c" '-o' "$testDir\$test.exe"
    if ($LASTEXITCODE -ne 0) { throw "Compilation failed: $test" }
    & "$testDir\$test.exe"
    if ($LASTEXITCODE -ne 0) { throw "Test failed: $test" }
}
& $gcc '-std=c99' '-Wall' '-Wextra' '-Werror' "$testDir\test_tdc_gp22.c" "$testDir\..\User\tdc_gp22.c" '-o' "$testDir\test_tdc_gp22.exe"
if ($LASTEXITCODE -ne 0) { throw "Compilation failed: test_tdc_gp22" }
& "$testDir\test_tdc_gp22.exe"
if ($LASTEXITCODE -ne 0) { throw "Test failed: test_tdc_gp22" }
& $gcc '-std=c99' '-Wall' '-Wextra' '-Werror' "$testDir\test_fpga_spi_link.c" "$testDir\..\User\fpga_spi_link.c" '-o' "$testDir\test_fpga_spi_link.exe"
if ($LASTEXITCODE -ne 0) { throw "Compilation failed: test_fpga_spi_link" }
& "$testDir\test_fpga_spi_link.exe"
if ($LASTEXITCODE -ne 0) { throw "Test failed: test_fpga_spi_link" }
