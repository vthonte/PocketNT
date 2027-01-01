# Architecture

PocketNT is one program, `pocketnt`, that plays the part of the Windows kernel for the
Windows code it loads. This page follows a program from start to its first window.

![From top to bottom: unmodified programs; Windows' own DLLs; system calls, caught with seccomp; PocketNT with its kernel, drivers and shell; and below it Android, Linux (beta) or macOS (beta)](images/architecture.svg)

Most of it is written for a phone. [On computers](#on-computers), which are in beta, the kernel is the same, and what lies below it is not:

| | Android | Linux (beta) | macOS (beta) |
| --- | --- | --- | --- |
| Processor | ARM64 | ARM64, x64 | Apple chips |
| Linux below the kernel | the phone's | the computer's | a small one that PocketNT brings, in a virtual machine |
| x64 programs | Prism | on x64, the processor itself; on ARM64, Prism | Prism |
| 32-bit programs | Prism | on x64, the processor itself; on ARM64, Prism | Prism |
| GPU | the phone's Vulkan driver | the system's Vulkan driver | Metal, through MoltenVK |
| Sound | AAudio | PipeWire, PulseAudio or ALSA | Core Audio |
| Window | `app/` | `linux/desktop`, with SDL | `macos/app`, with AppKit |
| Drive C: | files in the app's folder | files in a folder | a disk in one file |

## One Windows process, one host process

Each Windows process is a Linux process running its own copy of `pocketnt`. Windows code
and the kernel share that process's address space. `AddressSpace` (`vm.hpp`) keeps the
Windows view of it: every range Windows code can see was reserved through it, with its
allocation base, state, protection and type, and those are applied to the host mapping.

Child processes come from the session's zygote (`spawn.hpp`): a copy of the kernel forked at the very
start, before the seccomp filter and any thread exist. On request it forks and runs a fresh
kernel. There is one for all processes, because Android lets the apps of a phone have few
child processes. The parent describes the new process in a `BootSpec` and sends it over a control
socket with the file descriptors behind inherited handles. The socket then carries the child's "ready" report, the parent's "resume" and, at the end, the exit status.

What processes have in common is in the *session*: shared memory mapped at the same address in
each of them, with a heap (`win32k/session.cpp`). Windows, GDI objects, the registry's changes,
and the state of kernel objects that more than one process uses (`ke.hpp`) are there.

## Start

`boot.cpp` maps `ntdll.dll` and the program, then builds the PEB, the TEB of the first
thread, KUSER_SHARED_DATA, the process parameters, the
API set schema and the NLS tables. The thread enters `LdrInitializeThunk`, and the
Windows loader in `ntdll` takes over: it loads DLLs, runs their initializers and calls the
program's entry point. PocketNT only answers its system calls.

The page with the time that programs read (KUSER_SHARED_DATA) is one for the session. The host keeps it: 250 times a
second while something is drawn, 64 times when nothing happens.

**Shared images.** Sections in Windows' files are not aligned to pages, so the files cannot be mapped as they
are. For everything in `C:\Windows` and `C:\Program Files`, `image.cpp` keeps a copy next to the root
(`rootfs.images`) that can be: laid out as in memory, and relocated to an address of its own, the same in every
process. The pages of a DLL are then in memory once, and the phone can drop them and read them again. On the
Pixel the desktop's 13 processes take about 255 MB this way and 620 MB without. A copy is made when an image is first
used, and again when its file has changed. This also covers installed programs under the user's `AppData`; daily cleanup removes stale entries and trims
the cache to 1 GiB. Verbose logs report the time spent mapping each image. Android does not
let an app run pages of a file that were written to, so code that a program patches becomes memory of its own
(`vm.cpp`).

## System calls

ARM64 Windows enters the kernel with `svc #0`, with the service number in `x8`.
`trap.cpp` installs a seccomp filter that lets `svc` from the kernel's own code (and
libc's) through and makes every other `svc` raise `SIGSYS`. The handler saves the
Windows registers, switches `x18` (Windows keeps the TEB there; host code gets its own
value), and dispatches by number.

Numbers differ between Windows builds, so none are written down. At start
`bind_syscalls` (`syscall.hpp`) reads the `svc` immediate of each `Nt*` stub `ntdll`
exports, and later those of `win32u`, and binds them to handlers registered by name with
`NTSYS(NtSomething)`. A call with no handler is logged with its first arguments.

The same handler deals with what Linux keeps from user mode but Windows allows, such as
reading some system registers with `MRS`.

Windows 11 uses the atomic instructions of ARMv8.1 everywhere, and processors of ARMv8.0 do not have them. There
`oldcpu.cpp` changes the shared images as they are made: a jump stands in the place of each such instruction, to a piece of code
behind the image that does the same with load-exclusive and store-exclusive. Only what is reached from the start of a function counts
as code, since constants can look like instructions. A signal that finds a thread in such a piece takes it back to where the program believes
to be. What was not replaced traps, and the handler does its work.

## The NT side

| Area | Where |
| --- | --- |
| Virtual memory, sections, images | `vm.cpp`, `image.cpp`, `nt/vm.cpp` |
| Objects, handles, the object namespace | `object.cpp` |
| Files: drive C: is the root, Z: is the host's `/`, others by `--drive`; case-insensitive lookups. The names in large directories are kept, and watched with inotify | `fs.cpp`, `nt/file.cpp` |
| Registry: hives read in place, changes journaled next to them | `registry.cpp`, `nt/registry.cpp` |
| Events, mutants, semaphores, timers, waits | `object.cpp`, `nt/sync.cpp` |
| Directory change notifications, over inotify | `nt/notify.cpp` |
| I/O completion, named pipes | `nt/iocp.cpp`, `nt/pipe.cpp` |
| Processes and threads | `nt/process.cpp`, `nt/spawn.cpp`, `spawn.cpp` |
| Consoles: on the terminal, or in a window of Windows' own console host | `console.cpp`, `nt/condrv.cpp` |
| CSRSS, answered in place by the calling thread | `nt/csr.cpp` |
| System information, performance counters | `nt/system.cpp`, `nt/pcw.cpp` |
| ALPC, the ports under local RPC and COM | `nt/alpc.cpp` |
| Sockets, network interfaces, DNS, ping | `nt/afd.cpp`, `nt/nsi.cpp`, `nt/dns.cpp`, `nt/icmp.cpp` |
| Tokens, access checks, the security driver | `nt/token.cpp`, `nt/ksec.cpp` |
| Sound streams, the multimedia class scheduler | `nt/sound.cpp`, `nt/mmcss.cpp` |
| The user's account | `nt/accounts.cpp` |
| The time zone | `timezone.cpp` |
| Security descriptors: kept with files, not enforced | `nt/security.cpp` |
| Windows Notification Facility | `nt/wnf.cpp` |
| File locks, share modes | `nt/lock.cpp` |
| The mount manager | `nt/mount.cpp` |
| Plug and Play: the devices that Device Manager lists | `nt/devices.cpp` |
| The store of drivers: which packages there are. None of them runs | `nt/drivers.cpp` |
| Services that start when a program looks for their interface | `nt/triggers.cpp` |

**Security descriptors.** None is enforced; a program that reads one sees what Windows would give it. What a program sets
with `NtSetSecurityObject` is kept beside the file, in an extended attribute of the host's, and reported back as given. A file no
one gave a descriptor to gets one by where it is: the folders Windows and its programs live in belong to TrustedInstaller (the
drive's own and what Windows' setup makes) or Administrators, with SYSTEM, Administrators and read/run for Users; a user's own
folders (`C:\Users\…`) belong to that user, with SYSTEM, Administrators and the user; anything else is the user's and open to
Everyone. A registry key keeps its descriptor with the key.

**Waits.** One lock guards all signal states of a process. A thread that blocks registers a
`Waiter` that says what for: objects, a completion port, or an alert to itself. A signal wakes
only those it concerns. State shared with other processes is in the session, and a change there
also wakes the threads of other processes that wait for a shared object, and only those.

**Calls between processes.** Every ALPC port has a futex in the session. The sender of a message rings
it, and the thread that reads the port wakes without a detour through anything else. A call to a
service and back takes 0.7 to 1.7 ms on the Pixel.

**Counting messages.** `rpcrt4` frees what it has for a port when it has handled as many messages as
`NtAlpcQueryInformation` says came. So the count has to include every message, also the answers that a
thread was waiting for, or a server frees a connection that another thread still works on.

**Files that others have open.** Share modes, and the rules about deleting or replacing a file that
is mapped or runs, hold between all processes. Each open file has locks on bytes far behind any
real end of the file, one for each kind of access it uses or denies. The host's kernel keeps them
and drops them when a process dies, however it ends.

**Suspending threads.** A thread is stopped by a signal and reports the registers of its Windows
code, also from within a system call. This is what debuggers, garbage collectors and crash
handlers build on.

**The registry's journal.** Every process reads it at its start. The first one of a session writes it anew when it has
doubled, without what later records replace. A record that cannot be written whole, because the storage is full, is taken back:
half a one would hide all that follow.

**Address space.** Windows gives programs 47 bits of addresses, the phone's kernel 39. Programs are told
the Windows limits, since some check them, and what they reserve at an address of their own choosing
beyond the phone's range is refused; those tested then take what they get. Placeholders, which
Chromium and .NET use to split and replace reservations, are kept by `AddressSpace`.

**Thread-local storage.** When a slot is given to a new owner, it is cleared in all threads of the process.

**Images for two processors.** Many System32 DLLs contain two views of themselves (ARM64X): one for ARM64 programs, and one for
x64 programs. What differs is listed in the file, and `image.cpp` applies it when the process needs the other view.

**Several versions of one DLL.** Windows makes an activation context from a program's manifest and the
assemblies in WinSxS. Here (`sxs.cpp`) it says two things: common controls are always version 6, and
where the DLLs of assemblies are. Private assemblies are directories next to the program. Shared ones, such as the libraries
of Visual C++ 2005 and 2008, are put into WinSxS by installers, through `sxs.dll`. Windows' own leaves that to its servicing service,
which PocketNT does not have, so programs get `pntsxs.dll` (`driver/sxs`): it keeps shared assemblies as files, and passes the rest on to
Windows' `sxs.dll`. Of several versions of a shared DLL, programs get the newest.

**x64 programs.** PocketNT has no translator. Windows 11 for Arm brings one, Prism (`xtajit64.dll`), an ordinary DLL that `ntdll` loads
into the process of an x64 program. System DLLs run in their x64 view, whose code is still ARM64 (Microsoft calls it
[ARM64EC](https://learn.microsoft.com/en-us/windows/arm/arm64ec)), so only the program's own code is translated. What the kernel does for it:

- a map with a bit for each page (`EcCodeBitMap` in the PEB) says which code is native; the metadata of each image has the ranges;
- each thread gets a `CHPEV2_CPUAREA_INFO` and a second stack, for the translator;
- where a thread is to go on at an x64 address, after an exception, for instance, it goes to `KiUserEmulationDispatcher`;
- a thread in translated code is not stopped where it is: the kernel rings the translator's doorbell, and the thread stops at the
  next x64 instruction where its registers are known. One that another thread terminates ends there, too: the translator would wait
  for it otherwise, or for a lock that it had;
- the translator marks pages whose code it has translated as clean (`NtSetInformationVirtualMemory`). A write to one, by the program or by
  the kernel for it, raises an exception that the translator handles: it forgets that code, and the write is done again. Without this
  it would translate code beside data anew each time it runs;
- Windows' service `XtaCache` compiles what was translated when a program ends, and keeps it in `C:\Windows\XtaCache` for the next
  start. It starts when a translated program looks for it, or with Windows once it has kept something. The compiler is to run in an
  app container, which only the firewall's services can register: they run then, on a driver that takes every rule and holds nothing up.
  App containers do not isolate here. A damaged file there is used all the same, so a program that fails in such code, or in the
  translator, loses what was kept of it (`crash.cpp`);
- the translator's ordered loads and stores need aligned addresses before ARMv8.4, and are a signal where x64 code has others. Where
  that happens often, `unaligned.cpp` puts a jump to a barrier and an ordinary access, in kept code too;
- x64 programs may read and write at any address in an order that ARM64 only guarantees at aligned ones: such an access
  faults, and the kernel does it;
- the drivers for graphics and sound are also built for x64 (`pntd3d64.dll`, `pntaudio64.dll`), and so are `pntsxs64.dll` and `pntui64.dll`.

**32-bit programs.** They run with Microsoft's `wow64.dll`, `wow64win.dll` and `xtajit.dll`, over the 32-bit DLLs in `SysWOW64`. A process
has both: the 32-bit side below 4 GB, the 64-bit one above, but for `xtajit.dll` at the end of the 4 GB.
`wow64.dll` turns most system calls into those of 64 bits; what it passes on as it is, the
kernel reads and writes in the 32-bit layout (`g_wow`): the parameters of window messages and hooks, requests to devices
such as sockets, attributes and headers of messages between ports. A thread that another one terminates is first suspended the
way `SuspendThread` does it, outside of the translator. The drivers for graphics and sound are also built
for x86 (`pntd3d32.dll`, `pntaudio32.dll`), as are `pntsxs32.dll` and `pntui32.dll`.

**Job objects.** Processes can be put into jobs, with their limits and notifications. The limit on the
number of processes and ending with the job are enforced; memory and time limits are only kept (`nt/job.cpp`).

**Services.** Microsoft's `services.exe`, `lsass.exe` and `svchost.exe` run as they are. The
kernel starts the service control manager when a program first looks for one of its ports, and
the programs of `--system` run with the system's token.

**Windows sessions.** System launches and service accounts start in session 0,
interactive programs in session 1. A child takes its primary token's session.
CSR uses `\Windows` in session 0 and `\Sessions\1\Windows` in session 1.
The default directories for events, mutants, semaphores and sections are
`\BaseNamedObjects` and `\Sessions\1\BaseNamedObjects`, respectively.
`Local\` selects the default directory and `Global\` selects the first.
Both sessions still share desktop state.
See the [session tests and limits](user-boot.md).

**The user.** Programs run as a user that Windows itself knows. On a new root the host starts
`lsass.exe` once as Windows Setup would, since only then does it create its policy and accounts.
Then `pntshell.exe logon` adds the account `user`, an administrator without a password, and logs it
on; the kernel takes the token that comes out for the programs of the session. Later starts only log
on. Programs that ask `lsass.exe` for something before that is done wait for it.

**Time zone.** Android names zones as the tz database does, Windows in its own way. A table leads from
one to the other. The result is checked against the phone's offsets in January and July; if they
differ, any zone with the same offsets is used. The rules for daylight saving time are Windows' own.

**Consoles.** A console program talks to the console driver, `\Device\ConDrv`. Started from a
terminal, it finds `console.cpp` there, which is both the driver and the console host and draws
with escape sequences. Started from the desktop, it gets a window as in Windows: `nt/condrv.cpp`
is only the driver, and starts Microsoft's `conhost.exe`, which shows the window. Requests travel
between the two processes over a socket with all their input and output. Each handle to a console
keeps its own connection, so conhost hears when a program is gone, however it ended. Ctrl+C and
the close button run the control handlers of the programs in the window.

## win32k

`user32`, `gdi32` and `win32u` expect win32k, the kernel half of the window manager and
GDI. It lives in `kernel/src/win32k`.

- **Connection** (`shared.cpp`, `thread.cpp`). When `user32` connects, the kernel maps the
  data it reads without asking: SHAREDINFO, the server info with system metrics, colours
  and brushes, the handle table, and the desktop heap where window and menu objects live
  in the layout `user32` reads them in.
- **Windows and messages** (`window.cpp`, `class.cpp`, `message.cpp`, `defwnd.cpp`).
  Sending a message to a window procedure is a *user-mode callback*: the kernel calls into
  `user32` on the thread's stack and gets the result back through `NtCallbackReturn`
  (`trap.cpp`, `user_callback`). Posted and input messages wait in per-thread queues.
  System classes (Edit, Button, ...) are registered by the server; common controls are
  registered on first use by calling `comctl32`.
- **Hooks** (`hook.cpp`, `events.cpp`). A hook for one thread is called in that thread, one for
  all threads only in those of the program that set it: no DLL is carried into all other programs. A
  hook for one thread of another process is: its DLL is loaded there, as on Windows.
  DirectUI, on which Explorer is built, also hooks the message loop itself to bring in work from
  other threads (`message.cpp`).
- **Painting** (`paint.cpp`, `dc.cpp`, `draw.cpp`, `gdi.cpp`). Every top-level window has a
  surface in the session that programs draw into through DCs; the kernel draws the non-client
  area (frame, caption, menu bar, scroll bars) unless a theme does. One without a bitmap of its own
  (`WS_EX_NOREDIRECTIONBITMAP`) starts empty, and takes no memory before something is drawn on it.
- **The session host** (`host.cpp`). A process without Windows code. It composes the surfaces into
  the frame buffer, takes input in, has the visual style loaded, and cleans up after processes
  that died. When the session ends it asks every program first (`WM_QUERYENDSESSION`), and waits
  for answers but not for programs that hang. The display goes to the app through shared memory,
  or to a BMP file. A comment in the file describes what app and host say to each other.
- **Views** (`view.cpp`). The desktop can change its size at any time. A program's main window can leave it
  for a view: a screen of its own, which the window fills and where its menus and dialogs open. The app shows each
  view as an Android window.
- **Menus, moving and sizing, clipboard** (`popup.cpp`, `sizing.cpp`, `clipboard.cpp`). These
  loops run on the owner's thread as on Windows. Text is exchanged with Android's clipboard.
- **Text** (`font.cpp`). A TrueType reader (character maps, glyph outlines, metrics) and a
  scanline rasterizer that subsamples for smooth edges. Text falls back to Microsoft YaHei for
  characters the chosen font lacks.
- **Game controllers** (`nt/pad.cpp`, `rawinput.cpp`). The app sends each state of one. For programs it is what an Xbox 360 controller
  is on Windows, two devices: an XUSB interface, which `XInput1_4.dll` finds, opens and asks, and a HID device with a description that
  `hid.dll` can read, for DirectInput and raw input. The configuration manager's requests, which SetupAPI makes too, find these
  interfaces and no others, and list the two among the other devices (`nt/devices.cpp`); who registered for news of devices gets them through a WNF state.
- **Input** (`input.cpp`). Pointer, key and character events come from the app, or as lines from
  `POCKETNT_INPUT`. `TranslateMessage` maps a US layout; text from the phone's keyboard
  arrives as characters. The host also tells the app where the pointer is and its shape; with the
  mouse of the app on, the app draws that pointer itself and sends it through the same lines.

- **DPI** (`sysparams.cpp`, `dp()` in `view.cpp`). The session has one DPI, which every program is told. Metrics, frames, menus
  and system fonts follow it. The app chooses it so that a pixel of Windows is one of the screen.
- **Carets that programs draw** (`drawncaret.cpp`). Browsers and many toolkits tell nobody where their caret is, and the
  phone's keyboard has to know. After a click the host looks at what changes in the picture: an upright bar of one colour
  that comes and goes, or a band of the colour for a selection, where the pointer is the one for text.

## The shell

`shell/` is a Windows program, `pntshell.exe`, built with zig and written against public interfaces. It
asks `shell32` for the desktop, which brings the icons, their menus and drag and drop, and draws the
rest itself:

| Part | Where |
| --- | --- |
| Start: pinned and all programs, search, power | `start.cpp`, `programs.cpp` |
| The taskbar, hot keys, snapping, the clock | `taskbar.cpp` |
| The window switcher, with live thumbnails | `switcher.cpp` |
| Notification area icons and notifications | `tray.cpp` |
| The wallpaper | `wallpaper.cpp` |
| Which program opens a file, Open with, the links to Settings | `files.cpp` |
| The picture viewer | `viewer.cpp` |
| Making and logging on the user | `logon.cpp` |

Some time after the desktop first came, it has Windows' own `ngen.exe` compile the libraries that PowerShell, the management
console, Windows Forms and WPF load (`shell/native.cpp`), as Windows does after its setup. The images it is
installed from have native code of three libraries only, and .NET would compile the others at every start. The programs run in the
idle class, which the kernel makes a nice value of 15. `pntshell.exe native` does it at once.

It learns about other programs' windows as any shell does, through a shell hook. Start lists the
shortcuts of the Start menu's folders and leaves out those whose programs cannot run here yet
(`programs.cpp` has the list). Folder windows and the Control Panel are `explorer.exe`'s; it runs
beside the shell and not as the shell, because its taskbar is an app package.

## Sound

The audio library that Windows programs load, `pntaudio.dll`, is our own (`driver/audio`). It has WASAPI and
the wave functions; DirectSound, XAudio2, Media Foundation, DirectShow and MCI are Microsoft's and work
on top of them. Programs get it for `MMDevAPI.dll` and for `winmmbase.dll`, whose other functions it passes on to
Windows' own: winmm does not tell which endpoint a wave device is when the driver is not Windows'. A stream is a
ring in the session's memory. `pntsound` (`driver/sound`), an Android
program that the session's host starts when there is something to hear, mixes the rings into an AAudio
stream and fills the rings of those that record. A program's event for a stream is set as its buffers run
down, so nothing goes through system calls while it plays.

## Graphics

Direct3D, DXGI, Direct2D, DirectWrite and DirectComposition are Microsoft's DLLs. What they
need from the kernel is DXGK, the `D3DKMT*` calls (`win32k/dxgk.cpp`): adapters, contexts,
allocations, presents. Two adapters are listed.

- **WARP.** `d3d10warp.dll` draws on the processor, inside the program. The kernel gives it
  memory and shows its frames.
- **The GPU.** Windows' Direct3D runtime loads our display driver, which draws with Vulkan:

```text
program → d3d11.dll → pntd3d.dll ──ring and arenas──► pntgpu → Vulkan driver of the phone
          Microsoft   driver/umd     shared memory     driver/gpu, an Android program
```

  `pntgpu` is a program of its own because the phone's Vulkan driver needs Android's C library,
  which cannot live in a process laid out for Windows. The zygote starts one for each program
  that uses the GPU. The driver writes commands into a ring; vertices, constants and textures
  on their way are in Vulkan memory mapped in both. Shaders come as DXBC (shader models 4 and
  5) and are translated to SPIR-V once (`dxbc.cpp`). This translates a graphics language for
  the GPU, not processor instructions.

  The driver speaks the interface of WDDM 2.0, which gives programs fences: one device signals what it
  has drawn, and another, or the program, waits for it. New programs, browsers above all, pass textures
  from device to device that way (`dxgk_share.cpp`). It works inside one program, not between two.

**Direct3D 12** runs on WARP with display driver model 2: programs submit command lists to queues, wait
for fences in shared memory, and use the GPU's addresses, which for WARP are those of the process
(`dxgk_work.cpp`). The kernel keeps the order of submissions, waits and signals; WARP's threads draw.

**Direct3D 9** has a driver interface of its own, older than that of 10 and 11: `d3d9.cpp`, in the same `pntd3d.dll`. Windows' runtime turns lights and
materials into shaders, so the driver gets shaders (models 1.1 to 3.0) and states. `sm9.cpp` translates these shaders into those of Direct3D 10;
states that the GPU lacks, such as fog, the alpha test and texture stages, are parts of the shader, made for each set of them. From there on
the way is that of Direct3D 11. `POCKETNT_D3D9=warp` has WARP draw, which has that interface, too; it also stands in where there is no GPU, and for DirectDraw.

**OpenGL.** Windows' `opengl32.dll` draws 1.1 itself and loads a driver for the rest. Ours is `pntgl.dll` (`driver/glicd`), OpenGL 3.3
with the old parts, for each of the three processors. It draws with Direct3D 11, on whatever adapter that has:

- `glsl.cpp` translates a program's GLSL to HLSL, for all of its stages at once, and Windows' `d3dcompiler_47.dll` compiles that.
  What depends on the state while drawing, such as the size of points or the kind of the bound textures, makes variants of a shader.
- `draw.cpp` makes Direct3D's state objects and input layouts out of OpenGL's state, and buffers that Direct3D can take as they are used.
  Lines that are wide, points, and quads become triangles, by a geometry shader or by other indices.
- `old.cpp` has `glBegin`, the matrices, display lists, light and fog, as a shader that is made for the state.
- OpenGL counts rows from below. Everything is drawn upside down into textures, and turned on the way to the window.

The GPU adapter is there when `pntgpu` is next to the kernel and `pntd3d.dll` in System32;
otherwise programs get WARP. The app first runs `pntgpu --probe`, which opens the driver, looks for what
is needed and draws a picture into shared memory. If that fails, crashes or hangs, it starts Windows with
`POCKETNT_GPU=0`.

GPUs differ, and `pntgpu` makes up for it (`server.cpp`):

- **Memory** has to be the GPU's and the program's at once. There are four ways, and the first that works is taken: Vulkan exports it
  (PowerVR, Adreno); the same for a buffer that is not told of it (Xclipse); as a dma-buf; or Linux allocates it, from
  `/dev/dma_heap` or the older `/dev/ion`, and Vulkan imports it (Mali). Each is tried by writing on one side and reading on the other.
- **Vulkan 1.1** (`g_old`): render passes and framebuffers stand in for dynamic rendering, and all state is part of the pipelines.
- **What is missing** is done otherwise: buffers and images of zeros for null descriptors, copies for instance steps, two
  passes for blending with two sources, 32 bits of depth for 24, block formats are unpacked on upload, and pixel shaders leave out
  what is beyond a clip distance.

**Presenting.** There is no DWM. A frame is copied into the window's surface, for both the blt
and the flip model. Trees of DirectComposition visuals are drawn by the process that made them
into an overlay of its window (`dcomp.cpp`). This happens on a thread of its own, so that a present does not wait for it, and
  only what has changed goes to the screen. A visual can also belong to another process than the
window, as in Chromium, whose GPU process draws for the browser's windows.

`Windows.UI.Composition`, with which Office draws its pages, makes the same visuals and more: brushes with colours and pictures,
clips, and expressions that move one thing by another. What a program scrolls is an `InteractionTracker`, and the window manager
tells it where that is. `pntui.dll` (`driver/ui`) does so instead: programs get it for this one class, and it passes all else on to Windows' own.
Shadows, effects and animations by key frames are not drawn.

Known limits:

- There is no Direct3D 12 on the GPU, and none of 9: both draw on the processor.
- The GPU driver does not share textures between processes, has no pipeline statistics, counts
  stream output for stream 0 only, does not copy the stencil half of a depth buffer, and cannot
  read block formats back that the GPU lacks and that are unpacked on upload: BC6H and BC7 on PowerVR, also BC4 and BC5 on Xclipse,
  all of them on Mali, where BC1 is kept as ASTC.
- Where a driver does not count what is streamed out (Mali-G76), `DrawAuto` draws nothing.

## The Android app

`app/` is a small Java app built without Gradle (`scripts/build_apk.sh`). The kernel ships
as `lib/arm64-v8a/libpocketnt.so`, since an app may only execute files from its native
library directory; `libpntgpu.so` next to it is `pntgpu`. The app imports a root into its
private files, or makes one on the phone (below). `libpntsound.so` is `pntsound`. The APK also carries
`pntshell.exe`, `pntd3d.dll`, `pntaudio.dll`, `pntsxs.dll` and `pntui.dll` and replaces those in the root when they differ.

`Session` starts the kernel (`--session`) and lives as long as the app, kept alive by a foreground service.
`MainActivity` shows the desktop, `ProgramActivity` one program's window. Each connects to the host's socket on its
own, gets a frame buffer as shared memory with the rectangles that changed, and sends input (`Link`, `PanelView`).
The host draws the next picture into that memory only when `Link` has said that it copied the last one.
The desktop's connection also carries clipboard text, the list of windows, and requests to start programs.

**Setup.** `setup/` is `pntsetup`, an Android program that reads Windows images: UDF in ISO files, and WIM with
its compressions LZX and LZMS. It makes the same root as `scripts/make_rootfs.py`, with one thread for each
processor, and checks what it unpacks against the image's checksums.
In the app, `WindowsImage` knows the files on Microsoft's server with their sizes and SHA-256 sums, and downloads them;
`Setup` has the pages, and gives the checked file to `pntsetup`. A new root takes the old one's place only when it is
complete, and then the user's folders move over (`Kernel.replaceRoot`).

**Files.** With Android's permission the phone's storage is drive D:. Files that other apps open or share go to
`Downloads` in Windows, unless they are on D: already. *Open in Android* and *Share with Android* in Explorer's menu
hand a file to Android.

**Discs.** Opening an `.iso` starts `pntshell.exe mount`, which has the kernel mount it (`nt/disc.cpp`). The readers for UDF and ISO 9660 with
Joliet run only then: they make the tree of the disc beside the root, in `rootfs.disc`, with files of the right size that take no space, and note at each
file where on the disc its contents are. So names, sizes and lists are those of ordinary files. Reading reads from the image; a file that is mapped, as
programs are, is copied first, once. Drive E: is there for every process while a disc is in it, and refuses to be written to.

## On computers

The kernel is the same everywhere. What depends on the processor is behind `cpu.hpp`: `trap_arm64.cpp` and `enter_arm64.S`, `trap_x64.cpp` and
`enter_x64.S`. The windows are those of the desktop on the phone: the shell draws all of it into one picture in shared memory, and another program
shows that and sends back keys and the mouse.

**Linux.** `pocketnt` runs on it as on Android. `linux/desktop` is that other program, with SDL, and under the name `pntsound` the sound of a
session. Some of Windows' numbers for system calls on x64 are of calls that Linux shows no filter (`uretprobe`, `uprobe`): `ntdll.dll` gets others
for them. 32-bit programs run on an x64 processor itself, through Windows' own `wow64cpu.dll`; each of their threads gets a selector for FS
once, without which real processors refuse it whatever its base is. Before Windows hears of a GPU, `pntgpu` tries its driver in a process of its
own, since a driver that fails often takes the process along.

**Mac.** There is no Linux below, so PocketNT brings one, in a virtual machine of the Mac's own hypervisor. `macos/guest` is its only program
that is always there, `macos/host` the Mac's side, and vsock connects the two. `C:` is a disk in a file; the Mac's folders come through virtiofs. The
picture of the desktop, and the memory that Direct3D shares with `pntgpu`, are files in one such folder that both sides have mapped, so nothing is
copied: `pntgpu` runs on the Mac, outside of the machine, and draws with MoltenVK. Metal has neither geometry shaders nor stream output. The
vertex and the geometry shader become one vertex shader there that fetches its vertices itself, and a compute shader writes down
what is streamed out. When the Mac wakes up, the Linux is told what time it is.
