# Development

## Build

This takes a macOS or Linux computer with the Android NDK, SDK build tools, CMake, Ninja,
[Zig](https://ziglang.org), [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) (for the ARM64EC 64-bit graphics and audio drivers; release builds need it, others fall back to Zig's x64), Python 3 and a JDK.

```bash
git clone https://github.com/everettjf/PocketNT.git && cd PocketNT
```

| Script | Builds |
| --- | --- |
| `./scripts/build_kernel.sh` | the kernel, and its Android programs for graphics, sound and setup |
| `./scripts/build_driver.sh` | the Direct3D driver and the audio library, which are Windows DLLs |
| `./scripts/build_shell.sh` | the desktop's shell, a Windows program |
| `./scripts/build_apk.sh` | the app, with all of the above; run it last |

```bash
adb install -r build-apk/PocketNT.apk
```

A newer APK brings its own shell, graphics driver and audio library along; the Windows files stay.
`POCKETNT_RELEASE=1` makes the APK of a release, which cannot be debugged; `scripts/sign_apk.sh` then signs it with the
releases' key, which only the maintainer has.
`POCKETNT_APP_ID=com.pocketnt.app.test` makes an app that can be installed beside the usual one, with a Windows of its own.

## The root filesystem

To work on PocketNT itself it is quicker to run it from a shell than in the app. The C: drive is then made on the
computer. This needs `wimlib-imagex` and an `.esd` or `.wim` file ([where to get it](windows-image.md)); from an ISO, take
`sources/install.wim`. Set `--lang` to the language of the image, and `--index` to the edition. The driver and the
shell built above go into it.

```bash
python3 scripts/make_rootfs.py --image win11_arm64.esd --lang en-US --out rootfs
```

This takes about 4 GB. With `--small` it takes about 600 MB and has console programs only. With `--edge`
the image's Microsoft Edge goes along, another 750 MB.

```bash
adb shell mkdir -p /data/local/tmp/pnt && adb push build/android/pocketnt build/android/pntgpu build/android/pntsound rootfs /data/local/tmp/pnt/
```

```bash
adb shell "cd /data/local/tmp/pnt && ./pocketnt --root rootfs cmd.exe /c ver"
```

## Device workflow

Everything runs from `/data/local/tmp/pnt` on the device: the `pocketnt`, `pntgpu` and `pntsound`
binaries and the `rootfs` directory made by `scripts/make_rootfs.py`.

```bash
./scripts/build_kernel.sh && adb push build/android/pocketnt build/android/pntgpu build/android/pntsound /data/local/tmp/pnt/
```

The Direct3D driver and the audio library are Windows DLLs, built with zig. `make_rootfs.py` puts them
into the root if they are built; to replace them:

```bash
./scripts/build_driver.sh && adb push build/guest/pntd3d.dll build/guest/pntaudio.dll build/guest/pntsxs.dll build/guest/pntui.dll /data/local/tmp/pnt/rootfs/Windows/System32/
```

So is the shell, `pntshell.exe`, which shows the desktop, Start and the taskbar:

```bash
./scripts/build_shell.sh && adb push build/guest/pntshell.exe /data/local/tmp/pnt/rootfs/Windows/System32/
```

```bash
adb shell "cd /data/local/tmp/pnt && ./pocketnt --root rootfs --log k.log -v notepad.exe"
```

Start `pntshell.exe` in place of `notepad.exe` for the whole desktop. The first start on a new root
makes the user's account and takes some seconds longer. The app needs neither of the two pushes above: an
APK built after them brings the DLLs and the shell along.

GUI programs write `screen.bmp` next to `rootfs` unless `POCKETNT_SCREEN` says otherwise:

```bash
adb pull /data/local/tmp/pnt/screen.bmp && sips -s format png screen.bmp --out screen.png
```

To drive a GUI program from the shell, point `POCKETNT_INPUT` at a file and append lines
to it while the program runs:

```text
m 500 400 1        pointer at (500, 400), left button down
m 500 400 0        left button up
t Hello            characters
k 13 1             Enter down (Windows virtual-key code)
k 13 0             Enter up
w -120             wheel one notch towards the user
p some text        put this on the clipboard
h 120              wheel to the right
z 1600 900         the screen gets this size
B 2387             the battery: 83 %, plus 256 as there is one, 512 on the mains, 1024 charging, 2048 discharging
d 0                write the list of windows to the log
r<TAB>explorer.exe<TAB>C:\   start a program, with tabs between its arguments
```

`--drive D=/sdcard=Phone` adds a drive, `--iso FILE` puts a disc image into drive E:. In a debug build of the app, a program can be started on the desktop or in a
window of its own:

```bash
adb shell am start -n com.pocketnt.app/.MainActivity --es run notepad.exe
```

To see how the app is on a phone whose GPU does not fit, or when there is a new version, start a debug build with
`--es gpu "no test"` or `--es latest 9.9`.

Both `pntgpu` and `pntvk` can load another Vulkan driver than the phone's, such as Mesa's Turnip for Adreno (`driver/common/vk_loader.cpp`).
In the app it is imported under *GPU driver* in the menu, into `files/vulkan_drivers`. One that fails the test of `--probe` is not used, and
neither is one that crashed or hung twice before it had drawn anything: the phone's own is used again, and the menu and the report say why.
`POCKETNT_VULKAN_DRIVER=/path/to/driver.so` chooses one in a shell; without it nothing is looked for. `POCKETNT_VULKAN_STRICT=1` does without
the phone's own if that one does not load.

In an app that can be debugged, lines of `NAME=VALUE` in `files/environment.txt` are such variables, too.
`POCKETNT_VULKAN=1` registers the Vulkan driver for Windows programs (`driver/vkicd`), which is not finished. `POCKETNT_D3D9=warp` has the
processor draw Direct3D 9.

```bash
adb shell "am start -n com.pocketnt.app/.MainActivity --es own 'C:\\Windows\\regedit.exe'"
```

The app can also take a root made on a computer. Push it as an archive and let the app import it:

```bash
COPYFILE_DISABLE=1 tar -C rootfs -cf rootfs.tar . && adb push rootfs.tar /sdcard/Android/data/com.pocketnt.app/files/
```

```bash
adb shell am start -S -n com.pocketnt.app/.MainActivity --ez import true
```

The desktop takes keys about 14 seconds after its start.

## Logs

`--log FILE` writes the kernel log; `-v` adds detail and `-vv` traces every system call with
its arguments and result. Lines to look for:

- `is not implemented` – a system call with no handler, with its first four arguments.
  win32k calls return 0, others `STATUS_NOT_IMPLEMENTED`.
- `[exception]` – a fault in Windows code, with registers and a frame-pointer backtrace.
- `[process] terminating with` – a process ending on an error status, with the backtrace of
  the call to `NtTerminateProcess` (heap corruption reports end up here).

Environment variables for debugging:

| Variable | Effect |
| --- | --- |
| `POCKETNT_LOGTIME=1` | the time in front of each line, on one clock for all processes |
| `POCKETNT_NTTRACE=errors` or `all` | with `-v`, record NT errors or entry and exit events for [offline analysis](user-boot.md) |
| `POCKETNT_STACK=NtService` | who calls this service (needs `-vv`) |
| `POCKETNT_SLOW=300` | every system call that takes this many milliseconds, and who called it |
| `POCKETNT_COUNT=10` | every that many seconds, which services each process called most, how long they took, and how many faults were dealt with |
| `POCKETNT_VERBOSE=2` | the level that `-v` stands for, also in the app, which gives no other |
| `POCKETNT_HRTRACE=a.dll,b.dll` | every failing result these modules' status checks see |
| `POCKETNT_HRRANGE=1a000-2f000` | with `POCKETNT_HRTRACE`: only the checks between these addresses of the module, for one that is so large that tracing all of it takes too long |
| `POCKETNT_BREAK=a.dll+rva,...` | the registers whenever this code is reached |
| `POCKETNT_BREAKMEM=1` | with `POCKETNT_BREAK`, also the memory around what `x2` points to |
| `POCKETNT_NO_COUNTER=1` | on Linux: a read of the processor's cycle counter that the kernel has not replaced ends the program, as it ends some virtual machines |
| `POCKETNT_WATCH=x,y` | who draws on this point of the screen |
| `POCKETNT_SCREEN_SIZE=1600x1000` | the size of the screen |
| `POCKETNT_DPI=168` | the DPI of the session, 96 to 480; 96 if not set |
| `POCKETNT_GFLAGS=0x70` | `NtGlobalFlag`; 0x70 turns the heap's checks on |
| `POCKETNT_GPU=0` | no GPU adapter: Direct3D programs get WARP |
| `POCKETNT_LOG_LIMIT=2000000` | with `-v`, no more details once the log has this many bytes; the app sets it |
| `POCKETNT_SHARED_IMAGES=0` | every process reads DLLs into memory of its own |
| `POCKETNT_SOUND=file.wav` | what programs play goes into this file, not to the speaker |
| `POCKETNT_GPU_LOG=1` | `pntgpu` logs every command it is given |
| `POCKETNT_GPU_OLD=1` | `pntgpu` does without what Vulkan 1.1 lacks |
| `POCKETNT_SERVICES=Themes=4,WerSvc=3` | when services start: 2 with Windows, 3 when a program wants them, 4 never |
| `POCKETNT_GPU_MEMORY=imported` | this way of sharing memory with the GPU and no other: `exported`, `plain`, `dmabuf` or `imported` |
| `POCKETNT_GPU_CACHE=FILE` | where the pipelines that the GPU's driver has made are kept; without it `rootfs.pipelines`, beside the root |
| `POCKETNT_GPU_CRASH=N` | for tests: the GPU process crashes while it makes the n-th pipeline, as some drivers do; the next one leaves that pipeline out |
| `POCKETNT_GPU_SPIRV=DIR` | the SPIR-V of every shader is written there, for `spirv-dis` and `spirv-val` of the NDK |
| `POCKETNT_GPU_STEPS=DIR` | each thing that is drawn or computed is waited for, and the shaders of the last one are written there: for finding what stops a GPU. Very slow |
| `POCKETNT_FAILED_SPIRV=DIR` | the shaders of a pipeline that the GPU's driver refused are kept there, as they were and in other words |
| `POCKETNT_VK_DIAG=1` | `pntvk` logs what it found and the calls that fail |
| `POCKETNT_VK_LACKS=VK_EXT_a,VK_EXT_b` | Vulkan programs get a GPU without these extensions |
| `POCKETNT_GL_FAILED=DIR` | OpenGL shaders that were not understood are written there |
| `POCKETNT_GL_COMPUTE=DIR` | every OpenGL compute shader is written there, as HLSL |
| `POCKETNT_GPU_LACKS=null,d24` | the GPU is one without these: `null` descriptors, instance `divisor`, `demote`, 24 bits of depth (`d24`), texels of alpha alone (`a8`), images of three 32-bit numbers (`rgb32`), of four bits a colour in the order that Direct3D has (`4444`), the block formats 1 to 3 (`bc`; `transcode`: nor ASTC in the place of BC1), 4 and 5 (`rgtc`), 6 and 7 (`bptc`), typed buffers that begin at any 16 bytes (`align`: only at 64), images it can compress (`compression`), vertex buffers that keep their strides (`strides`: older drivers of Mali mix them up), typed buffers of more than 65536 texels in one view (`texels`: PowerVR has no more), geometry shaders (`geometry`: Metal), stream output (`streams`: Metal), draws of as many vertices as were streamed out (`streamed`: Mali), clip distances (`clip`: Mali). `zero`: new images are magenta, which shows who counts on zeros |

`--system` runs a program as the system account, as services run.

## Tests

```bash
./scripts/test_device.sh
```

builds and pushes everything, runs each `tests/guest/*.cmd` under `cmd.exe` on the device and
compares the output with the `.expected` file next to it. `--update` records the current output
(check it first); `REPEAT=5` runs each test five times, which finds races; names as arguments run only
those tests. Most are scripts. The programs among them are in `tests/guest/src`:

| Test | What it checks |
| --- | --- |
| `graphics` | Windows with Direct3D (both present models, whole frames and parts), Direct2D and DirectWrite, DirectComposition and Windows.UI.Composition: pixels on the screen, with WARP and with the GPU |
| `gpu` | 53 scenes, drawn with WARP and with the GPU and compared. `gpu.exe SCENE -v` runs one, `gpu.exe -b` measures frame times |
| `direct3d` | Direct3D 12 (30 frames) by WARP, and Direct3D 9 in a window |
| `draw9` | 26 scenes with Direct3D 9: fixed stages, shaders of all models, states, formats. Each has to look as WARP draws it. `draw9.exe DIRECTORY` keeps the pictures and measures the speed |
| `display` | The display through `QueryDisplayConfig` and DXGI and the pace of `WaitForVBlank` |
| `pace`, `pace_gpu` | Programs that present with a sync interval, in a window and to DirectComposition, draw as many frames as the display shows, and slower ones no fewer than they can: with WARP, and with the GPU |
| `signed` | Windows' own files are signed: their catalogs, and the database that finds the right one |
| `layouts` | What the keys of 15 keyboard layouts type, with Shift, AltGr, Caps Lock and accents |
| `direction` | With the Ctrl+Shift switch off, editors receive distinct left and right Shift scan codes and key states with Ctrl, and the keyboard stays the same |
| `langswitch` | Alt+Shift changes the keyboard language and Ctrl+Right Shift / Ctrl+Left Shift go to the next / previous keyboard. The focused window hears `WM_INPUTLANGCHANGE` |
| `modes` | Screens of another size: the list, and going there and back through GDI, DirectDraw, Direct3D 9 (32 and 16 bits) and DXGI |
| `clock` | The performance counter and the precise times, against each other and across threads. `clock.exe x` also measures what asking costs |
| `timer` | The frequency that the processor says is the one that Windows says, whichever core a program runs on, and locks hold that many threads fight for, as ntdll counts on that frequency there |
| `sound` | Playing by WASAPI, waveOut, DirectSound and Media Foundation, and what comes out |
| `wavenames` | A wave device says which audio endpoint it is, as `waveOutMessage` and `waveInMessage` ask |
| `loopback` | Low-latency WASAPI buffers, loopback capture of what plays, smooth start/stop ramps, and no sound from memory that a program never wrote |
| `speech` | Windows speaks a text aloud |
| `shortdib` | Bitmaps with less memory than their headers say |
| `stackend` | The end of a stack is an exception that programs can handle |
| `nesting` | Messages from the kernel inside each other, 60 deep |
| `objectinfo` | `GetUserObjectInformation`: the name, the kind and the flags of a desktop, and the error when there is too little room |
| `fixeddll` | A DLL that can be at one address only gets it |
| `resample` | Sound at another rate than the device's: a tone comes out as loud as it went in, and no other tone with it |
| `forms` | A WinForms and a WPF window, compiled on the device: controls act, pixels are right |
| `msi` | A package made on the device, with a part for 32-bit programs, is installed and removed, also as a program opens it |
| `changes` | Directory change notifications, file attributes and times |
| `devices`, `devquery` | The list of devices as Device Manager reads it, Uninstall and the scan; the same list and the classes by query, as `pnputil` asks |
| `sharing` | Share modes, and files that are mapped, run or deleted while open |
| `shorter` | A file overwritten with a shorter text keeps nothing of the old one; a file that is mapped is not cut |
| `profile` | `LoadUserProfile` keeps the person's own profile |
| `answers` | what programs are told about sockets, jobs, processes, memory and window classes, and the counters Task Manager reads; services that share processes |
| `hardware` | processor identity, topology, caches, frequencies, SMBIOS, system identity and DXGI through the standard Windows interfaces |
| `serviceorder` | A program's service that starts by itself starts after Windows' own, and needs the session manager, so that neither waits for the other |
| `clients` | Services go on when many of their clients end, some of them in the middle of a call, and so do programs that copy handles to one that ends |
| `canceled` | What becomes of a message that is canceled, of one that was reserved, and of a thread that comes for a message and finds none |
| `canceledcalls` | Asynchronous remote procedure calls that are canceled all end, and so do those after them; no thread is left waiting |
| `unanswered` | One side of a remote procedure call ends in the middle of it, and the other one's call fails |
| `pipenowait` | A pipe with `PIPE_NOWAIT` answers at once: nobody has connected, nothing to read, no more room |
| `drivers` | The driver store refuses a package that is not signed, for that, also when its service has ended before, and at once when that is disabled; and the database that Windows keeps it in |
| `textures` | Textures that two devices of a program share: with handles, numbers, keyed mutexes and fences, with WARP and with the GPU |
| `rows` | Textures that the processor maps: rows at multiples of 64 bytes, and every byte in its place |
| `video` | A Direct3D device for video, and what 11.1 added: part of a view cleared, constants from an offset |
| `textscale` | Text under a world transform that enlarges, as Qt draws it |
| `owners` | Whose the folders of Windows are, and what users may do there |
| `useracl` | A file a program creates in the user's own folder: its owner and DACL are the user, SYSTEM and Administrators, and no one else |
| `folders` | The folders every Windows has are there: the common files, the public ones, the user's |
| `records` | OLE DB and ADO are there: a table in memory gets three records and sorts them |
| `packet` | Characters that no key stands for |
| `typing` | What Android's keyboard types reaches a program with a low-level keyboard hook, as Remote Desktop is, as keys with scan codes |
| `scrolling` | What a window's scroll bars tell programs, and the list of its properties |
| `themedbars` | The same with the visual style, where uxtheme and the common controls take the mouse on the bars; the thumb is drawn where the position is |
| `repaint` | `WM_PAINT` without anything to paint, for programs that ask for the next frame |
| `scrollover` | A window that scrolls below a child that stays, as a list below its header, does not take the picture of the child along |
| `scrollpaint` | A window that scrolls, or clears its ground, is not seen before the program has painted; what moves is right |
| `regiondc` | A device context for a region draws within it, whatever the program selects as its clip region later |
| `sixteen` | Text on a texture of 16 bits through the DC that Direct3D makes of its memory; statistics of frames |
| `sameserial` | The volume's number is the same whether a file is asked for it by its name or by a handle |
| `monitorof` | The monitor as a window sees it, with and without the taskbar, and its points on the screen |
| `fullmode` | A window that fills the screen stays there when the screen gets another size |
| `barscale` | The display gets another scale: the taskbar is drawn in all of its new height as soon as it has it |
| `placement` | `GetWindowPlacement` with a work area smaller than the screen; the least size of a window |
| `taskbar` | A taskbar of another program takes the place of ours and gives it back: the work area and maximized windows |
| `startscale` | Start is open and the display gets another scale: it closes, also with a menu open in it, and can be opened again. For another size of the screen it stays |
| `iconplaces` | The desktop's icons are where they were after Refresh and after it starts again, also those that the shell itself has moved, and none lies on another one |
| `dragged` | Programs that draw their own title bar have Windows move or size the window, and name no place for it |
| `snapped` | A window that is dragged to an edge of the screen gets half of it, or all, and its own size again when it is dragged away |
| `captured` | A window hears that it lost the mouse, also when Windows took it: to move the window, for a menu, a scroll bar, a button of the frame |
| `pictures` | A picture in the clipboard, given in one format and asked for in another |
| `awake` | What programs ask of the display, and that it ends with the thread, the handle and the process |
| `powersettings` | Who watches the source of power, the battery or the display hears the value at once, and when it changes |
| `bits` | A download job takes a file: the User Manager knows the user, and the service may call the user's programs |
| `opening` | Files and links lead to a program that is there; the picture of the desktop is kept, and windows hear of a new one |
| `cases` | Files, and keys and values of the registry, are found by names in another case, with letters beyond a to z, and are not made twice; a file is renamed to its own name in another case; programs get capital and small letters, and compare names, as on Windows |
| `addresses` | Code runs at every address below 4 GB that a program can have it at, in 32-bit programs too |
| `resources` | Files opened only for their resources, also those for another processor, in 32-bit programs too |
| `threads` | Suspending, inspecting, redirecting and ending threads |
| `signals` | Signals while hundreds of threads wait for something else: none is lost, who waits longest is first, and they are as quick as without |
| `newapc` | APCs for a thread that has just been made run before its own routine |
| `killed` | Threads are terminated while their code is being translated, and new code still runs |
| `crashlog` | Programs end by mistake in eight ways, and the kernel writes down which one, what it was and where |
| `dying` | Handles are taken out of programs that are just ending, and the session goes on |
| `unmasked` | A thread starts with no exception of floating point wanted, in x64 programs, too |
| `readback` | x64 code that reads after it has written does not wait for the write, unless the processor is too old for that |
| `threadends` | Threads leave no memory behind, whichever way they end, so that a 32-bit program does not run out of room for new ones |
| `earlystop` | Threads can be suspended and looked at from their first moment on, while the processors are busy |
| `firsthand` | A program that hears of every exception first, as Java does, hears of none from Windows' own libraries |
| `layered` | A window with a picture from `UpdateLayeredWindow` shows that picture, whatever is painted into it |
| `menuvisuals` | What DirectComposition draws in a layered child without a bitmap is seen, as in the menus of Edge |
| `memorydc` | A memory DC says that it is one, and GDI+ draws on all of its bitmap, the right way up and in its colours, also past the size of the screen |
| `hiddendc` | The DC of a hidden window: nothing is drawn there, it takes no longer for a large window, and a program that keeps it draws once the window shows |
| `messages` | Messages between threads and processes, timeouts, programs that hang; work for a `DispatcherQueue` |
| `messagepos` | Where the pointer was at a message, also at those of timers and for painting: `GetMessagePos`, by which tips find their place |
| `winhooks` | Window hooks, also for a thread of another process, and the hook of the message loop |
| `automation` | UI Automation reads the windows of another program |
| `focus` | The focus and the keys go to a child window of another thread, as WebView2's page is |
| `hotkeys` | Hot keys and the shell hook |
| `hung` | Programs that no longer answer do not stop the taskbar, nor who asks for their windows without waiting |
| `tray` | An icon and a message in the notification area, what the taskbar tells of its place, and the icons behind the arrow |
| `idle` | How long the user has been away: every kind of input counts |
| `clip` | A program keeps the mouse in a part of the screen, until it lets go or another one comes to the front |
| `guards` | Several threads come to one guard page at once: one gets the exception, the others go on |
| `pieces` | Memory that is committed, written to and given back in many small pieces, as browsers do it, never runs out |
| `resting` | The mouse rests, and the window under it changes: it hears of the mouse, as when that moves |
| `setcursor` | A program moves the mouse: the window there hears of it, once, and a game that keeps it in the middle is not told without end; a timer and a letter say where the mouse is, and a tooltip comes |
| `times` | The processor time of processes, threads and jobs, also of those that have ended |
| `maximize` | `SC_MAXIMIZE` sent to a hidden window, with and without the maximized style |
| `todesktop` | A hidden child moved to the desktop with `SetParent`: it and the windows raised after it stay behind the topmost ones |
| `reframe` | A frame that changed: only the frame is painted again, and what is in it where the client area became another one, the program asks for it (`WVR_REDRAW`) or the window has another shape |
| `style` | The visual style is there when the user is logged on before it is loaded |
| `themedparts` | A part of a themed frame looks as it does in the whole one: a group box that leaves its text out, a button, the page of a tab |
| `protect` | Data protected as the first thing in a session, when `lsass.exe` is only starting |
| `dpi` | What programs are told on a screen with 192 DPI, also those that free user32 and load it again |
| `look` | What windows and controls look like; pictures stretched and scrolled; regions of polygons |
| `datagrams` | Datagrams that come at once wait until the program reads them; asking for a socket's events again and again slows nothing down |
| `refused` | Datagrams to a place where nobody listens: a receive says so, and nothing if the program has turned that off; sends go on |

```bash
./scripts/test_gpu.sh
```

draws the scenes of `gpu` again as phones with an Xclipse, an Adreno, a Mali or only Vulkan 1.1 have to, by the last three variables above. That
shows that our side of it is right, not that their drivers are.

```bash
./scripts/test_apps.sh
```

starts whole programs and looks for their windows: the desktop, a program and the Command Prompt from Start, Explorer,
Notepad, Registry Editor, Character Map, Task Manager, and the programs of [the list](programs.md). It also has the console
programs of that list do some work, and compares what they print. Programs that are not installed in the root's `Program Files` are
skipped. A fault in any of their processes is a failure too. With names, it runs only those: `test_apps.sh git firefox`.

```bash
./scripts/test_app.sh
```

tests the Android app: that Windows starts, that File Explorer and the other basic programs open and stay open, programs in the desktop and in windows of their own, that Edge stays open, a
start without the GPU, and what happens when Windows is killed. It installs a debug build of its own beside the usual
app; Windows has to be installed in that one by hand, once.

```bash
./scripts/bench.sh
```

measures how fast programs are: the same work, built for ARM64, x64 and x86.

Tests of the Android app and of the kernel on Android need a real phone. The emulator is not used: it has no GPU that PocketNT could draw with,
and it ends when Windows reads the processor's cycle counter.

Without a phone, `PNT_DIR=… ./scripts/test_local.sh` runs the guest tests on an ARM64 computer with Linux, but for those of the
GPU, sound and the network. GitHub does that for every pull request, with a Windows that `scripts/get_windows.py` and `pntsetup`
get from Microsoft and install for the run; nothing of it is kept ([build.yml](../.github/workflows/build.yml) has the steps).

The archives for Linux ([linux.md](linux.md)) are made of the kernel, the drivers and the shell that were built before, and of the program with the
window, which is built in a container and needs Docker:

```bash
./linux/build_desktop.sh arm64 && ./scripts/pack_linux.sh arm64
CPU=x64 ./scripts/build_kernel.sh && ./linux/build_desktop.sh x64 && ./scripts/pack_linux.sh x64
```

GitHub takes both through what that document says, on computers with these processors. `./scripts/test_linux_app.sh DIR` tests the window without
a screen, with Xvfb or, with `WAYLAND=1`, Weston; `./scripts/test_local.sh` runs the guest tests on x64, too. Where a processor or a GPU has
other answers than those of `tests/guest/*.expected`, they are in `on_x64` and `on_macos` there. QEMU's own x64 processor allows things that real
ones do not, such as a segment without a selector: only a real one says that something works.

On a Mac with an Apple chip, PocketNT runs in a virtual machine of its own ([macos.md](macos.md)). `macos/protocol.h` is what its two sides say to
each other, `macos/host` the command, `macos/guest` the only program that is always there. To build the archive, after the kernel, the drivers and
the shell:

```bash
./macos/build_linux.sh   # the Linux; needs Docker on a Mac
./macos/build_guest.sh   # what it starts with; needs mke2fs
./macos/build_host.sh    # the command, libkrun and gvproxy; needs Rust and Go
./scripts/pack_macos.sh
```

That also makes `build/PocketNT.app`, the desktop in a window (`macos/app`). `./scripts/test_macos_app.sh WINDOWS.IMG` tests it with copies of a disk
that has Windows; its window stays behind the others meanwhile. `POCKETNT_DISK` gives the app another disk, and `POCKETNT_VERBOSE=1` writes every system
call to `~/Library/Logs/PocketNT/kernel.log`, which makes Windows many times slower.

A Mac opens an app from the internet without a warning only if Apple's notary has seen it. That needs a paid developer account, whose name and
app-specific password are in the environment (`APPLE_ID`, `APPLE_SPECIFIC_PASSWORD`, `APPLE_TEAM_ID`):

```bash
SIGN_AS="Developer ID Application: …" ./scripts/pack_macos.sh
./scripts/notarize_macos.sh
```

GitHub does nothing of this: its Macs offer no virtual machines. Build and test it on yours: `./scripts/test_macos.sh DIR` those of the command, and
`BUSYBOX=FILE ./scripts/test_macos.sh DIR guest` the guest tests, where DIR is the unpacked archive after `setup.sh`.

`OLD_LINUX=1 ./scripts/test_device.sh` runs the tests without what Linux got after 4.14, as on many phones with Android 10 to 12
(`kernel/src/oldlinux.hpp`).

`UNTRAPPED=1 ./scripts/test_device.sh` runs them as on a Linux that does not show the seccomp filter every system call, as the Android side of
HarmonyOS seems not to: Windows' DLLs get another instruction in place of `svc` then (`replace_calls` in `kernel/src/image.cpp`).
`OLD_CPU=1 ./scripts/test_device.sh` runs them as on a processor of ARMv8.0, which most budget phones up to the Snapdragon 680
have: the atomic instructions of ARMv8.1 in Windows and in programs are replaced, and the few that are not are made illegal, so that the
kernel does their work (`kernel/src/oldcpu.hpp`). It uses several hundred MB for libraries of its own in `rootfs.images-old-cpu`.

`X64=1 ./scripts/test_device.sh` builds the programs of the tests for x64, so that all they check is also checked through Windows'
translator. What they print is the same.

```bash
./scripts/check_images.py
```

asks whether Microsoft still has the Windows images the app downloads. With `--x86` it also checks the numbers the app knows their
32-bit parts by; run it so after every change to what `setup/main.cpp` takes for that part. `scripts/check_programs.py` asks the
makers of the programs in *Get programs* the same, and compares the checksums. GitHub runs both once a week.

## A release

A release has four files. The app looks for the APK under exactly this name when it offers an update.

| File | Made by |
| --- | --- |
| `PocketNT-VERSION.apk` | `POCKETNT_RELEASE=1 scripts/build_apk.sh`, `scripts/sign_apk.sh` |
| `PocketNT-VERSION-linux-x64.tar.gz`, `PocketNT-VERSION-linux-arm64.tar.gz` | `linux/build_desktop.sh`, `scripts/pack_linux.sh`, for each |
| `PocketNT-VERSION-macos-arm64.zip` | `macos/build_guest.sh`, `macos/build_host.sh`, `scripts/pack_macos.sh`, `scripts/notarize_macos.sh` |

The version is in `app/AndroidManifest.xml`, for all of them. Build everything again after it has changed, `macos/build_host.sh` too, which writes it into the
Mac's app. Before the release each of them is installed once as a user would, and the phone is compared with the version before: start, memory, `scripts/bench.sh` and `gpu.exe -b`.

## How fast it is

`scripts/bench.sh` on a Pixel 10 Pro with PocketNT 0.2.6, the better of two runs. The same source is built for each kind of processor; x64 and x86 go through Prism.

| Work, in a second | ARM64 | x64 | x86 |
| --- | --- | --- | --- |
| checksums (whole numbers) | 513 MB | 360 MB | 327 MB |
| queens (branches and calls), boards | 38.5 million | 19.2 million | 19.2 million |
| sorting, numbers | 13.8 million | 8.2 million | 5.0 million |
| matrices (floating point), Mflop | 12,056 | 13,789 | 11,763 |
| sines | 162 million | 104 million | 64 million |
| copying memory | 19.1 GB | 18.2 GB | 18.3 GB |
| calls of the system | 1.66 million | 1.59 million | 1.17 million |
| files made, written and deleted | 10,090 | 9,910 | 9,660 |
| programs started | 2.3 | 2.3 | 2.0 |

ARM64 code runs as it is, so its numbers are those of the processor. x64 programs reach half of that where there are many branches, and nearly all of it where the
work is in loops or in Windows. Starting a program is what costs most.

## Rules for this code base

- Clean room: work from public documentation, public structure layouts and observed
  behaviour. Do not copy Microsoft code. Disassembly is for understanding an interface
  while debugging, not a source to transcribe.
- Never commit Windows files. The root is built from the user's own install image.
- No translator of our own: ARM64 code runs as it is, and x64 code with Prism, unmodified, from the user's Windows.
