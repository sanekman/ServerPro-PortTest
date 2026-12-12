#!/bin/sh
set -eu
: "${WATCOM:?Set WATCOM to the Open Watcom 1.9 directory}"
export PATH="$WATCOM/binl:$PATH"
ow() {
    tool=$1
    shift
    ${EMULATOR:-} "$WATCOM/binl/$tool" "$@"
}
export INCLUDE="$WATCOM/h:$WATCOM/h/win"
ow wcc -q -bt=windows -i=.. -ml -zw -2 -fo=p16.obj ports.c
ow wrc -q -r -bt=windows -fo=p16.res ports.rc
ow wlink system windows option quiet,stack=12000,resource=p16.res name PORT16.EXE file p16.obj library commdlg
export INCLUDE="$WATCOM/h:$WATCOM/h/nt:$WATCOM/h/nt/ddk"
ow wcc386 -q -bt=nt -i=.. -3r -fo=p32.obj ports.c
ow wrc -q -r -dUSB_VIEW -bt=nt -fo=p32.res ports.rc
ow wlink system nt_win option quiet,resource=p32.res name PORT32.EXE file p32.obj library comdlg32
