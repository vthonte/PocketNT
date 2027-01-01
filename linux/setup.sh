#!/bin/sh
# Installs Windows for PocketNT on a computer with Linux or a Mac: gets the image from Microsoft, checks it and
# unpacks what is needed. No root. docs/linux.md and docs/macos.md (README.md in the archive) describe it.
#
# On Linux, Windows is a directory. On a Mac it is a file, the disk of the Linux in which PocketNT runs there.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
system=$(uname -s)
if [ "$system" = Darwin ]; then place=--disk usual=$here/windows.img; else place=--root usual=$here/rootfs; fi
case $here in *.app/Contents/Resources/pocketnt) usual="$HOME/Library/Application Support/PocketNT/windows.img" ;; esac  # that of the app

usage() {
    cat <<EOF
usage: ./setup.sh [options]
  --accept-license   you have a license for Windows 11 and accept Microsoft's license terms; asked for if not given
  --language CODE    the language of Windows (default en):
                     $(cut -f1 "$here/windows-images.txt" | tr '\n' ' ')
  --update           give the Windows that is there the drivers of this archive, after a new one was unpacked
  --image FILE       use this file, one of those of docs/windows-image.md, and download nothing
  --edge             Microsoft Edge, too, as on phones: 750 MB more
  --keep-image       keep the downloaded file, windows-CODE.esd beside Windows
  $place $([ $place = --root ] && echo "DIR " || echo FILE)        where Windows goes (default: $usual)
EOF
    exit "$1"
}
fail() {
    echo "setup: $*" >&2
    exit 1
}

bytes_of() { if [ -f "$1" ]; then wc -c <"$1"; else echo 0; fi; }

update=0 accepted=0 edge= language=en image= keep=0 root=$usual
while [ $# -gt 0 ]; do
    case $1 in
        --accept-license) accepted=1 ;;
        --keep-image) keep=1 ;;
        --edge) edge=--edge ;;
        --update) update=1 ;;
        --language | --image | $place)
            [ $# -gt 1 ] || usage 2
            case $1 in
                --language) language=$2 ;;
                --image) image=$2 ;;
                $place) root=$2 ;;
            esac
            shift ;;
        -h | --help) usage 0 ;;
        *) usage 2 >&2 ;;
    esac
    shift
done

# What this computer lacks, before anything is downloaded.
# "cpu" is the number that Windows has for the processor, "for" what the archive was made for.
case $(uname -m) in
    aarch64 | arm64) cpu=12 for=ARM64 ;;
    x86_64) cpu=9 for=x64 ;;
    *) fail "this computer is $(uname -m). PocketNT needs an ARM64 or an x64 one." ;;
esac
grep -q "$([ $for = x64 ] && echo _x64FRE_ || echo _A64FRE_)" "$here/windows-images.txt" ||
    fail "this archive is for another processor. This computer needs the one for linux-$(echo $for | tr ARM arm)."
case $system in
    Linux)
        page=$(getconf PAGESIZE 2>/dev/null || getconf PAGE_SIZE 2>/dev/null || echo 4096)
        [ "$page" = 4096 ] || fail "this Linux has memory pages of $((page / 1024)) KB. Windows needs pages of 4 KB: start the computer with another kernel."
        [ "$(cat /proc/sys/kernel/yama/ptrace_scope 2>/dev/null || echo 0)" -lt 2 ] ||
            fail "kernel.yama.ptrace_scope is 2 or 3, with which Windows cannot run. An administrator can change it: sudo sysctl kernel.yama.ptrace_scope=1"
        sha256() { sha256sum; }
        tools="awk sha256sum" needs=pntsetup ;;
    Darwin)
        [ "$(sw_vers -productVersion | cut -d. -f1)" -ge 14 ] || fail "PocketNT needs macOS 14 or newer."
        [ "$(sysctl -n kern.hv_support 2>/dev/null || echo 0)" = 1 ] || fail "this Mac offers no virtual machines (kern.hv_support), as in most that are virtual themselves."
        sha256() { shasum -a 256; }
        tools="awk shasum" needs=lib/empty.img.gz ;;
    *) fail "this is for Linux and macOS." ;;
esac
for tool in $tools; do
    command -v $tool >/dev/null || fail "$tool is not installed."
done
[ -n "$image" ] || [ $update = 1 ] || command -v curl >/dev/null || fail "curl is not installed."
[ -f "$here/$needs" ] || fail "$needs is not beside this script: unpack the whole archive."

# windows/ goes into the Windows of a disk, and windows32/ into its part for 32-bit programs, which its Linux does. That sees
# only some folders of the Mac, and not /Applications, where the app usually is. So they are laid beside the disk first.
drivers_to() {
    beside=$(mktemp -d "$(cd "$(dirname "$1")" && pwd)/drivers.XXXXXX") || return 1
    cp -R "$here/windows" "$here/windows32" "$beside/" &&
        "$here/pocketnt" --disk "$1" --linux /init copy "$beside/windows" /data/rootfs/Windows/System32 &&
        "$here/pocketnt" --disk "$1" --linux /init copy "$beside/windows32" /data/rootfs/Windows/SysWOW64 && "$here/pocketnt" --disk "$1" --stop
    copied=$?
    rm -rf "$beside"
    return $copied
}
drivers_into() {  # Windows, and the name it has or gets: the window's program looks there for whether they are those of this archive
    cp "$here"/windows/* "$1/Windows/System32/"
    [ ! -d "$1/Windows/SysWOW64" ] || cp "$here"/windows32/* "$1/Windows/SysWOW64/"
    [ ! -f "$here/version" ] || cp "$here/version" "$2.version"
}
if [ $update = 1 ]; then
    [ -e "$root" ] || fail "there is no Windows in $root."
    if [ "$system" = Darwin ]; then
        "$here/pocketnt" --disk "$root" --stop && drivers_to "$root" || fail "the drivers were not updated."
    else
        drivers_into "$root" "$root"
    fi
    echo "Windows in $root has the drivers of this archive."
    exit
fi
[ ! -e "$root" ] || fail "$root is there already. Remove it first if you want to install Windows again: programs and files in it are lost then."

if [ $accepted = 0 ]; then
    [ -t 0 ] || fail "Windows is Microsoft's. If you have a license for Windows 11 and accept Microsoft's license terms, add --accept-license."
    echo "PocketNT contains no Windows. This gets it from Microsoft, whose license terms apply to it."
    printf "I have a license for Windows 11 and accept Microsoft's license terms (yes/no): "
    read -r answer
    [ "$answer" = yes ] || fail "nothing was installed."
fi

mkdir -p "$(dirname "$root")"
root=$(cd "$(dirname "$root")" && pwd)/$(basename "$root")
if [ -n "$image" ]; then
    [ -f "$image" ] || fail "$image is not there."
    echo "Checking $image"
    image=$(cd "$(dirname "$image")" && pwd)/$(basename "$image")
    sum=$(sha256 <"$image" | cut -d' ' -f1)
    cut -f4 "$here/windows-images.txt" | grep -qx "$sum" ||
        fail "$image is not one of the images PocketNT is made for (docs/windows-image.md), or it is damaged."
    keep=1
else
    line=$(awk -F'\t' -v l="$language" '$1 == l' "$here/windows-images.txt")
    [ -n "$line" ] || fail "there is no image for the language $language. ./setup.sh --help lists those there are."
    url=$(echo "$line" | cut -f2) size=$(echo "$line" | cut -f3) want=$(echo "$line" | cut -f4)
    image=$(dirname "$root")/windows-$language.esd
    free=$(df -Pk "$(dirname "$root")" | awk 'NR == 2 { print $4 }')
    have=$(($(bytes_of "$image") / 1024))
    [ $((free + have)) -ge $((14 * 1024 * 1024)) ] || echo "Only $((free / 1024 / 1024)) GB are free; about 14 are needed while Windows is installed." >&2
    echo "Downloading Windows from Microsoft: $((size / 1000000)) MB"
    if [ -t 2 ]; then show=--progress-bar; else show=-sS; fi
    # An earlier try goes on where it ended. A file that is whole already is not asked for again.
    [ "$(bytes_of "$image")" -eq "$size" ] ||
        curl -fL $show --retry 5 --retry-delay 2 -C - -o "$image" "$url" || fail "the download failed. Start this again to go on with it."
    echo "Checking the download"
    if [ "$(sha256 <"$image" | cut -d' ' -f1)" != "$want" ]; then
        rm -f "$image"
        fail "the downloaded file is damaged, and was removed. Start this again."
    fi
fi

# Under another name until it is whole.
part=$root.part
# What went wrong is kept for a report, and its last line said.
if [ "$system" = Darwin ]; then failed="$HOME/Library/Logs/PocketNT/setup.log"; else failed=$root.setup.log; fi
not_installed() {  # what failed
    why=$(grep -v '^done ' "$part.log" | tail -1)
    left=$(df -Pk "$(dirname "$root")" | awk 'NR == 2 { print int($4 / 1024) }')
    mkdir -p "$(dirname "$failed")"
    {
        echo "PocketNT $(cat "$here/version" 2>/dev/null), $system $(uname -r) $(uname -m), $language, $left MB free: $1"
        cat "$part.log"
    } >"$failed"
    clear_part
    rm -f "$part.log"
    [ "$left" -ge 1024 ] || fail "Windows was not installed: the disk is full. It needs about 14 GB while it is installed."
    fail "Windows was not installed: $1${why:+ ($why)}. More is in $failed."
}
if [ "$system" = Darwin ]; then
    # An empty file system. The Linux gives it all the room of the file, which takes no more of the Mac's than is in it.
    windows=/data/rootfs
    on_disk() { POCKETNT_IDLE=5 "$here/pocketnt" --disk "$part" "$@"; }
    unpacker() { on_disk --linux /pntsetup "$@"; }
    clear_part() {
        [ ! -f "$part" ] || on_disk --stop 2>/dev/null || true
        rm -f "$part"
    }
    clear_part
    gzip -dc "$here/lib/empty.img.gz" >"$part"
    dd if=/dev/null of="$part" bs=1048576 seek=$((256 * 1024)) 2>/dev/null
else
    windows=$part
    unpacker() { "$here/pntsetup" "$@"; }
    clear_part() { rm -rf "$part"; }
    clear_part
fi
trap 'clear_part; exit 130' INT TERM

# pntsetup writes to a file, so what it says of a failure is not lost.
unpacker list "$image" >"$part.log" 2>&1 || not_installed "the image cannot be read"
edition=$(awk -F'\t' -v cpu=$cpu '$2 == "Professional" && $5 == cpu && $7 == "Client" { print $1; exit }' "$part.log")
[ -n "$edition" ] || {
    clear_part
    fail "the image has no Windows 11 Pro for $for."
}
echo "Installing Windows"
unpacker install "$image" "$edition" "$windows" $edge >"$part.log" 2>&1 || not_installed "unpacking it failed"
if [ "$system" = Darwin ]; then
    drivers_to "$part" >>"$part.log" 2>&1 || not_installed "the drivers could not be added"
else
    drivers_into "$part" "$root"
fi
rm -f "$part.log"
mv "$part" "$root"
trap - INT TERM
[ $keep = 1 ] || rm -f "$image"

echo "Windows is in $root. Try it:"
if [ "$root" = "$usual" ]; then echo "    $here/pocketnt cmd.exe /c ver"; else echo "    $here/pocketnt $place $root cmd.exe /c ver"; fi
