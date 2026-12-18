$ErrorActionPreference = 'Stop'
$testDir = $PSScriptRoot
$gcc = 'D:\baiduziyuan\鹏哥VScode安装包w64devkit\w64devkit\bin\gcc.exe'
if (-not (Test-Path -LiteralPath $gcc)) { $gcc='gcc' }
foreach ($test in @('test_hmi_app','test_fpga_spi_link')) {
    $extra = @()
    if ($test -eq "test_hmi_app") { $extra = @("$testDir\..\User\cable_meter.c", "$testDir\..\User\cable_cal.c", "$testDir\..\User\cap_console.c", "$testDir\..\User\tdc_pulse_test.c", "$testDir\..\User\tdc_gp22.c") }
    & $gcc '-std=c99' '-Wall' '-Wextra' '-Werror' '-DCOAX_HOST_TEST' '-I' "$testDir\stubs" "$testDir\$test.c" "$testDir\..\User\fpga_spi_link.c" @extra '-lm' '-o' "$testDir\$test.exe"
    if ($LASTEXITCODE -ne 0) { throw "Compilation failed: $test" }
    & "$testDir\$test.exe"
    if ($LASTEXITCODE -ne 0) { throw "Test failed: $test" }
}
& $gcc '-std=c99' '-Wall' '-Wextra' '-Werror' "$testDir\test_cable_cal.c" "$testDir\..\User\cable_cal.c" '-o' "$testDir\test_cable_cal.exe"
if ($LASTEXITCODE -ne 0) { throw "Compilation failed: test_cable_cal" }
& "$testDir\test_cable_cal.exe"
if ($LASTEXITCODE -ne 0) { throw "Test failed: test_cable_cal" }
& $gcc '-std=c99' '-Wall' '-Wextra' '-Werror' "$testDir\test_tdc_gp22.c" "$testDir\..\User\tdc_gp22.c" '-o' "$testDir\test_tdc_gp22.exe"
if ($LASTEXITCODE -ne 0) { throw "Compilation failed: test_tdc_gp22" }
& "$testDir\test_tdc_gp22.exe"
if ($LASTEXITCODE -ne 0) { throw "Test failed: test_tdc_gp22" }
& $gcc '-std=c99' '-Wall' '-Wextra' '-Werror' "$testDir\test_tdc_pulse_test.c" "$testDir\..\User\tdc_pulse_test.c" "$testDir\..\User\tdc_gp22.c" '-o' "$testDir\test_tdc_pulse_test.exe"
if ($LASTEXITCODE -ne 0) { throw "Compilation failed: test_tdc_pulse_test" }
& "$testDir\test_tdc_pulse_test.exe"
if ($LASTEXITCODE -ne 0) { throw "Test failed: test_tdc_pulse_test" }
