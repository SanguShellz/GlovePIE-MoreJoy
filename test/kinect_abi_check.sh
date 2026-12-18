#!/bin/bash
# Static ABI check for Kinect/msrkinectnui.c (needs i686-w64-mingw32-gcc + objdump; skipped if missing).
# Nothing here talks to a Kinect. It verifies what GlovePIE 0.46's code (found by disassembly) relies on:
#   - the DLL is 32-bit and exports exactly the eight names GlovePIE looks up, undecorated
#   - every INuiInstance method pops the number of stack bytes its __thiscall caller pushed
#     (a wrong count silently corrupts GlovePIE's stack)
set -e
cd "$(dirname "$0")/../Kinect"
if ! command -v i686-w64-mingw32-gcc >/dev/null || ! command -v i686-w64-mingw32-objdump >/dev/null; then
  echo "kinect_abi_check: SKIPPED (no mingw-w64 i686 toolchain)"; exit 0
fi
T=$(mktemp -d); trap 'rm -rf $T' EXIT
OBJ=i686-w64-mingw32-objdump
i686-w64-mingw32-gcc -std=gnu11 -O2 -Wall -Wextra -c msrkinectnui.c -o $T/k.o
i686-w64-mingw32-gcc -std=gnu11 -O2 -shared -o $T/MSRKinectNui.dll $T/k.o msrkinectnui.def -static -static-libgcc -s -loleaut32 -lversion
rc=0
fail() { echo "FAIL: $*"; rc=1; }

file $T/MSRKinectNui.dll | grep -q "PE32 executable (DLL).*80386" || fail "not a 32-bit DLL"

want="MSR_NUIGetDeviceCount MSR_NuiCreateInstanceByIndex MSR_NuiDestroyInstance MSR_NuiGetPropsBlob MSR_NuiGetPropsType MSR_NuiSetDeviceStatusCallback NuiInitialize NuiShutdown"
got=$($OBJ -p $T/MSRKinectNui.dll | sed -n '/Ordinal\/Name Pointer/,/^$/p' | sed -n 's/^[[:space:]]*\[ *[0-9]*\] //p' | sort | tr '\n' ' ' | sed 's/ $//')
[ "$got" = "$(echo $want | tr ' ' '\n' | sort | tr '\n' ' ' | sed 's/ $//')" ] || fail "exports differ: $got"

# method -> stack bytes popped on return (4 bytes per argument after `this`; 0 = plain ret)
check() {
  local fn=$1 bytes=$2 ret
  ret=$($OBJ -d -M intel $T/k.o | awk -v f="$fn" '$2 ~ "^<(@|_)"f"(@[0-9]+)?>:$" {p=1;next} p&&/\tret/{print;exit}')
  [ -n "$ret" ] || { fail "$fn not found"; return; }
  if [ "$bytes" = 0 ]; then echo "$ret" | grep -qE 'ret *$' || fail "$fn: expected plain ret, got: $ret"
  else echo "$ret" | grep -qE "ret +0x$(printf '%x' $bytes)\$" || fail "$fn: expected ret 0x$(printf '%x' $bytes), got: $ret"; fi
}
check I_InstanceIndex 0      # slot 0
check I_NuiInitialize 4      # slot 1: (flags)
check I_NuiShutdown   0      # slot 2
check I_ElevSet       4      # slot 7: (LONG)
check I_ElevGet       4      # slot 8: (LONG*)
check I_SkelEnable    8      # slot 9: (HANDLE, DWORD)
check I_SkelDisable   0      # slot 10
check I_SkelNext      8      # slot 11: (DWORD ms, frame*)
check I_Smooth        8      # slot 12: (frame*, params*)
check I_InstanceName  0      # slot 15

[ $rc = 0 ] && echo "kinect_abi_check: OK" || echo "kinect_abi_check: FAILED"
exit $rc
