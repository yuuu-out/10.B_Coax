#!/bin/zsh
set -eu
cd "${0:A:h}"
exec "/Applications/Visual Studio Code.app/Contents/Resources/app/bin/code" \
  --new-window --profile "STM32 Development" "$PWD/10.B_Coax.code-workspace"
