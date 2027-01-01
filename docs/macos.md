# On a Mac with an Apple chip

**Beta, since version 0.5.0.** There is one download, the app, and two ways to use it, with the same Windows:

- [The app](#the-app) shows the Windows desktop in a window.
- [The command](#the-command) runs `cmd.exe`, PowerShell and other console programs from the Mac's terminal. What programs print and their exit codes are
  passed on, so scripts can use them.

Both have sound, and the app draws with the Mac's GPU. The [download](https://github.com/everettjf/PocketNT/releases/latest) is
`PocketNT-VERSION-macos-arm64.zip`; [development.md](development.md) says how to build them.

PocketNT needs a Linux. On a Mac it brings one: 8 MB, in a small virtual machine that the first command starts in about a fifth of a second
and that turns itself off when nobody has used it for a minute. You need not install or set up anything else, and no password is asked for.

## What you need

- A Mac with an **Apple chip** and macOS 14 or newer. It has been tried on macOS 27 with an M6 only.
- About **16 GB of free space** while Windows is installed. The download is 6.4 GB of it, and is removed afterwards.
- A **license for Windows 11**.

The app contains no Windows. It gets it from Microsoft, whose license terms apply to it. Whether they allow what you have in mind
is for you to find out. In particular, **it is not settled whether they cover use in CI**, on computers that are not yours.

## The app

![The Windows desktop with File Explorer and Task Manager in a window on a Mac; the desktop around it is drawn](../site/static/images/mac.jpg)

Unpack the archive, move `PocketNT.app` to your programs and open it. The first time it asks for the language of Windows and whether you accept Microsoft's terms, then downloads and installs Windows.
A download that was interrupted goes on where it stopped. Windows is in `~/Library/Application Support/PocketNT/windows.img`.

- **Keys.** Command and Control are both Windows' Ctrl, so ⌘C and ⌘V copy and paste. Option is Alt. The right Command key is the Windows key.
  ⌘Q, ⌘H, ⌘M and ⌃⌘F stay the Mac's. The Mac's input methods work.
- **Clipboard.** Text goes both ways.
- **Sound.** Programs play through the Mac's speakers. The first one that records makes macOS ask whether PocketNT may use the microphone.
- **GPU.** Direct3D 10 and 11 and OpenGL 3.3 draw with it, through Metal. `POCKETNT_GPU=0` in the environment of the app has the processor draw instead.
- **Size.** The desktop follows the window. ⌃⌘F is for full screen.
- **Programs of the Mac's disk.** Open an `.exe`, `.msi`, `.bat` or `.cmd` with PocketNT in the Finder, or find it on drive `Z:`.
- **Quit.** ⌘Q shuts Windows down. Programs with something unsaved ask first, and Windows goes on if you cancel. *Turn Off at Once* asks nobody.
- **Update.** A newer app gives Windows its new drivers by itself.

If something goes wrong, attach `~/Library/Logs/PocketNT/kernel.log` to your [report](https://github.com/everettjf/PocketNT/issues/new/choose);
`kernel.last.log` is that of the start before, and `setup.log` that of an installation which failed. To remove everything, delete the app and the folder in `Application Support`.

## The command

It is inside the app. A link makes it short to call:

```bash
sudo mkdir -p /usr/local/bin
sudo ln -s /Applications/PocketNT.app/Contents/Resources/pocketnt/pocketnt /usr/local/bin/pocketnt
```

It uses the Windows that the app has installed, also while the app runs. The examples below say `./pocketnt`, as from the folder `/Applications/PocketNT.app/Contents/Resources/pocketnt`.
Without the app's window, as over SSH or in scripts, `./setup.sh` in that folder installs Windows. It asks whether you accept Microsoft's terms, downloads Windows, checks
every byte and unpacks what is needed into `windows.img`, the disk of the virtual machine. A download that was interrupted goes on where it stopped.

The download is notarized by Apple. What you build yourself is not notarized by Apple. That matters only after a browser has
downloaded it, on another Mac: macOS refuses it there.

| Option | |
| --- | --- |
| `--accept-license` | does not ask, for scripts. It says that you have a license and accept Microsoft's terms |
| `--language de` | Windows in another language; `./setup.sh --help` lists them |
| `--image FILE` | takes one of [these files](windows-image.md) that you have already |
| `--keep-image` | keeps the downloaded file |
| `--disk FILE` | puts Windows somewhere else; `pocketnt --disk FILE` or the variable `POCKETNT_DISK` says so later |

`windows.img` says that it has 256 GB, but takes only what is in it, about 6 GB at first. To remove everything, run `./pocketnt --stop`, and delete the app and the folder in `Application Support`.

### Run

```bash
./pocketnt cmd.exe /c ver
./pocketnt powershell.exe -NoProfile -Command "Get-Date"
./pocketnt cmd.exe
./pocketnt ~/build/test.exe --verbose
```

A program is a name in the folders of Windows' `PATH`, a path of Windows (`C:\Tools\a.exe`) or a file of the Mac. Options of `pocketnt` come before it,
all after it belongs to the program.

- **Files.** `/Users`, `/Volumes` and `/private` (with `/tmp`) are on drive `Z:`, under the same paths: `~/build` is `Z:\Users\me\build`. Files that
  Windows writes there are yours. `C:` is in `windows.img` and much faster with many small files: copying 22,000 of them took 83 seconds from the
  Mac's disk, and 15 within `C:`. Install games and large programs there. Programs start in `C:\Users\user`, not in the terminal's folder;
  `--cwd 'Z:\Users\me\build'` starts them elsewhere. macOS may ask whether your terminal may use a folder such as Documents.
- **Exit codes.** macOS has 8 bits for them, Windows 32. The lowest 8 are passed on; if those are 0 and the code is not, it becomes 1. So success and
  failure are never confused.
- **Ctrl+C** goes to every program at the terminal, as in Windows. A program that does not handle it ends with code 58, the lowest 8 bits of Windows'
  code for it.
- **Terminal.** Programs learn its size when they start, not when it changes.
- **Variables.** Programs get the environment of Windows, not that of the Mac. Set what they need in a command:
  `./pocketnt cmd.exe /c "set CI=1&& test.exe"`.
- **x64 and 32-bit programs** run through Windows' own translator, Prism.
- **Network.** Programs reach the internet and your network through the Mac. Servers that they start cannot be reached from the Mac.

Time zone, `/etc/hosts` and trusted certificate authorities are those of the Mac. Certificates that you added in Keychain Access are not among them.

### The virtual machine

All commands with the same disk share one, so terminals and scripts can use Windows at the same time.

| | |
| --- | --- |
| `./pocketnt --stop` | turns it off at once, with all that runs in it, the app's desktop too |
| `POCKETNT_IDLE` | how many seconds it waits for the next program (60); `0`: for ever |
| `POCKETNT_CPUS` | its processors (all of the Mac's) |
| `POCKETNT_MEMORY` | the most memory it takes, in GB (a quarter of the Mac's, from 2 to 8) |

The variables count when it starts. Memory that programs give back is the Mac's again a few seconds later, but not what the Linux keeps of files it
has read; all of it is when the machine turns itself off.

If the Mac loses power or the machine is killed, the disk is as after a power failure of a PC: files written in the last seconds may be missing.
Copy `windows.img` only after `./pocketnt --stop`; `cp -c` makes a copy that takes no room. You may want to leave it out of Time Machine, which
would store the whole file again after each change: `tmutil addexclusion windows.img`.

If it does not start, `pocketnt` shows its log. `--log 'k.log' -v` before the program's name writes what the kernel does. Attach both when you
[report a problem](https://github.com/everettjf/PocketNT/issues/new/choose), and name your Mac and its version of macOS.

### Update

Once a day the app asks GitHub whether there is a new PocketNT, and shows it. GitHub sees that request like a visit to its website; nothing about you or
the Mac is added to it. *PocketNT* → *Check Once a Day* turns it off, and *Check for a New Version…* asks at once. Put the new app in the place of the old one.

The new app gives Windows its new drivers when you open it. Who uses the command only runs `./setup.sh --update` instead.

## What does not work yet

- Direct3D 12 is drawn by the processor, as on phones, and so is all that the command's programs draw. Programs that need Vulkan do not run.
- Metal has no border colors of a program's own for textures, only black, white and transparent ones.
- That Windows stands still while the Mac sleeps, and has the right time afterwards, is tested by stopping all of it for a minute. How it
  is after a night with the lid closed has not been tried.
- Drivers, and what depends on them.
- Macs with an Intel processor, and those that are virtual machines themselves, as in most CI services.

The [roadmap](roadmap.md) has the limits that PocketNT has everywhere.

## What is in the archive from others

- `lib/linux` is Linux 6.12.121, under the GPL, version 2 (`licenses/linux.txt`). Its source is
  [that of kernel.org](https://cdn.kernel.org/pub/linux/kernel/v6.x/linux-6.12.121.tar.xz), unchanged; `licenses/linux.config` is its configuration,
  and `macos/build_linux.sh` in PocketNT's repository builds it.
- `lib/libkrun.dylib` is [libkrun](https://github.com/containers/libkrun) 2.0.0, which makes the virtual machine with the Mac's own hypervisor, and
  `lib/gvproxy` is [gvproxy](https://github.com/containers/gvisor-tap-vsock) 0.9.1, its network. Both are under the Apache license, version 2.
  gvproxy is unchanged; libkrun has the change in [`macos/libkrun.patch`](../macos/libkrun.patch).
- `lib/libMoltenVK.dylib` is [MoltenVK](https://github.com/KhronosGroup/MoltenVK), which has Metal do what is asked of Vulkan, under the Apache license,
  version 2 (`licenses/moltenvk.txt`).
