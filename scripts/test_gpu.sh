#!/usr/bin/env bash
# Draws the scenes of the gpu test as phones with other GPUs would have to: one phone stands in for them, by doing
# without what they lack (docs/development.md, POCKETNT_GPU_*). It cannot show the faults of their drivers.
#
#   scripts/test_gpu.sh            all of them
#   scripts/test_gpu.sh mali       one
#
# Needs what scripts/test_device.sh has put on the device. PNT_DIR may name several directories, separated by
# spaces: they work at the same time.
set -euo pipefail
cd "$(dirname "$0")/.."

read -ra dirs <<<"${PNT_DIR:-/data/local/tmp/pnt}"
kinds=(
    "own:"
    "xclipse:POCKETNT_GPU_MEMORY=plain POCKETNT_GPU_LACKS=rgtc,bptc,d24"
    "adreno:POCKETNT_GPU_LACKS=align"
    "mali:POCKETNT_GPU_MEMORY=imported POCKETNT_GPU_LACKS=clip,divisor,streamed,bc,rgtc,bptc,compression"
    "mali-plain:POCKETNT_GPU_MEMORY=imported POCKETNT_GPU_LACKS=clip,divisor,streamed,bc,rgtc,bptc,transcode,compression"
    "mali-null:POCKETNT_GPU_MEMORY=imported POCKETNT_GPU_LACKS=null,divisor,streamed,bc,rgtc,bptc,compression"
    "dmabuf:POCKETNT_GPU_MEMORY=dmabuf POCKETNT_GPU_LACKS=demote"
    "no-geometry:POCKETNT_GPU_LACKS=geometry,streams"
    "vulkan11:POCKETNT_GPU_OLD=1"
    "vulkan11-mali:POCKETNT_GPU_OLD=1 POCKETNT_GPU_MEMORY=imported POCKETNT_GPU_LACKS=null,divisor,streamed,bc,rgtc,bptc"
    "vulkan11-bare:POCKETNT_GPU_OLD=1 POCKETNT_GPU_LACKS=null,divisor,d24,4444,rgb32,demote,texels,spirv14,reset"
)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
known() {  # a scene that may differ: it no longer counts
    grep -q "^$1: DIFFERENT" "$tmp/$name.out" || return 0
    local all
    all=$(sed -n 's/^[0-9]* of \([0-9]*\) scenes are the same.*/\1/p' "$tmp/$name.out")
    sed -i.all "/^$1: DIFFERENT/,/^ .*pixels off/d; s/ of $all scenes/ of $((all - 1)) scenes/" "$tmp/$name.out"
}
one() {  # directory, name:environment
    local name=${2%%:*} env=${2#*:}
    adb shell "cd $1 && $env timeout 120 ./pocketnt --root rootfs C:\\\\t\\\\gpu.exe 2>&1" </dev/null | tr -d '\r' >"$tmp/$name.out" || true
    # The scene with BC1 is of random bytes: as ASTC such blocks are not the same, and mali-plain is there for them.
    [[ $(adb shell "cd $1 && $env ./pntgpu --probe 2>&1" </dev/null || true) == *"BC1 as ASTC"* ]] && known BC1
    # Three scenes show what we cannot do for such a GPU. How many instances an indirect draw has only the GPU knows: without divisors each has
    # data of its own then. And on Mali only its geometry shaders can say into which layer they draw.
    # Without clip distances there are none that cull either, and pixel shaders stand in only for those that clip.
    [[ $env == *divisor* ]] && known primitives
    [[ $env == *LACKS=clip* || $(adb shell getprop ro.hardware.egl </dev/null | tr -d '\r') == mali ]] && known culled
    [[ $env == *geometry* && $(adb shell getprop ro.hardware.egl </dev/null | tr -d '\r') == mali ]] && known layered
    if grep -q "^\([0-9]*\) of \1 scenes are the same" "$tmp/$name.out"; then
        echo "ok   $name"
    else
        echo "FAIL $name"
        grep -v ": same$" "$tmp/$name.out" | tail -15 || true
        touch "$tmp/failed"
    fi
}
work() {  # number of the directory: every so many-th kind is its own
    local i
    for ((i = $1; i < ${#chosen[@]}; i += ${#dirs[@]})); do one "${dirs[$1]}" "${chosen[$i]}"; done
}
chosen=()
for k in "${kinds[@]}"; do
    [ $# -eq 0 ] || [[ " $* " == *" ${k%%:*} "* ]] && chosen+=("$k")
done
[ ${#chosen[@]} -gt 0 ] || { echo "no such GPU: $*"; exit 1; }
for d in "${!dirs[@]}"; do work "$d" & done
wait
[ ! -e "$tmp/failed" ]
