#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
py=.venv/bin/python
action=${1:-ports}
if [[ $action == ports ]]; then exec "$py" -m serial.tools.list_ports -v; fi
port=${2:?请指定 /dev/cu.xxx}
[[ -c "$port" ]] || { echo "找不到串口 $port"; exit 1; }
bsl=("$py" tools/cc2538-bsl.py -p "$port" -b 115200)
case "$action" in
  monitor) exec "$py" -m serial.tools.miniterm "$port" 115200 ;;
  probe|backup)
    size=64
    if [[ $action == backup ]]; then size=131072; fi
    mkdir -p backups
    dir=$(mktemp -d "backups/$action.XXXXXXXX")
    "${bsl[@]}" -r -a 0 -l "$size" "$dir/read.bin"
    [[ $(wc -c < "$dir/read.bin") -eq $size ]] || exit 1
    shasum -a 256 "$dir/read.bin"
    ;;
  flash)
    file=${3:?请指定编译生成的 bin}
    "$py" tools/check.py "$file"
    "${bsl[@]}" -e -w -v "$file" ;;
  *) echo 'ports | probe | backup | monitor | flash'; exit 1 ;;
esac
