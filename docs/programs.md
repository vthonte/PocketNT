# Programs that work

What was tried with PocketNT, and how each program gets there. Nearly every program in the tables has a smoke test that runs on
a Pixel 10 Pro ([scripts/test_apps.sh](../scripts/test_apps.sh)): one with windows has to show them (*its window opens*) and stay without a
fault, one for the console has to do some work of its kind and print the right thing. That is a beginning, and no promise that
everything in a program works. [Tell us](https://github.com/everettjf/PocketNT/issues/new/choose) of what you tried, whether it works or not.

Last tested with PocketNT 0.2.6 and Windows 11 26H2, and those that need a newer version with that. The website has [the same list to search](https://pocketnt.com/software), made from the tables below.

On computers, which are in beta, there is no list of its own yet. Most of these programs were tried [on the Mac](macos.md), and fewer
[on Linux](linux.md).

## With one tap

**Get programs** in the menu installs the basics, Google Chrome, VLC, Notepad++ and 7-Zip, and as everyday tools Everything, which finds files
by their name, and from 0.5.7 on OpenSSH, whose `ssh`, `scp` and `sftp` then work in every Command Prompt. The app downloads each from its maker's own site and unpacks it inside Windows ([get.cmd](../app/res/raw/get.cmd)), so a 32-bit installer is no obstacle, and puts it on
the desktop and in Start. It is the newest version: Google has it always at the same address, and for the others the lists of
[Scoop](https://scoop.sh), a package manager for Windows, have the address of the maker's file for ARM64 and its SHA-256. Without them the app
takes the version it knows. Nothing installed this way updates itself: install it again for a newer one.

## With windows

| Program | Version | What to get |
| --- | --- | --- |
| [7-Zip](https://www.7-zip.org/) | 26.06 | the ARM64 installer |
| [Notepad++](https://notepad-plus-plus.org/) | 8.9.9.1 | the ARM64 zip |
| [PuTTY](https://www.chiark.greenend.org.uk/~sgtatham/putty/) | 0.85 | the ARM64 `putty.exe` or MSI |
| [WinMerge](https://winmerge.org/) | 2.16.60.2 | the ARM64 zip. The installer is an x86 program |
| [SumatraPDF](https://www.sumatrapdfreader.org/) | 3.6.1 | the ARM64 installer or zip |
| [VLC](https://www.videolan.org/) | 3.0.24 | the ARM64 7z, with 7-Zip. The installer is an x86 program |
| [Visual Studio Code](https://code.visualstudio.com/) | 1.151.1 | the ARM64 installer or zip. Its terminal, Git and an extension were tried |
| [Visual Studio 2026](https://visualstudio.microsoft.com/) Community | 18.13 | its installer, from 0.2.10 on, with *Desktop development with C++*, which takes about 11 GB. A new MFC program was built and started without debugging (Ctrl+F5). **The debugger does not work yet**, and we did not sign in |
| [Microsoft 365 Apps for enterprise](https://learn.microsoft.com/en-us/microsoft-365-apps/deploy/about-microsoft-365-apps) | 16.0.20729 | Word, Excel and PowerPoint open documents, **to look at them only**; see [below](#microsoft-office) |
| [Discord](https://discord.com/) | 1.0.67 | the ARM64 installer, from 0.2.10 on. We did not sign in, so voice and video are **not tried** |
| [Zed](https://zed.dev/) | 1.33.0 | the ARM64 installer. It draws with the GPU |
| [Anki](https://apps.ankiweb.net/) | 26.11 | the ARM64 MSI |
| [Prism Launcher](https://prismlauncher.org/) | 12.0.0 | the ARM64 installer. Its window opens. Minecraft needs an account and is **not tried** |
| [Paint.NET](https://www.getpaint.net/) | 5.2.1 | the portable ARM64 zip. Brings its own .NET |
| [HandBrake](https://handbrake.fr/) | 1.12.0 | the ARM64 zip. Needs [.NET 10](#net) |
| [Firefox](https://www.mozilla.org/firefox/) | 162.0.2 | the ARM64 installer. Before 0.2.5, with *Take out the program*; see [below](#installers). Windows' H.264 decoder does not run in it |
| [LibreOffice](https://www.libreoffice.org/) | 26.8.4 | the ARM64 MSI. Takes about 15 minutes to install. Its test makes a text, a sheet, slides and a drawing, saves them as OpenDocument, Microsoft Office and PDF files, and reads them again |
| [Bandizip](https://www.bandisoft.com/bandizip/) | December 2026 | the ARM64 installer is an x86 program: unpack it with 7-Zip and rename `Bandizip.a64.exe` to `Bandizip.exe` |
| [Everything](https://www.voidtools.com/) | 1.4.1.1032 | the ARM64 zip |
| [KeePassXC](https://keepassxc.org/) | 2.8.0 | the ARM64 zip |
| [DB Browser for SQLite](https://sqlitebrowser.org/) | 3.13.1 | the ARM64 zip |
| [gVim](https://www.vim.org/) | 9.2.1584 | the ARM64 zip. It asks at the first start whether to register itself |
| [mpv](https://mpv.io/) | 0.42.0 | the ARM64 build |
| [OpenTTD](https://www.openttd.org/) | 16.0 | the ARM64 zip |
| [SuperTuxKart](https://supertuxkart.net/) | 1.5 | the ARM64 zip, from 0.3.0 on. Races were driven, at more than 100 pictures a second in a window |
| [Luanti](https://www.luanti.org/) | 5.18.1 | the zip, from 0.3.0 on |
| [Teeworlds](https://www.teeworlds.com/) | 0.7.5 | the zip, from 0.3.0 on |
| [mGBA](https://mgba.io/) | 0.11.0 | the 64-bit archive, from 0.3.0 on. Tried with a small program of our own, not with a game |
| [DOSBox-X](https://dosbox-x.com/) | 2026.12.01 | the ARM64 zip. It asks for a folder first |
| [Godot](https://godotengine.org/) | 4.8 | the ARM64 zip. Its project manager was tried |
| [Blender](https://www.blender.org/) | 4.5.18 LTS | the ARM64 zip, from 0.6.0 on. Its scene can be seen and turned on the GPU, in the solid view and on a Pixel 10 Pro in the material preview. Rendering a picture was **not tried** |
| [OBS Studio](https://obsproject.com/) | 33.1.0 | the ARM64 zip, from 0.6.0 on. Its window opens. Recording was **not tried** |
| [PPSSPP](https://www.ppsspp.org/) | 2.0.2 | the ARM64 zip, from 0.6.0 on. Its menu opens. No game was tried |
| [Audacity](https://www.audacityteam.org/) | 4.0.2 | the ARM64 7z. Its window opens |
| [Zen](https://zen-browser.app/) | 1.28b | the ARM64 installer, as for Firefox: see [below](#installers) |
| [PicView](https://picview.org/) | 5.3.1 | the ARM64 zip. Its window opens, **but the picture stays gray** |
| [Google Chrome](https://www.google.com/chrome/) | the newest | *Get programs* in the menu, with one tap, or Chrome's own installer |
| [Helium](https://helium.computer/) | 0.23.4.1 | the ARM64 installer. Before 0.2.5, with *Take out the program*; see [below](#installers) |
| [Microsoft Edge](https://www.microsoft.com/edge) | 158 | comes with Windows. Its own PDF viewer **stays empty**: use SumatraPDF |

### Microsoft Office

Windows' licence service does not run in PocketNT. So Office installs, but documents open only in Microsoft's
[viewer mode](https://learn.microsoft.com/en-us/microsoft-365-apps/licensing-activation/overview-viewer-mode), to read and print. Only
Microsoft 365 Apps for enterprise has that mode, not Office Home, Family or 2024; the file below installs it. It needs about 10 GB of free space.

1. Get Microsoft's [Office Deployment Tool](https://www.microsoft.com/en-us/download/details.aspx?id=49117) and unpack it into a folder, such as `C:\Office`.
2. Save this there as `office.xml`:

   ```xml
   <Configuration>
     <Add OfficeClientEdition="64" Channel="Current">
       <Product ID="O365ProPlusRetail">
         <Language ID="en-us" />
         <ExcludeApp ID="Access" />
         <ExcludeApp ID="Groove" />
         <ExcludeApp ID="Lync" />
         <ExcludeApp ID="OneDrive" />
         <ExcludeApp ID="OneNote" />
         <ExcludeApp ID="Outlook" />
         <ExcludeApp ID="OutlookForWindows" />
         <ExcludeApp ID="Publisher" />
         <ExcludeApp ID="Teams" />
       </Product>
     </Add>
   </Configuration>
   ```

3. In the Command Prompt, `cd C:\Office` and `setup.exe /configure office.xml`. Leave PocketNT on the screen: Android cuts the network of an app that is not.
   After some 20 minutes it says that something went wrong, **error 30015-11**. That is the licence; the programs are there all the same. Close it.
4. Allow the viewer mode. Both lines are needed: without them, Word closes with an error.

   ```bat
   reg add HKLM\SOFTWARE\Microsoft\Office\ClickToRun\Configuration /v SharedComputerLicensing /t REG_SZ /d 1 /f
   reg add HKLM\SOFTWARE\Policies\Microsoft\Office\16.0\Common\Licensing /v ViewerMode /t REG_DWORD /d 1 /f
   ```

Who has an account leaves out the second line. Word then asks to sign in; what comes after that is **not tried**.

## For the console

| Program | What to get | Tested |
| --- | --- | --- |
| [Claude Code](https://code.claude.com/docs) | its installer for PowerShell, or npm | its screen draws and takes keys, up to the sign-in. What comes after needs an account and is **not tried** |
| [Codex](https://developers.openai.com/codex) | its installer for PowerShell, or npm | the same, up to the sign-in; the rest is **not tried**. PocketNT does not enforce the walls that its sandbox builds |
| [Grok Build](https://docs.x.ai/build/overview) | its installer for PowerShell | the same, up to the sign-in; the rest is **not tried** |
| [OpenCode](https://opencode.ai/) 2.6.7 | the ARM64 zip | its screen draws and takes text |
| [Git](https://git-scm.com/) 2.56.1.2 | MinGit, the ARM64 zip | a repository with a commit; a clone over HTTPS |
| [Node.js](https://nodejs.org/) 26.15.1 | the ARM64 zip | a web server that asks itself, a child process, `npm install` with its npm |
| [Python](https://www.python.org/) 3.15.3 | the embeddable ARM64 zip | SQLite, a child process |
| [PowerShell](https://github.com/PowerShell/PowerShell) 7.7.1 | the ARM64 zip | a parallel loop, JSON. Brings its own .NET |
| [Neovim](https://neovim.io/) 0.13.0 | the ARM64 MSI | edits a file with a command and with Lua. Needs [`vcruntime140.dll`](#visual-c-libraries) |
| [OpenJDK](https://openjdk.org/) 25 | the ARM64 zip | starts a program, sees the processor's caches, opens and closes a window |
| [Edit](https://github.com/microsoft/edit) 2.1.0 | the ARM64 zip | its version |
| [ImageMagick](https://imagemagick.org/) 7.1.2-39 | the portable ARM64 7z, with 7-Zip | makes and reads a picture. Needs [`vcomp140.dll`](#visual-c-libraries) |
| [7-Zip](https://www.7-zip.org/) 26.06 | the ARM64 installer | packs and unpacks |

## For x64

Programs for Intel and AMD processors run since 0.2.0, with Prism, the translator that Windows 11 for Arm brings. Take the ARM64
version where there is one: it starts faster and needs less memory.

| Program | What to get | Tried |
| --- | --- | --- |
| [LibreOffice](https://www.libreoffice.org/) 26.8.4 | the x64 MSI. Takes about 17 minutes to install | the same test as for ARM64: texts, sheets, slides, drawings |
| [Blender](https://www.blender.org/) 3.6.23 LTS | the x64 zip, from 0.5.7 on | opens on the GPU of a Pixel 10 Pro; its scene can be turned and changed. Rendering a picture was **not tried**. Newer versions want OpenGL 4.3 or Vulkan, which are not there yet ([#713](https://github.com/everettjf/PocketNT/issues/713)) |
| [Audacity](https://www.audacityteam.org/) 4.0.2 | the x64 zip | opens and plays a sound file |
| [Obsidian](https://obsidian.md/) 1.16.2 | the installer, with 7-Zip: `app-64.7z` inside it | opens a vault, notes and the graph |
| [qBittorrent](https://www.qbittorrent.org/) 5.3.2 | the x64 installer, with 7-Zip | its window opens |
| [XnView MP](https://www.xnview.com/en/xnviewmp/) 1.12.4 | the x64 zip | its window opens |
| [MPC-HC](https://github.com/clsid2/mpc-hc) 2.8.7 | the x64 zip | its window opens |
| [FFmpeg](https://ffmpeg.org/) 9.1 | an x64 zip | encodes and decodes H.264 |
| [Notepad++](https://notepad-plus-plus.org/) 8.9.9.1 | the x64 zip | its window opens |
| [7-Zip](https://www.7-zip.org/) 26.06 | the x64 MSI | its window opens; the benchmark reaches 80 % of the ARM64 version |
| [PuTTY](https://www.chiark.greenend.org.uk/~sgtatham/putty/) 0.85 | the x64 `putty.exe` | its window opens |
| [Node.js](https://nodejs.org/) 26.15.1 | the x64 zip | a script |
| [Python](https://www.python.org/) 3.15.3 | the x64 zip | a script |
| [PowerShell](https://github.com/PowerShell/PowerShell) 7.7.1 | the x64 zip | a script |
| [Git](https://git-scm.com/) 2.56.1.2 | MinGit, the x64 zip | a commit |
| [Chocolate Doom](https://www.chocolate-doom.org/) 3.1.1 | the win64 zip, and a game such as [Freedoom](https://freedoom.github.io/) | plays, with sound |
| [RetroArch](https://www.retroarch.com/) 1.22.2 | the x64 7z | its menu opens |
| [ScummVM](https://www.scummvm.org/) 2026.4.0 | the x64 zip | its window opens |
| [Snes9x](https://www.snes9x.com/) 1.63 | the x64 zip | its window opens. **No sound**: it wants XAudio2 |
| [Daggerfall Unity](https://www.dfworkshop.net/) | the x64 zip | reaches its menu, drawn by the GPU |
| [MoreLogin](https://www.morelogin.com/) 2.77.0 | its installer, with 7-Zip | its window opens. We did not log in, so what comes after is **not tried** |
| [Steam](https://store.steampowered.com/about/) | its installer | installs, updates itself and shows its sign-in. We did not sign in, so games are **not tried** |
| [Discord](https://discord.com/) 1.0.9275 | its installer | installs and shows its sign-in, since 0.2.10. We did not sign in. The ARM64 one is the better choice |
| [LINE](https://line.me/) 26.7 | its installer | installs, and shows its sign-in with the QR code, since 0.2.7. We did not sign in, so what comes after is **not tried** |
| [Visual C++ libraries](https://learn.microsoft.com/cpp/windows/latest-supported-vc-redist) | Microsoft's `vc_redist.x64.exe` | installs |
| [Laragon](https://laragon.org/) 8.11.0 | the portable zip | its window and menu, since 0.2.11. Apache with PHP starts and shows its page in Edge. MySQL was **not tried** |
| [MetaTrader 5](https://www.metatrader5.com/) | its installer | installs; charts and lists, with scroll bars since 0.2.11. We did not sign in; a user did, and orders on a demo account work ([#1033](https://github.com/everettjf/PocketNT/issues/1033)) |
| [PotPlayer](https://potplayer.daum.net/) | the 64-bit installer | plays video in the right colours, since 0.2.11 |
| [ShareX](https://getsharex.com/) 22.5.0 | the portable x64 zip | captures a region of the screen, since 0.2.11 |
| [WinRust](https://github.com/HuhDept/WinRust) 0.9.0 | its installer | a desktop of its own: taskbar, Start and file manager work. Its file search **does not get installed**: it needs the Task Scheduler |

## For x86 (32-bit)

32-bit programs run since 0.2.5, with Prism too, and so do their installers. A Windows installed by an earlier version gets the
32-bit part of Windows when PocketNT is updated.

| Program | What to get | Tried |
| --- | --- | --- |
| [Firefox](https://www.firefox.com/) 162.0.2 | the 32-bit installer | installs, and opens a web page |
| [7-Zip](https://www.7-zip.org/) 26.06 | the x86 installer | installs, and its window opens |
| [Notepad++](https://notepad-plus-plus.org/) 8.9.9.1 | the x86 installer | installs, and its window opens |
| [WinMerge](https://winmerge.org/) 2.16.60.2 | the x86 installer | installs, and its window opens |
| [VLC](https://www.videolan.org/) 3.0.24 | the win32 installer | installs, and its window opens |
| [SumatraPDF](https://www.sumatrapdfreader.org/) 3.6.1 | the 32-bit installer | installs, and its window opens |
| [PuTTY](https://www.chiark.greenend.org.uk/~sgtatham/putty/) 0.85 | the 32-bit `putty.exe` | its window opens |
| [MPC-HC](https://github.com/clsid2/mpc-hc) 2.8.7 | the x86 zip | its window opens |
| [Python](https://www.python.org/) 3.15.3 | the win32 zip | a script |
| [Visual C++ libraries](https://learn.microsoft.com/cpp/windows/latest-supported-vc-redist) | Microsoft's `vc_redist.x86.exe` | installs |
| [Visual C++ 2005 and 2008 libraries](https://learn.microsoft.com/cpp/windows/latest-supported-vc-redist) | the MSIs in Microsoft's `vcredist_x86.exe` | install, and programs find their DLLs; 2005 takes minutes |
| [ZeroTier One](https://www.zerotier.com/download/) | its MSI | installs, **but its network** needs a driver and cannot work |

## Reported by users

We have not tried these ourselves: people who use PocketNT told us of them, on GitHub or Discord.

| Program | For | What was reported |
| --- | --- | --- |
| [PPSSPP](https://www.ppsspp.org/) | ARM64 | plays with Direct3D 11 at several times the speed of the console, on an Adreno 610 ([#91](https://github.com/everettjf/PocketNT/issues/91)). Vulkan **does not work**; OpenGL was not tried again since 0.3.0 |
| [CPU-Z](https://www.cpuid.com/softwares/cpu-z.html) | ARM64 | opens and runs its benchmark, **but opens slowly** ([#49](https://github.com/everettjf/PocketNT/issues/49)) |
| [Telegram Desktop](https://desktop.telegram.org/) | ARM64, x64, x86 | installs and starts, up to the login, by the author of the fix ([#306](https://github.com/everettjf/PocketNT/pull/306)) |
| [AB Download Manager](https://abdownloadmanager.com/) | not said | downloads files |

More programs and games are next. [Tell us](https://github.com/everettjf/PocketNT/issues/new/choose) of those you tried.

## What to know

### Installers

The installer of a 64-bit program is often a 32-bit program (x86). Since 0.2.5 these run as on a PC. If one does not get to its end, look for:

- an **MSI**, such as LibreOffice's, Neovim's and PuTTY's: open it as usual;
- a **zip or 7z**, often called *portable*: unpack it into `C:\Program Files`, with the folder windows or 7-Zip.

7-Zip also opens many installers. A program that was unpacked has no entry in Start: use *Show more options* → *Send to* →
*Desktop (create shortcut)* on its `.exe`.

As long as the 32-bit part of Windows is not there, PocketNT offers *Take out the program* instead: it unpacks the 64-bit program in the
installer and puts it into Start. That is tested with Firefox, Helium and Notepad++. It cannot take programs out of installers made with
Inno Setup, such as Telegram's, and says so.

### .NET

A program for .NET that does not bring it asks for it. Microsoft's installers are x86 programs, the zip files are not: get the
*Binaries* for *Arm64* of the .NET Desktop Runtime **and** of the .NET Runtime from
[Microsoft](https://dotnet.microsoft.com/download/dotnet), and unpack both into `C:\Program Files\dotnet`. .NET Framework 4.8 comes with
Windows.

A program that brings Harmony 2.4.2 (`0Harmony.dll`) ends at its start with *The runtime's Abi field is not set*: that version does not know the .NET Framework of ARM64,
so the same can happen on any Windows PC with ARM. Harmony 2.4.3 does. A user got iikoOffice to its sign-in with a **copy** of its folder in which only this file was
replaced by the one from [Lib.Harmony 2.4.3](https://www.nuget.org/packages/Lib.Harmony/2.4.3) ([#1041](https://github.com/everettjf/PocketNT/issues/1041)). The better way is an update from the program's maker.

### Visual C++ libraries

The installer of Microsoft's Visual C++ libraries for ARM64 is an x86 program too. Most programs bring the files, and
**LibreOffice's MSI installs them for all programs**. Otherwise copy `vcruntime140.dll` from Python's zip to the folder of the program that asks
for it.

ImageMagick also needs a current `vcomp140.dll`: 14.44 works, with the 14.16 that comes with WinMerge it hangs or crashes. A PC with Windows on Arm and
these libraries has it in `C:\Windows\System32`.

## Do not work

| Program | Why |
| --- | --- |
| [Smooth](https://github.com/fursonek/smooth) 0.6.0 | starts, but draws wrongly: it is made with parts of Windows.UI.Composition that come [later](roadmap.md) |
| Programs that need OpenGL 4 | PocketNT has OpenGL up to 3.3 |
| [PuwBar](https://github.com/erikpuw/puwbar) 1.0.35 | installs, but has nothing to change: it works inside Windows' own taskbar, and PocketNT has [one of its own](use.md#start-and-the-taskbar) |
| Settings, the Store and other packaged apps | need Windows' package platform and XAML, which come [later](roadmap.md#later) |
| Remote Desktop Connection | it asks for the password in a window made with XAML |
| Programs with a driver, such as virtual machines and some VPNs | drivers run in Windows' kernel, and there is none. An installer can add a signed one to Windows' store, but one that also starts it stops there |
