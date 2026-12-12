#!/bin/sh
set -eu
export PATH="$WATCOM/binl:$PATH"
: "${WATCOM:?Set WATCOM to Open Watcom 1.9}"
export INCLUDE="$WATCOM/h"
${EMULATOR:-} "$WATCOM/binl/wcc" -q -bt=dos -0 -ms -fo=porttest.obj PORTTEST.C
${EMULATOR:-} "$WATCOM/binl/wlink" system dos option quiet,stack=8192 name PORTTEST.EXE file porttest.obj
