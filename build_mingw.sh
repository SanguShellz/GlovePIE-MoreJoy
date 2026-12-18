#!/bin/sh
# Needs: gcc-mingw-w64-i686   (apt install gcc-mingw-w64-i686)
# Builds both DLLs into bin/Release/ (same place as the Visual Studio build):
#   PPT.dll          the PPJoy emulation shim
#   MSRKinectNui.dll the Kinect SDK 1.8 shim for GlovePIE's Kinect support
# Both must be 32-bit: GlovePIE is a 32-bit program.
# (ViGEmClient.dll for x360 / ds4 output via ViGEmBus is built separately: ./build_vigemclient.sh.
#  The VIIPER backend needs no extra DLL: it talks to a running VIIPER server over TCP via ws2_32.)
set -e
cd "$(dirname "$0")"
mkdir -p bin/Release
(cd PPT    && i686-w64-mingw32-gcc -O2 -shared -o ../bin/Release/PPT.dll morejoy.c ppt.def -static -static-libgcc -s -lws2_32)
(cd Kinect && i686-w64-mingw32-gcc -std=gnu11 -O2 -Wall -Wextra -shared -o ../bin/Release/MSRKinectNui.dll msrkinectnui.c msrkinectnui.def -static -static-libgcc -s -loleaut32 -lversion)
echo "built bin/Release/PPT.dll and bin/Release/MSRKinectNui.dll (32-bit)"
