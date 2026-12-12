#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
for cpu in i686 x86_64; do
    case "$cpu" in
        i686) arch=x86 ;;
        x86_64) arch=x64 ;;
    esac
    prefix="$cpu-w64-mingw32"
    compiler="$prefix-gcc-posix"
    "$prefix-windres" --preprocessor="$compiler" --preprocessor-arg=-E --preprocessor-arg=-xc --preprocessor-arg=-DRC_INVOKED -DPORT_MODERN -c 65001 ui.rc -O coff -o "modern/ui-$arch.o"
    "$compiler" -DPORT_MODERN -Wall -Wextra -Werror -Os -s -mwindows -static -Wl,--major-subsystem-version,6,--minor-subsystem-version,2 ports.c "modern/ui-$arch.o" -o "modern/PortTest-$arch.exe" -lcomctl32
done
