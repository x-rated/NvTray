#!/bin/sh
# potrebuje MinGW-w64 a hlavicky z https://github.com/NVIDIA/nvapi (cesta v $NVAPI)
x86_64-w64-mingw32-windres -I res res/app.rc -O coff -o app.res.o || exit 1
x86_64-w64-mingw32-g++ -std=c++17 -O2 -s -static -municode -mwindows -DUNICODE -D_UNICODE -I"${NVAPI:-nvapi}" src/main.cpp app.res.o -o NvTray.exe \
  -ladvapi32 -lgdi32 -lshlwapi -lcomdlg32 -lshell32 -lwinhttp -ldxgi -lole32 -luuid -ldwmapi -luxtheme -lpdh -lversion -lnetapi32 -lwindowscodecs || exit 1
rm app.res.o
