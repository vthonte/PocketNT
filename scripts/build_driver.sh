#!/usr/bin/env bash
# Builds pntd3d.dll, the Direct3D driver Windows loads for the phone's GPU, with zig (which has the
# Windows headers and import libraries). It goes into Windows/System32 of the root filesystem.
set -euo pipefail
cd "$(dirname "$0")/.."
command -v zig >/dev/null || { echo "zig is not installed" >&2; exit 1; }
# For x64 programs on ARM64, the graphics and sound drivers are built as ARM64EC code with llvm-mingw when it
# is installed, so that the translator does not run them; -mguard=cf sends calls back into x64 through Windows'
# checker, and -static keeps C++'s runtime inside each DLL. pntui64.dll stays x64 for its naked thunks, and a
# Windows for x64 gets the plain x64 builds from build/guest/x64/.
ec=0
if command -v arm64ec-w64-mingw32-clang++ >/dev/null && command -v arm64ec-w64-mingw32-windres >/dev/null; then
    ec=1
elif [ "${POCKETNT_REQUIRE_ARM64EC:-0}" = 1 ] || [ "${POCKETNT_RELEASE:-0}" = 1 ]; then
    echo "arm64ec-w64-mingw32-clang++ is not installed" >&2
    exit 1
else
    echo "[driver] no llvm-mingw: 64-bit drivers built as x64" >&2
fi
mkdir -p build/guest/x64
# Each is made for three processors: x64 programs on ARM64 load the ones with 64 in their names, those with 32
# go into Windows/SysWOW64 without it, and those in build/guest/x64/ go into Windows/System32 of a Windows for x64.
build() {
cpu=$1 dir=$2 to=$3
zig c++ -target $cpu-windows-gnu -O2 -s -fno-exceptions -fno-rtti -shared \
    -Wall -Wno-unused-parameter -Wno-missing-field-initializers -Wno-cast-function-type -Wno-pragma-pack \
    -o ${dir}pntd3d$to.dll driver/umd/*.cpp driver/umd/pntd3d.rc driver/umd/pntd3d.def -luser32 -lntdll
rm -f ${dir}pntd3d$to.lib ${dir}pntd3d$to.pdb
echo "[driver] ${dir}pntd3d$to.dll"
# pntaudio.dll, the audio library programs find where Windows' own would need a sound card's driver.
zig c++ -target $cpu-windows-gnu -std=c++20 -O2 -s -fno-exceptions -fno-rtti -fms-extensions -shared \
    -Wall -Wno-unused-parameter -Wno-missing-field-initializers \
    -o ${dir}pntaudio$to.dll driver/audio/*.cpp driver/audio/pntaudio.def -lole32 -luser32
rm -f ${dir}pntaudio$to.lib ${dir}pntaudio$to.pdb
echo "[driver] ${dir}pntaudio$to.dll"
# pntcamera.dll, the Media Foundation video capture shim backed by Android's Camera2 daemon.
zig c++ -target $cpu-windows-gnu -std=c++20 -O2 -s -fno-exceptions -fno-rtti -fms-extensions -shared \
    -Wall -Wno-unused-parameter -Wno-missing-field-initializers \
    -o ${dir}pntcamera$to.dll driver/camera/*.cpp driver/camera/pntcamera.def -lole32 -loleaut32 -lmfplat -lmfuuid -luser32
rm -f ${dir}pntcamera$to.lib ${dir}pntcamera$to.pdb
echo "[driver] ${dir}pntcamera$to.dll"
# Optional pntmf.dll forwarder (generated from Windows' mf.dll via scripts/gen_mf_forwarders.py).
if [ -f driver/camera/pntmf.def ]; then
    zig c++ -target $cpu-windows-gnu -O2 -s -shared -o ${dir}pntmf$to.dll driver/camera/pntmf_stub.c driver/camera/pntmf.def
    rm -f ${dir}pntmf$to.lib ${dir}pntmf$to.pdb
    echo "[driver] ${dir}pntmf$to.dll"
fi
# DirectShow devenum.dll forwarder (video capture devices -> pntcamera.dll).
zig c++ -target $cpu-windows-gnu -O2 -s -shared -o ${dir}pntdevenum$to.dll driver/camera/pntmf_stub.c driver/camera/pntdevenum.def
rm -f ${dir}pntdevenum$to.lib ${dir}pntdevenum$to.pdb
echo "[driver] ${dir}pntdevenum$to.dll"
# pntvk.dll, the Vulkan ICD forwarding calls to Android's pntvk daemon.
zig c++ -target $cpu-windows-gnu -std=c++20 -O2 -s -fno-exceptions -fno-rtti -shared \
    -Wall -Wno-unused-parameter -Wno-missing-field-initializers -Wno-cast-function-type \
    -o ${dir}pntvk$to.dll driver/vulkan/icd_dll.cpp driver/vulkan/icd_client.cpp driver/vulkan/pntvk.def -lgdi32 -luser32 -lkernel32
rm -f ${dir}pntvk$to.lib ${dir}pntvk$to.pdb
echo "[driver] ${dir}pntvk$to.dll"
# pntgl.dll, the driver that Windows' opengl32.dll loads for OpenGL after 1.1.
zig c++ -target $cpu-windows-gnu -std=c++20 -O2 -s -fms-extensions -shared \
    -Wall -Wno-unused-parameter -Wno-missing-field-initializers -Wno-cast-function-type \
    -o ${dir}pntgl$to.dll driver/glicd/*.cpp driver/glicd/pntgl.def -ld3d11 -ldxgi -ld3dcompiler_47 -lgdi32 -luser32
rm -f ${dir}pntgl$to.lib ${dir}pntgl$to.pdb
echo "[driver] ${dir}pntgl$to.dll"
# pntsxs.dll, which keeps the assemblies installers share between programs.
zig c++ -target $cpu-windows-gnu -std=c++20 -O2 -s -fno-exceptions -fno-rtti -shared \
    -Wall -Wno-unused-parameter -Wno-missing-field-initializers \
    -o ${dir}pntsxs$to.dll driver/sxs/cache.cpp driver/sxs/pntsxs.rc driver/sxs/pntsxs.def -lole32 -lshlwapi -luser32
rm -f ${dir}pntsxs$to.lib ${dir}pntsxs$to.pdb
echo "[driver] ${dir}pntsxs$to.dll"
# pntui.dll, which tells programs where they have scrolled to, as Windows' window manager would.
zig c++ -target $cpu-windows-gnu -std=c++20 -O2 -s -fno-exceptions -fno-rtti -fms-extensions -shared \
    -Wall -Wno-unused-parameter -Wno-missing-field-initializers \
    -o ${dir}pntui$to.dll driver/ui/tracker.cpp driver/ui/pntui.def
rm -f ${dir}pntui$to.lib ${dir}pntui$to.pdb
echo "[driver] ${dir}pntui$to.dll"
}
build_ec() {
arm64ec-w64-mingw32-windres -O coff driver/umd/pntd3d.rc build/guest/pntd3d64.o
arm64ec-w64-mingw32-clang++ -O2 -s -static -mguard=cf -fno-exceptions -fno-rtti -shared \
    -Wall -Wno-unused-parameter -Wno-missing-field-initializers -Wno-cast-function-type -Wno-pragma-pack \
    -o build/guest/pntd3d64.dll driver/umd/*.cpp build/guest/pntd3d64.o driver/umd/pntd3d.def -luser32 -lntdll
rm -f build/guest/pntd3d64.o build/guest/pntd3d64.lib build/guest/pntd3d64.pdb
echo "[driver] build/guest/pntd3d64.dll (arm64ec)"
arm64ec-w64-mingw32-clang++ -std=c++20 -O2 -s -static -mguard=cf -fno-exceptions -fno-rtti -fms-extensions -shared \
    -Wall -Wno-unused-parameter -Wno-missing-field-initializers \
    -o build/guest/pntaudio64.dll driver/audio/*.cpp driver/audio/pntaudio.def -lole32 -luser32 -lksguid -luuid
rm -f build/guest/pntaudio64.lib build/guest/pntaudio64.pdb
echo "[driver] build/guest/pntaudio64.dll (arm64ec)"
arm64ec-w64-mingw32-clang++ -std=c++20 -O2 -s -static -mguard=cf -fno-exceptions -fno-rtti -fms-extensions -shared \
    -Wall -Wno-unused-parameter -Wno-missing-field-initializers \
    -o build/guest/pntcamera64.dll driver/camera/*.cpp driver/camera/pntcamera.def -lole32 -loleaut32 -lmfplat -lmfuuid -luser32
rm -f build/guest/pntcamera64.lib build/guest/pntcamera64.pdb
echo "[driver] build/guest/pntcamera64.dll (arm64ec)"
arm64ec-w64-mingw32-clang++ -std=c++20 -O2 -s -static -mguard=cf -fms-extensions -shared \
    -Wall -Wno-unused-parameter -Wno-missing-field-initializers -Wno-cast-function-type \
    -o build/guest/pntgl64.dll driver/glicd/*.cpp driver/glicd/pntgl.def -ld3d11 -ldxgi -ld3dcompiler_47 -lgdi32 -luser32
rm -f build/guest/pntgl64.lib build/guest/pntgl64.pdb
echo "[driver] build/guest/pntgl64.dll (arm64ec)"
}
build aarch64 build/guest/ "" & a=$!
build x86_64 build/guest/x64/ "" & b=$!
build x86 build/guest/ 32 & c=$!
if [ $ec = 1 ]; then build_ec & d=$!; fi
wait $a && wait $b && wait $c
[ $ec = 0 ] || wait $d
for k in vk sxs ui; do cp build/guest/x64/pnt$k.dll build/guest/pnt${k}64.dll; done
if [ $ec = 0 ]; then
    for k in d3d audio camera gl; do cp build/guest/x64/pnt$k.dll build/guest/pnt${k}64.dll; done
fi
if [ -f driver/camera/pntmf.def ] && [ -f build/guest/x64/pntmf.dll ]; then
    cp build/guest/x64/pntmf.dll build/guest/pntmf64.dll
fi
if [ -f build/guest/x64/pntdevenum.dll ]; then
    cp build/guest/x64/pntdevenum.dll build/guest/pntdevenum64.dll
fi
