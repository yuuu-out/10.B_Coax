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
