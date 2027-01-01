#!/usr/bin/env bash
# Tests PocketNT on a Mac (docs/macos.md). GitHub does not: its Macs are virtual, and offer no virtual machines themselves.
#
#   scripts/test_macos.sh DIR [PART]               the command: DIR is the unpacked archive, after setup.sh
#   BUSYBOX=FILE scripts/test_macos.sh DIR guest [tests]   the guest tests (scripts/test_device.sh); JOBS=4 machines
#
# The guest tests need a shell in the Linux, which has none: FILE is BusyBox for ARM64, static. Everything runs on
# copies of the disk, which take no room and are deleted afterwards.
set -euo pipefail
cd "$(dirname "$0")/.."
export MACOS_DIR=$(cd "${1:?the directory with pocketnt and windows.img}" && pwd)
shift
here=$PWD pnt=$MACOS_DIR/pocketnt
work=$(mktemp -d "$MACOS_DIR/test.XXXXXX")
export POCKETNT_IDLE=20
# Where the machine of a disk has its sockets and logs (find_machine in macos/host/pocketnt.c).
folder_of() { echo "$(getconf DARWIN_USER_TEMP_DIR)pocketnt-$(stat -f '%d %i' "$1" | awk '{printf "%x.%x", $1, $2}')"; }
clean() {
    for d in "$work"/*.img; do
        [ -f "$d" ] || continue
        "$pnt" --disk "$d" --stop || true
        rm -rf "$(folder_of "$d")"
    done
    rm -rf "$work"
    [ -z "${apps:-}" ] || rm -rf "$apps"
}
trap clean EXIT
[ -n "${1:-}" ] && [ "$1" != guest ] || "$pnt" --stop  # so the copies are whole
if [ "${1:-}" = guest ]; then
    shift
    names=("$@") jobs=${JOBS:-4}
    if [ ${#names[@]} = 0 ]; then
        for f in tests/guest/*.expected; do
            n=$(basename "$f" .expected)
            [[ -n ${X86:-} && ( $n == atomics || $n == answers ) ]] && continue  # there is none for 32 bits
            case $n in pace_gpu | video | vk_smoke | vk_objects | vk_draw) ;; *) names+=("$n") ;; esac
        done
    fi
    [ ${#names[@]} -ge "$jobs" ] || jobs=${#names[@]}
    cp "${BUSYBOX:?a static BusyBox for ARM64}" "$work/busybox"
    [ "${NO_BUILD:-0}" = 1 ] || ./scripts/build_driver.sh >/dev/null
    export EXPECTED=tests/guest/on_macos  # what the Mac's GPU has not got
    export NO_BUILD=1 PNT_DIR=/data PATH="$here/scripts/local/macos:$PATH"
    export POCKETNT_CPUS=$(($(sysctl -n hw.ncpu) / jobs > 2 ? $(sysctl -n hw.ncpu) / jobs : 2)) POCKETNT_MEMORY=${POCKETNT_MEMORY:-4}
    for ((j = 0; j < jobs; j++)); do
        mine=()
        for ((i = j; i < ${#names[@]}; i += jobs)); do mine+=("${names[i]}"); done
        cp -c "$MACOS_DIR/windows.img" "$work/$j.img"
        (
            export POCKETNT_DISK=$work/$j.img
            "$pnt" --linux /init copy "$work" /data/bin busybox
            "$pnt" --linux /data/bin/busybox --install -s /data/bin
            adb shell "ln -sf /pocketnt /data/pocketnt"
            adb shell "nslookup localhost 192.168.127.1" >/dev/null || true  # the network card has been used, as that of a phone
            [ $j = 0 ] || sleep 3  # the first builds what is missing
            ./scripts/test_device.sh "${mine[@]}"
        ) >"$work/$j.log" 2>&1 &
    done
    bad=0
    for p in $(jobs -p); do wait "$p" || bad=1; done
    cat "$work"/*.log
    ran=$(cat "$work"/*.log | grep -cE '^(ok  |FAIL) ')
    [ "$ran" -ge ${#names[@]} ] || { echo "only $ran of ${#names[@]} tests ran"; bad=1; }
    exit $bad
fi

# ---- the command ----

# In four parts at the same time, each with a machine of its own.
if [ -z "${1:-}" ]; then
    for part in programs streams terminal machine; do
        "$0" "$MACOS_DIR" $part >"$work/$part.log" 2>&1 &
    done
    bad=0
    for p in $(jobs -p); do wait "$p" || bad=1; done
    cat "$work"/*.log
    exit $bad
fi
bad=0
export POCKETNT_DISK=$work/a.img POCKETNT_NO_COUNTER=1
cp -c "$MACOS_DIR/windows.img" "$POCKETNT_DISK"
say() { if [ "$1" = 0 ]; then echo "ok    $2"; else echo "WRONG $2: ${3:-}"; bad=1; fi; }
# is NAME EXPECTED-CODE EXPECTED-TEXT COMMAND...: what a command prints has the text (a regular expression), and its code is this.
is() {
    local name=$1 code=$2 text=$3 got=0 out
    shift 3
    out=$("$@" 2>&1 </dev/null) || got=$?
    out=${out//$'\r'/}
    [ $got = "$code" ] && grep -qE -- "$text" <<<"$out" && say 0 "$name" || say 1 "$name" "code $got, not $code, or no \"$text\" in: $out"
}
machines() { pgrep -o -f -- "--machine $POCKETNT_DISK" || true; }  # the first of its processes
ended() { for _ in $(seq 1 100); do [ -n "$(machines)" ] || return 0; sleep 0.1; done; return 1; }  # the machine has turned itself off

win() { echo "Z:${1//\//\\}"; }

if [ "$1" = programs ]; then
# Several start it at the same time: there is one machine, and everybody gets an answer.
for i in 1 2 3 4 5 6; do "$pnt" cmd.exe /c "exit 2$i" & done
codes=
for p in $(jobs -p); do wait "$p" && c=0 || c=$?; codes+="$c "; done
[ "$codes" = "21 22 23 24 25 26 " ] && say 0 "six start it at once" || say 1 "six start it at once" "$codes"

codes=0
for i in $(seq 1 60); do [ "$("$pnt" cmd.exe /c "echo $i" | tr -d '\r')" = "$i" ] & done
for p in $(jobs -p); do wait "$p" && codes=$((codes + 1)) || true; done
[ $codes = 60 ] && say 0 "60 at the same time" || say 1 "60 at the same time" "$codes were right"

is version 0 'Microsoft Windows \[Version 10\.0\.' "$pnt" cmd.exe /c ver
is PowerShell 0 '^42 Win32NT$' "$pnt" powershell.exe -NoProfile -Command '"$(6*7) $([Environment]::OSVersion.Platform)"'
is "a code with 0 in its lowest bits" 1 '^$' "$pnt" cmd.exe /c exit 256
is "a program that starts another" 5 '^inner$' "$pnt" cmd.exe /c 'cmd /c echo inner& cmd /c exit 5'
is "a program that is not there" 127 'no-such' "$pnt" no-such.exe
is "no disk" 2 'There is no Windows' "$pnt" --disk /nowhere/windows.img cmd.exe
is "time zone" 0 '^W\. Europe Standard Time$' env TZ=Europe/Berlin "$pnt" tzutil.exe /g
is "the Mac's time zone" 0 "^$(date +%z | sed 's/\(...\)\(..\)/\1:\2/')\$" "$pnt" powershell.exe -NoProfile -Command 'Get-Date -Format zzz'
is "names and certificates" 0 '^HTTP/.* 200' "$pnt" curl.exe -sSI https://github.com/
is "a ping" 0 'Received = 1' "$pnt" ping.exe -n 1 192.168.127.1
is "a name of /etc/hosts" 0 '127\.0\.0\.1|::1' "$pnt" powershell.exe -NoProfile -Command '[Net.Dns]::GetHostAddresses("localhost").IPAddressToString'
now=$(date +%s) there=$("$pnt" powershell.exe -NoProfile -Command '[DateTimeOffset]::Now.ToUnixTimeSeconds()' | tr -d '\r')
[ $((there - now)) -ge 0 ] && [ $((there - now)) -le 5 ] && say 0 "the time" || say 1 "the time" "$there, not $now"

# Files of the Mac: the same paths, both ways, at once, and the user's own.
mkdir -p "$work/a folder"
"$pnt" cmd.exe /c copy 'C:\Windows\System32\where.exe' "$(win "$work/a folder")\\mine.exe" >/dev/null
is "a program of the Mac" 0 'cmd\.exe' "$pnt" "$work/a folder/mine.exe" cmd.exe
(cd "$work/a folder" && is "one with a relative path" 0 'cmd\.exe' "$pnt" ./mine.exe cmd.exe; exit $bad) || bad=1
is "a folder of the Mac" 0 '^mine\.exe$' "$pnt" --cwd "$(win "$work/a folder")" cmd.exe /c dir /b
"$pnt" cmd.exe /c "echo from Windows> $(win "$work")\\w.txt"
[ "$(tr -d '\r' <"$work/w.txt")" = "from Windows" ] && [ "$(stat -f '%u %Lp' "$work/w.txt")" = "$(id -u) 644" ] && [ -z "$(xattr "$work/w.txt" | grep -v '^com.apple.provenance$')" ] &&
    say 0 "a file from Windows" || say 1 "a file from Windows" "$(cat "$work/w.txt"; stat -f '%u %Lp' "$work/w.txt"; xattr "$work/w.txt")"
wrong=0
for i in $(seq 1 20); do
    printf "%0$((i * 7))d" 0 >"$work/m.txt"
    [ "$("$pnt" cmd.exe /c "for %f in ($(win "$work")\\m.txt) do @echo %~zf" | tr -d '\r')" = $((i * 7)) ] || wrong=$((wrong + 1))
done
say $((wrong > 0)) "a file that changes here is new there" "$wrong of 20 were old"

# The app is usually in /Applications, which the Linux does not see. The drivers get into Windows from there as well.
"$pnt" --stop
apps=$(mktemp -d /Applications/PocketNT-test.XXXXXX)
cp -R "$MACOS_DIR"/{pocketnt,setup.sh,lib,windows,windows32,windows-images.txt} "$apps/"
is "drivers from /Applications" 0 'has the drivers of this archive' sh "$apps/setup.sh" --update --disk "$POCKETNT_DISK"

fi
if [ "$1" = streams ]; then
# Input and output, whole and in order.
out=$(printf 'b\r\na\r\n' | "$pnt" sort.exe | tr -d '\r' | tr '\n' ' ')
[ "$out" = "a b " ] && say 0 "standard input" || say 1 "standard input" "$out"
[ "$("$pnt" cmd.exe /c 'echo out& echo err>&2' 2>/dev/null | tr -d '\r')" = out ] && [ "$("$pnt" cmd.exe /c 'echo out& echo err>&2' 2>&1 >/dev/null | tr -d '\r ')" = err ] &&
    say 0 "output and errors apart" || say 1 "output and errors apart"
head -c 100000000 /dev/urandom >"$work/big"
copy='$i=[Console]::OpenStandardInput();$o=[Console]::OpenStandardOutput();$i.CopyTo($o)'
cmp -s "$work/big" <("$pnt" powershell.exe -NoProfile -Command "$copy" <"$work/big") && say 0 "100 MB in and out" || say 1 "100 MB in and out"
# Whether a program still runs shows in a file that it writes to all the time.
beat="for /l %i in (1,1,1000000) do @echo %i & echo %i>$(win "$work")\\beat"
beats() { local a; a=$(cat "$work/beat" 2>/dev/null); sleep 1; [ "$a" != "$(cat "$work/beat" 2>/dev/null)" ]; }
"$pnt" cmd.exe /c "$beat" 2>/dev/null | head -1 >/dev/null || true
sleep 1
beats && say 1 "nobody reads the output" "it still runs" || say 0 "nobody reads the output"

# One that is stopped, with much output on its way, holds up nobody else.
"$pnt" cmd.exe /c 'for /l %i in (1,1,1000000) do @echo a line of some length, %i' >/dev/null & stopped=$!
sleep 0.5; kill -STOP $stopped; sleep 0.5
"$pnt" cmd.exe /c exit 9 & other=$!
( sleep 10; kill $other 2>/dev/null ) & guard=$!
wait $other && c=0 || c=$?
[ $c = 9 ] && say 0 "one is stopped, others go on" || say 1 "one is stopped, others go on" "code $c"
kill $guard 2>/dev/null || true
kill -CONT $stopped; kill $stopped; wait $stopped 2>/dev/null || true

# An end from outside takes the program there with it, however it comes.
for s in TERM KILL; do
    "$pnt" cmd.exe /c "$beat" >/dev/null 2>&1 & p=$!
    sleep 1; beats && before=1 || before=0
    kill -$s $p; wait $p 2>/dev/null || true
    sleep 2; beats && after=1 || after=0
    [ "$before $after" = "1 0" ] && say 0 "SIG$s" || say 1 "SIG$s" "it ran before: $before, after: $after"
done
fi
if [ "$1" = terminal ]; then
python3 scripts/test_ctrl_c.py "$pnt" || bad=1
python3 - "$pnt" <<'P' && say 0 "the terminal's size" || say 1 "the terminal's size"
import fcntl, os, pty, struct, sys, termios
pid, fd = pty.fork()
if pid == 0:
    fcntl.ioctl(0, termios.TIOCSWINSZ, struct.pack("4H", 40, 91, 0, 0))
    os.execv(sys.argv[1], [sys.argv[1], "powershell.exe", "-NoProfile", "-Command", '"<$([Console]::WindowWidth)>"'])
out = b""
while new := os.read(fd, 4096):
    out += new
sys.exit(b"<91>" not in out)
P

# Memory that programs do not use any more is the Mac's again.
size() { echo $(($(ps -o rss= -p "$(machines)") / 1024)); }
"$pnt" powershell.exe -NoProfile -Command '$a=New-Object byte[] 1500000000;for($i=0;$i -lt $a.Length;$i+=4096){$a[$i]=1};[Console]::Out.WriteLine("full");Start-Sleep 5' >"$work/full" &
while ! grep -q full "$work/full"; do sleep 0.2; done
full=$(size); wait $! || true; sleep 8; after=$(size)
[ "$full" -gt 1400 ] && [ "$after" -lt $((full - 1000)) ] && say 0 "memory comes back: $full MB, then $after" || say 1 "memory comes back" "$full MB, then $after"

fi
if [ "$1" = machine ]; then
# The machine ends: when told, by itself, and when it is killed.
folder=$(folder_of "$POCKETNT_DISK")
"$pnt" cmd.exe /c exit
"$pnt" --stop
[ -z "$(machines)" ] && say 0 "--stop" || say 1 "--stop"
start=$(date +%s)
POCKETNT_IDLE=2 "$pnt" cmd.exe /c exit; ended && say 0 "it ends by itself after $(($(date +%s) - start)) s" || say 1 "it ends by itself"
# Someone asks at the very moment it turns itself off.
wrong=0
for t in 0.90 0.95 0.98 1.00 1.02 1.04 1.06 1.08 1.10 1.15; do
    POCKETNT_IDLE=1 "$pnt" cmd.exe /c exit 3 || true
    sleep $t
    POCKETNT_IDLE=1 "$pnt" cmd.exe /c exit 4 && c=0 || c=$?
    [ $c = 4 ] || wrong=$((wrong + 1))
done
say $((wrong > 0)) "asked while it turns itself off" "$wrong of 10 failed"
"$pnt" cmd.exe /c 'for /l %i in (1,1,100000) do @echo %i>>C:\t.txt' 2>/dev/null & writer=$!
sleep 1; kill -KILL $(machines)
wait $writer && c=0 || c=$?
[ $c = 2 ] && say 0 "it is killed: the command says so" || say 1 "it is killed: the command says so" "code $c"
is "and starts again" 0 'Microsoft Windows' "$pnt" cmd.exe /c ver
"$pnt" --stop
sleep 0.5
pgrep -f "$folder" >/dev/null && say 1 "nothing is left" "$(pgrep -lf "$folder")" || say 0 "nothing is left"
fi
exit $bad
