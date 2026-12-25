#!/bin/zsh
# 本机独立构建，所有 PATH 修改只影响当前进程，不含下载或调试动作。
set -euo pipefail
coax_bundle_root="${COAX_ST_BUNDLE_ROOT:-$HOME/Library/Application Support/stm32cube/bundles}"
path=("$coax_bundle_root/gnu-tools-for-stm32/15.3.1+st.1/bin"
      "$coax_bundle_root/gnu-gdb-for-stm32/15.3.1+st.1/bin"
      "$coax_bundle_root/cmake/4.4.3+st.1/CMake.app/Contents/bin"
      "$coax_bundle_root/ninja/1.13.2+st.1/bin" $path)
export PATH
for tool in arm-none-eabi-gcc arm-none-eabi-gdb cmake ninja python3; do command -v "$tool" >/dev/null; done
coax_variant="${1:-Debug}"
case "$coax_variant" in
  Debug) coax_preset=mac-debug ;;
  Release) coax_preset=mac-release ;;
  *) print -u2 '用法 ./build.zsh [Debug|Release]'; exit 64 ;;
esac
cd "${0:A:h}"
mkdir -p build/logs
{
  arm-none-eabi-gcc --version
  cmake --version
  ninja --version
  cmake --preset "$coax_preset"
  cmake --build --preset "$coax_preset" --verbose
  python3 -E verify_elf.py "build/$coax_variant"
  arm-none-eabi-gdb -nx -batch -ex 'info address Reset_Handler' -ex 'info address main' -ex 'info line main' "build/$coax_variant/Coax_10B_LM393.elf"
} 2>&1 | tee "build/logs/$coax_variant.log"
