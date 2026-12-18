#!/bin/bash
# Host-side tests (Linux/macOS, gcc). Needs ../redist/morejoy.ini. Windows-only parts are not covered.
set -e
cd "$(dirname "$0")"
T=$(mktemp -d)
gcc -std=c11 -Wall -Wextra -I../PPT padmap_test.c -o $T/padmap_test && $T/padmap_test
gcc -std=gnu11 -Wall -Wextra -I../PPT viiper_test.c -o $T/viiper_test -pthread && $T/viiper_test
gcc -std=gnu11 -fshort-wchar -w -Iwinstub -I../PPT shim_test.c -o $T/shim_test -lm -pthread
# mk <name> <PPJoy1 value> [backend]   (a backend also points [VIIPER] Port at the fake server)
mk() {
  sed "s/^PPJoy1=.*/PPJoy1=$2/" ../redist/morejoy.ini > $T/$1.ini
  [ -n "$3" ] && sed -i "s/^Backend=.*/Backend=$3/; s/^Port=.*/Port=38242/" $T/$1.ini
  return 0
}
rc=0
run() { name=$1; dev=$2; be=$3; shift 3; mk $name $dev $be; $T/shim_test $T/$name.ini $name "$@" || rc=1; }
run vjoy_only 1 ""
run x360 x360 ""
run ds4 ds4 ""
run mirror 1+x360 ""
run novigem_fallback 1+x360 "" novigem
run novigem x360 "" novigem
run connectfail x360 "" connectfail
run addfail x360 "" addfail
run none none ""
# VIIPER backend (fake server on 127.0.0.1:38242)
run viiper_x360 x360 viiper srv novigem novjoy
run viiper_ds4 ds4 viiper srv novigem novjoy
run viiper_noserver x360 viiper novigem novjoy
run viiper_adderr x360 viiper srv_adderr novigem novjoy
run viiper_mirror 1+x360 viiper srv novigem
run viiper_replug x360 viiper srv_drop novigem novjoy
rm -rf $T
# Kinect shim: static ABI check (skipped without a mingw-w64 i686 toolchain)
bash ./kinect_abi_check.sh || rc=1
[ $rc = 0 ] && echo "ALL PASSED" || echo "SOME FAILED"
exit $rc
