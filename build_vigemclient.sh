#!/bin/sh
# Builds the 32-bit ViGEmClient.dll that the shim loads for x360 / ds4 output, from the official source
# (https://github.com/nefarius/ViGEmClient, MIT). Needs: gcc-mingw-w64-i686 g++-mingw-w64-i686 git
#   usage: ./build_vigemclient.sh [path-to-ViGEmClient-checkout]    (cloned to ./ViGEmClient_src if omitted)
# On Windows you can instead open ViGEmClient.sln from that repository in Visual Studio and build
# "Release_DLL | x86" (the DLL must be 32-bit, GlovePIE is a 32-bit program).
set -e
SRC="${1:-ViGEmClient_src}"
[ -d "$SRC" ] || git clone --depth 1 https://github.com/nefarius/ViGEmClient.git "$SRC"
W=$(mktemp -d)
# The source includes <Windows.h>, <SetupAPI.h> ...; MinGW's headers are lower case on a case-sensitive host.
mkdir "$W/inc"; M=$(dirname "$(i686-w64-mingw32-gcc -print-file-name=include)")/../../../i686-w64-mingw32/include
[ -f "$M/windows.h" ] || M=/usr/i686-w64-mingw32/include
for p in Windows.h:windows.h SetupAPI.h:setupapi.h; do ln -s "$M/${p#*:}" "$W/inc/${p%%:*}"; done
i686-w64-mingw32-g++ -std=c++17 -O2 -shared -DVIGEM_DYNAMIC -DVIGEM_EXPORTS \
    -I"$W/inc" -I"$SRC/include" -I"$SRC/src" "$SRC/src/ViGEmClient.cpp" \
    -o ViGEmClient.dll -lsetupapi -static -static-libgcc -static-libstdc++ -s
rm -rf "$W"
echo "built ViGEmClient.dll (32-bit); put it next to PPT.dll"
