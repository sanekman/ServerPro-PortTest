#!/bin/sh
set -e
cd "$(dirname "$0")"
i686-w64-mingw32-windres --preprocessor=i686-w64-mingw32-gcc-posix --preprocessor-arg=-E --preprocessor-arg=-xc --preprocessor-arg=-DRC_INVOKED -c 65001 ui.rc -O coff -o ui-xp.o
i686-w64-mingw32-gcc-posix -Wall -Wextra -Os -s -mwindows -static -Wl,--major-subsystem-version,5,--minor-subsystem-version,1 ports.c ui-xp.o -o Ports.exe
