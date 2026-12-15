#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
src=$(pwd -P)
dest=${1:-$src}
mkdir -p "$dest"
cd "$dest"
if [[ $(pwd -P) != "$src" ]]; then
  files=(app vendor cmake tools .vscode .gitignore CMakeLists.txt CMakePresets.json README.md install.command)
  for item in "${files[@]}" build .venv; do
    if [[ -e "$item" || -L "$item" ]]; then echo "停止，已有 $dest/$item"; exit 1; fi
  done
  for item in "${files[@]}"; do cp -R "$src/$item" .; done
fi
export PATH="/opt/homebrew/bin:/usr/local/bin:$PATH"
if [[ -x "$dest/.toolchain/bin/arm-none-eabi-gcc" ]]; then
  export PATH="$dest/.toolchain/bin:$PATH"
fi
need_brew() {
  command -v brew >/dev/null || { echo '需要 Homebrew，请从 https://brew.sh 安装后在工程目录运行 bash install.command'; exit 1; }
}
for tool in cmake ninja python3; do
  if ! command -v "$tool" >/dev/null; then need_brew; brew install "$tool"; fi
done
if ! command -v arm-none-eabi-gcc >/dev/null || [[ $(arm-none-eabi-gcc -print-file-name=nano.specs) == nano.specs ]]; then
  need_brew
  brew install --cask gcc-arm-embedded
fi
python3 -m venv .venv
source .venv/bin/activate
python -m pip install pyserial==3.5
for preset in debug release; do
  cmake --preset "$preset"
  cmake --build --preset "$preset"
done
python tools/cc2538-bsl.py -h >/dev/null
echo "完成 $(pwd)  未烧录"
python -m serial.tools.list_ports -v
