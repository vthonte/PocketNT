#!/usr/bin/env bash
# Tests the Android app on a connected device: what the kernel's own tests cannot see, as a program behaves
# otherwise in the app than from adb.
#
#   scripts/test_app.sh               build, install, run all
#   NO_BUILD=1 scripts/test_app.sh
#
# It is a build for development with a name of its own, com.pocketnt.app.test, so the usual app is left alone. Install
# Windows in it once, by hand; it stays. The screen has to be on and unlocked.
set -uo pipefail  # so no grep -q below: what it leaves unread is an error
cd "$(dirname "$0")/.."
ID=${POCKETNT_APP_ID:-com.pocketnt.app.test}
MAIN=$ID/com.pocketnt.app.MainActivity

if [ "${NO_BUILD:-0}" != 1 ]; then
    POCKETNT_APP_ID=$ID ./scripts/build_apk.sh >/dev/null || exit 1
    adb install -r build-apk/PocketNT.apk >/dev/null || exit 1
fi
if ! adb shell "run-as $ID ls files/rootfs/Windows/System32/ntdll.dll" >/dev/null 2>&1; then
    echo "Windows is not installed in $ID: open it and do that first"
    exit 1
fi

pass=0 fail=0
said() { adb logcat -d -s PocketNT:I | grep -a '\[test\]'; }
result() {  # name, what is wrong
    if [ -z "$2" ]; then
        echo "ok   $1"
        pass=$((pass + 1))
    else
        echo "FAIL $1: $2"
        fail=$((fail + 1))
    fi
}
# With the virtual mouse a tap is not where the finger is, and nothing below would hit.
if adb shell "run-as $ID sh -c 'cat shared_prefs/*.xml'" | grep '"mouse mode" value="true"' >/dev/null; then
    echo "The virtual mouse is on in $ID: turn it off (Mouse in the menu)"
    exit 1
fi
# Whether the app says something like this within so many seconds.
wait_for() {
    for ((i = 0; i < $2; i++)); do
        said | grep -E -- "$1" >/dev/null && return 0
        sleep 1
    done
    return 1
}
start() {  # more for am
    adb shell am force-stop "$ID"
    sleep 1
    adb logcat -c
    adb shell "am start -n $MAIN $*" >/dev/null 2>&1
}
more() { adb shell "am start -n $MAIN $*" >/dev/null 2>&1; }
faults() {
    adb shell "run-as $ID grep -a '\[crash\]' files/pocketnt.log" | head -2
    adb logcat -d -b crash | grep -a "Process: $ID" | head -2
}

start
wait_for 'shell$' 40 && r= || r="no desktop"
result desktop "$r"

more "--es run notepad.exe"
wait_for 'window [0-9]+ notepad.exe' 20 && r= || r="no window"
result "a program" "$r"

# What everybody uses first. A release waits until all of these open and stay open.
#   what it is called here | how it is started | the program that its window belongs to
basics=(
    "File Explorer|C:\\Windows\\explorer.exe|explorer.exe"
    "Command Prompt|C:\\Windows\\System32\\cmd.exe|(cmd|conhost|openconsole).exe"
    "PowerShell|C:\\Windows\\System32\\WindowsPowerShell\\v1.0\\powershell.exe|(powershell|conhost|openconsole).exe"
    "Task Manager|C:\\Windows\\System32\\Taskmgr.exe|taskmgr.exe"
    "Registry Editor|C:\\Windows\\regedit.exe|regedit.exe"
    "Control Panel|C:\\Windows\\System32\\control.exe|explorer.exe"
    "Character Map|C:\\Windows\\System32\\charmap.exe|charmap.exe"
)
for b in "${basics[@]}"; do
    name=${b%%|*} rest=${b#*|}
    command=${rest%%|*} owner=${rest#*|}
    start
    wait_for 'shell$' 40
    more "--es run 'pntshell.exe	run	$command'"  # as from Start, which gives a console its window
    w=
    for ((i = 0; i < 30 && ${#w} == 0; i++)); do
        w=$(said | grep -iE "window [0-9]+ $owner" | head -1 | grep -oE 'window [0-9]+' | cut -d' ' -f2)
        [ -n "$w" ] || sleep 1
    done
    if [ -z "$w" ]; then r="no window"
    elif wait_for "gone $w$" 6; then r="it closed by itself"
    else r=$(faults); fi
    result "$name stays" "$r"
done

start
wait_for 'shell$' 40
more "--es own regedit.exe"
if ! wait_for 'window [0-9]+ regedit.exe' 20; then r="no window"
elif ! wait_for 'alone' 5; then r="not by itself"
elif ! adb shell dumpsys activity activities | grep "ResumedActivity.*ProgramActivity" >/dev/null; then r="not in front"
else r=; fi
result "a window of its own" "$r"

result "no faults" "$(faults)"

# The keyboard comes by itself for a program that draws its caret, and only then (kernel/src/win32k/drawncaret.cpp).
if command -v zig >/dev/null; then
    mkdir -p build/guest
    zig c++ -target aarch64-windows-gnu -O1 -s -w -o build/guest/owncaret.exe tests/guest/src/owncaret.cpp -lgdi32 -luser32
    adb push -q build/guest/owncaret.exe /data/local/tmp/ && adb shell "chmod 644 /data/local/tmp/owncaret.exe; run-as $ID cp /data/local/tmp/owncaret.exe files/rootfs/Windows/Temp/; rm /data/local/tmp/owncaret.exe"
    start
    wait_for 'shell$' 40
    more "--es run 'C:\Windows\Temp\owncaret.exe'"
    wait_for 'window [0-9]+ owncaret.exe' 20 && r= || r="no window"
    sleep 2
    read -r a b <<<"$(adb shell wm size | tail -1 | grep -oE '[0-9]+x[0-9]+' | tr x ' ')"
    w=$((a > b ? a : b)) h=$((a > b ? b : a))
    keyboard() {  # what is tapped, x, y, whether the keyboard is to be there
        adb shell input tap "$2" "$3"
        sleep 3
        adb shell dumpsys input_method | grep "mInputShown=$4" >/dev/null || r+="${r:+, }$1: not $4"
    }
    if [ -z "$r" ]; then
        keyboard text $((w / 4)) $((h / 4)) false
        keyboard caret $((w / 4)) $((h / 12)) true
        keyboard "text again" $((w / 4)) $((h / 4)) false
        keyboard "all selected" $((w * 3 / 5)) $((h / 12)) true
        keyboard "and text" $((w / 4)) $((h / 4)) false
    fi
    result "keyboard for a drawn caret" "$r"
fi

# A program with two windows on the GPU keeps the pictures that it shows its frames with, and has no new ones made for each frame.
if command -v zig >/dev/null; then
    zig c++ -target aarch64-windows-gnu -O1 -s -w -o build/guest/twoflips.exe tests/guest/src/twoflips.cpp -ld3d11 -ldxgi -ldxguid -luser32
    adb push -q build/guest/twoflips.exe /data/local/tmp/ && adb shell "chmod 644 /data/local/tmp/twoflips.exe; run-as $ID cp /data/local/tmp/twoflips.exe files/rootfs/Windows/Temp/; rm /data/local/tmp/twoflips.exe"
    r=
    for mode in 0 1 2; do
        start
        wait_for 'shell$' 40
        more "--es run 'C:\Windows\Temp\twoflips.exe	4	$mode'"
        sleep 9
        n=$(adb shell "run-as $ID grep -ac 'direct AHardwareBuffer swapchain' files/pocketnt.log" | tr -dc 0-9)
        [ "${n:-0}" -ge 1 ] || r+="${r:+, }arrangement $mode: none made"
        [ "${n:-0}" -le 12 ] || r+="${r:+, }arrangement $mode: made $n times"
    done
    result "two windows on the GPU" "$r"
fi

# A dialog is seen when its program's window is smaller than the screen, which is as large as the largest of all windows and the desktop.
# Here the desktop lies on its side and the program's window is upright, as the phone is.
if command -v zig >/dev/null; then
    zig c++ -target aarch64-windows-gnu -O1 -s -w -o build/guest/dialogview.exe tests/guest/src/dialogview.cpp -luser32
    adb push -q build/guest/dialogview.exe /data/local/tmp/ && adb shell "chmod 644 /data/local/tmp/dialogview.exe; run-as $ID cp /data/local/tmp/dialogview.exe files/rootfs/Windows/Temp/; rm /data/local/tmp/dialogview.exe; run-as $ID rm -f files/rootfs/Windows/Temp/dialogview.txt"
    start
    wait_for 'shell$' 40
    more "--es own 'C:\Windows\Temp\dialogview.exe'"
    if ! wait_for 'window [0-9]+ dialogview.exe' 20; then r="no window"
    else
        sleep 5  # the phone turns for it
        r=$(adb shell "run-as $ID cat files/rootfs/Windows/Temp/dialogview.txt" 2>/dev/null)
        [ "${r%%,*}" = seen ] && r= || r="not seen: $r"
    fi
    result "a dialog in a window of its own" "$r"
fi

# A 32-bit program runs, or where Windows' part for it is missing, the app says what is wrong.
if command -v zig >/dev/null; then
    echo 'int main() { return 0; }' > build/guest/x86.c
    zig cc -target x86-windows-gnu -s -o build/guest/x86.exe build/guest/x86.c
    adb push -q build/guest/x86.exe /data/local/tmp/ && adb shell "chmod 644 /data/local/tmp/x86.exe; run-as $ID cp /data/local/tmp/x86.exe files/rootfs/Windows/Temp/; rm /data/local/tmp/x86.exe"
    start
    wait_for 'shell$' 40
    more "--es run 'pntshell.exe	run	C:\Windows\Temp\x86.exe'"
    for ((i = 0; i < 20; i++)); do
        adb logcat -d -s PocketNT:I | grep 'to Android: x86' >/dev/null && break
        adb shell "run-as $ID grep -aE '\[boot\] C:.Windows.Temp.x86.exe' files/pocketnt.log" 2>/dev/null | grep . >/dev/null && break
        sleep 1
    done
    [ $i -lt 20 ] && r= || r="does not run, and nothing said"
    result "a 32-bit program" "$r"
fi

EDGE='Program Files (x86)/Microsoft/Edge/Application/msedge.exe'
if adb shell "run-as $ID ls 'files/rootfs/$EDGE'" >/dev/null 2>&1; then
    # In sessions of its own, three times: whether something goes wrong can depend on where its memory is.
    r=
    for n in 1 2 3; do
        start
        wait_for 'shell$' 40
        more "--es run 'C:\\${EDGE//\//\\}'"
        if ! wait_for 'window [0-9]+ msedge.exe' 40; then r="no window"; break; fi
        w=$(said | grep -oE 'window [0-9]+ msedge.exe' | head -1 | cut -d' ' -f2)
        wait_for "gone $w$" 15 && r="it closed by itself"
        r+=$(faults)
        [ -n "$r" ] && break
    done
    result "Edge stays" "$r"
else
    echo "skip Edge stays (not installed)"
fi

start "--es gpu 'no test'"
if ! wait_for 'shell$' 40; then r="no desktop"
elif ! adb shell "run-as $ID sh -c 'cat /proc/[0-9]*/environ 2>/dev/null; true'" | tr '\0' '\n' | grep '^POCKETNT_GPU=0' >/dev/null; then r="with the GPU"
else r=; fi
result "without the GPU" "$r"

KILL='kill -9 $(pgrep -f "libpocketnt.so.*--session" | head -1)'
adb shell "run-as $ID sh -c '$KILL'" 2>/dev/null || adb shell "$KILL"  # Android 12 lets only root do it
wait_for 'lost$' 10 && r= || r="the app does not notice"
result "Windows is killed" "$r"
start
wait_for 'shell$' 40 && r= || r="no desktop"
result "and starts again" "$r"
adb shell "run-as $ID grep -a '^.app. .*ended with 137' files/pocketnt.1.log" | grep -q . && r= || r="not in the log before"
result "the log of the killed one stays" "$r"
result "no faults then" "$(faults)"

adb shell am force-stop "$ID"
echo "$pass passed, $fail failed"
[ $fail = 0 ]
