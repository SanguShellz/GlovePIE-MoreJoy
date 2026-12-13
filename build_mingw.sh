#!/bin/sh
# Needs: gcc-mingw-w64-i686   (apt install gcc-mingw-w64-i686)
# (ViGEmClient.dll for x360 / ds4 output via ViGEmBus is built separately: ./build_vigemclient.sh.
#  The VIIPER backend needs no extra DLL: it talks to a running VIIPER server over TCP via ws2_32.)
i686-w64-mingw32-gcc -O2 -shared -o PPT.dll morejoy.c ppt.def -static -static-libgcc -s -lws2_32
