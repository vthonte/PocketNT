# On a computer with Linux

**Beta, since version 0.5.0.** PocketNT runs programs of Windows on an ordinary Linux, on ARM64 and on x64, without a virtual machine and without root.
There are two ways to use it, and both can use the same Windows:

- [The desktop](#the-desktop) shows Windows in a window, with sound and the GPU.
- [The command](#the-command) runs `cmd.exe`, PowerShell and other console programs in the terminal. What programs print and their exit codes are
  passed on, so scripts can use them.

It is the kernel of the Android app. The archives, `PocketNT-VERSION-linux-x64.tar.gz` for PCs with Intel or AMD and `PocketNT-VERSION-linux-arm64.tar.gz` for ARM, are among the
[downloads](https://github.com/everettjf/PocketNT/releases/latest); [development.md](development.md) says how to build them.

## What you need

- A computer with an **ARM64 or x64 processor** and Linux with **memory pages of 4 KB**. `getconf PAGESIZE` has to say `4096`. Some systems for
  ARM64 use 16 or 64 KB; Windows cannot run there.
- On x64, 32-bit programs are faster with `fsgsbase` in `/proc/cpuinfo` (Linux 5.9 or newer). Without it they need a Linux with `modify_ldt`.
  It has been tried on Ubuntu 24.04 only.
- For the desktop, glibc 2.35 or newer (Ubuntu 22.04, Debian 12, Fedora 36), and X11 or Wayland.
- For the GPU, a **Vulkan driver** of the system, as Mesa and NVIDIA have them. Without one the processor draws.
- About **14 GB of free space** while Windows is installed. The download is 6.4 GB of it, and is removed afterwards.
- `curl`, `awk`, `tar` and `sha256sum`, which most systems have.
- A **license for Windows 11**.

The archive contains no Windows. The script gets it from Microsoft, whose license terms apply to it. Whether they allow what you have in mind
is for you to find out. In particular, **it is not settled whether they cover use in CI**, on computers that are not yours.

For a Mac there is [an archive of its own](macos.md). The one for ARM64 also runs in a Linux container or virtual machine on a Mac with an Apple chip. Windows' code reads the processor's cycle counter, at which some
virtual machines there end as a whole, with all that runs in them. PocketNT replaces that instruction in every program and DLL it loads, but not in
code that a program makes or unpacks while it runs. None of what was tried does that.

## The desktop

![The Windows desktop with File Explorer in a window on Ubuntu](../site/static/images/linux.jpg)

Unpack the archive and start `pocketnt-desktop`. The first time it asks for the language of Windows and whether you accept Microsoft's terms, then
downloads and installs Windows with Microsoft Edge.

```bash
./pocketnt-desktop
./pocketnt-desktop setup.exe       # opens a program or a document in it
./pocketnt-desktop --menu          # adds PocketNT to the menu of your desktop; --no-menu removes it
```

- **Size.** The desktop follows the window. Ctrl+Alt+Enter is for full screen, and back; so is *Full screen* in the menu of PocketNT's icon in the system's tray.
- **Clipboard.** Text goes both ways. Input methods work.
- **Sound** goes through PipeWire, PulseAudio or ALSA, and programs can record.
- **GPU.** Direct3D 10 and 11, OpenGL 3.3 and Vulkan draw with it. The driver is tried first; if it fails, the processor draws. `POCKETNT_GPU=0` in the
  environment has the processor draw anyway, and `POCKETNT_GPU=NAME` takes the GPU whose name has that in it, on a computer with two.
- **Closing the window** shuts Windows down. Programs with something unsaved ask first.

If something goes wrong, attach `~/.local/state/pocketnt/kernel.log` to your [report](https://github.com/everettjf/PocketNT/issues/new/choose).

## The command

```bash
tar -xzf PocketNT-*-linux-arm64.tar.gz
cd PocketNT-linux-arm64
./setup.sh
```

It says what the computer lacks, asks whether you accept Microsoft's terms, downloads Windows, checks every byte and unpacks what is needed into
`rootfs`. A download that was interrupted goes on where it stopped.

| Option | |
| --- | --- |
| `--accept-license` | does not ask, for scripts. It says that you have a license and accept Microsoft's terms |
| `--language de` | Windows in another language; `./setup.sh --help` lists them |
| `--image FILE` | takes one of [these files](windows-image.md) that you have already |
| `--keep-image` | keeps the downloaded file |
| `--edge` | installs Microsoft Edge, too: 750 MB more |
| `--root DIR` | puts Windows somewhere else; `pocketnt --root DIR` or the variable `POCKETNT_ROOT` says so later |

To remove everything, delete the directory. Only the desktop writes elsewhere: its log, and the entry of `--menu`.

### Run

```bash
./pocketnt cmd.exe /c ver
./pocketnt powershell.exe -NoProfile -Command "Get-Date"
./pocketnt cmd.exe
./pocketnt /home/me/build/test.exe --verbose
```

A program is a name in the folders of Windows' `PATH`, a path of Windows (`C:\Tools\a.exe`) or a file of Linux. Options of `pocketnt` come before it, all after
it belongs to the program. The first start takes longer, since Windows creates its accounts then.

- **Files.** `C:` is `rootfs`, and `Z:` is `/`, the whole Linux. Programs start in `C:\Users\user`; `--cwd 'Z:\home\me\build'` starts them elsewhere,
  and `--drive D=/home/me` makes a drive of a folder.
- **Exit codes.** Linux has 8 bits for them, Windows 32. The lowest 8 are passed on; if those are 0 and the code is not, it becomes 1. So success and
  failure are never confused.
- **Ctrl+C** goes to every program at the terminal, as in Windows: `ping.exe` prints its statistics and ends, `cmd.exe` stays. A program that does
  not handle it ends with code 58, the lowest 8 bits of Windows' code for it.
- **Variables.** Programs get the environment of Windows, not that of Linux. Set what they need in a command:
  `./pocketnt cmd.exe /c "set CI=1&& test.exe"`.
- **Other processors' programs.** On ARM64, x64 and 32-bit programs run through Windows' own translator, Prism. On x64, 32-bit programs run on the
  processor itself, and programs for ARM64 do not run.
- **Screen.** Without `pocketnt-desktop` there is a desktop that nobody sees. `screen.bmp` beside `rootfs` has its picture, which helps with a program that waits in a message box.
- **Log.** `--log k.log -v` writes what the kernel does. Attach it when you
  [report a problem](https://github.com/everettjf/PocketNT/issues/new/choose), and name your distribution and processor.

Time zone, name servers, `/etc/hosts` and trusted certificate authorities are those of the computer.

### Update

Once a day the program with the window asks GitHub whether there is a new PocketNT, and shows it. GitHub sees that request like a visit to its website;
nothing about you or the computer is added to it. `./pocketnt-desktop --no-updates` turns it off. The command never asks.

Unpack the new archive over the old one, then give Windows the new drivers:

```bash
./setup.sh --update
```

## Where the system has to allow something

Nothing of this needs a change on an ordinary Debian, Ubuntu or Fedora.

- `kernel.yama.ptrace_scope` may be 0 or 1. With 2 or 3, processes cannot work together as those of Windows do, and `pocketnt` says so. Only an
  administrator can change it: `sudo sysctl kernel.yama.ptrace_scope=1`.
- A program that lowers its priority and raises it again stays low, unless the user may do that (`ulimit -e`, set in `/etc/security/limits.conf`).
- `ping.exe` prints "No resources." where users may not send pings. An administrator can allow it:
  `sudo sysctl net.ipv4.ping_group_range="0 2147483647"`.

## What does not work yet

- Direct3D 12 is drawn by the processor, as on phones.
- Drivers, and what depends on them.
- **The GPU has been tried with Mesa's software driver only**, and not with one of AMD, Intel or NVIDIA. [Tell us](https://github.com/everettjf/PocketNT/issues/new/choose) how yours does.

The [roadmap](roadmap.md) has the limits that PocketNT has everywhere.
