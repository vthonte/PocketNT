# Roadmap

The aim: run real Windows software on Android, more of it with each version, and run it well. Computers with Linux and Macs come second, with
the same kernel; they are in beta.

Two decisions stand:

- **No translator of our own.** ARM64 programs run natively. x64 programs run with Prism, the translator that Windows 11 for Arm
  brings, since so many asked for them, and from 0.2.5 on 32-bit programs (x86) too.
- **English first.** PocketNT, its documentation and its tests are to work with an English Windows before any other.
  Chinese stays supported, and other languages of Windows follow. The app itself speaks 25.

## 0.1.0 (done)

The first public version. A phone is all it takes to get to a Windows desktop and run programs.

| Area | What there is |
| --- | --- |
| Kernel | Loader, memory, files, registry, processes, local RPC, COM, services, sockets, a user account that logs on |
| Desktop | Icons, folder windows, the Recycle Bin; PocketNT's own Start menu, taskbar and window switcher |
| Graphics | Direct3D 11 on the phone's GPU, Direct2D, DirectWrite; Direct3D 9 and 12 on the processor |
| Frameworks | .NET Framework, PowerShell, MSI installers, sound, Microsoft Edge |
| Phone | Setup that downloads Windows, touch and keyboard, programs as Android windows, the phone's files as a drive |
| Languages | Windows in 19 languages, the app in 25. All tests pass with English, Chinese, Japanese, German and Arabic |

## 0.1.1 (done)

A report from somebody else's phone says enough to fix the problem, and can be made with nothing but the phone.

- The app shows a report to copy or share: phone, GPU and driver, Android version, how Windows started, the log, without the
  names of the user's files.
- When Windows or the desktop does not start, the app says why.
- Where a GPU or its driver does not fit, the processor draws instead, without a setting to find.
- The app tells of new versions.
- A weekly check that Microsoft still offers the Windows images the app downloads.

## 0.1.2 (done)

Everybody can install the app, or is told why Windows cannot run; and the tests see what users see.

- On Android before 12 the app says what it needs, instead of Android's "problem parsing the package".
- Tests of the app itself on the device, and of Edge, which has to stay open.
- A second Android to test on: an emulator with Android 15, where the processor draws.

## 0.1.3 (done)

The current Windows, more programs, sharp text, and less waiting.

- The app installs the Windows that Microsoft offers now, 26H2, and only that is tested.
  A 24H2 that is installed goes on working.
- [A list of programs](programs.md) with 19 native ARM64 ones to begin with, each with a smoke test on the device. Among them
  are an Electron program, current .NET, and a browser that is not Windows' own.
- Programs draw at the DPI of the screen, instead of a scaled picture of 96 DPI, wherever the GPU can be used.
- The keyboard comes by itself in programs that draw their own caret, such as Edge.
- PowerShell starts within 2 seconds on the Pixel, instead of 9: the shell has Windows compile .NET's libraries once.
- Less power when nothing happens, and Edge does not stay in memory after its last window closed.
- Android 12 works, also with the older Linux many phones have there. The build looks for calls Android 12 lacks, and an
  emulator with Android 12 is the third Android to test on.

## 0.1.4 (done)

The GPU of more phones.

- Direct3D 11 draws on Adreno, Samsung's Xclipse and Mali, and where the driver has only Vulkan 1.1. Users wrote and tried much of it.
- One phone stands in for the others in a test of its own; what their drivers do shows only on them.
- Where a GPU draws something wrong, the user can do without it.

## 0.1.5 (done)

- Processors of ARMv8.0: the kernel does the work of the atomic instructions they lack.
- Full storage no longer damages the registry.
- What users wrote: Chrome and video, Direct3D 11.1, text in Qt programs, gestures with three and four fingers, better reports.

## 0.1.6 (done)

- The log is a file that users attach to an issue. It has the last three starts of Windows.
- GitHub runs the guest tests for every pull request.

## 0.1.7 (done)

- Windows keeps the user's own folder when a program loads the profile, and gets it back where it had lost it.
- Transparent windows are put together faster.

## 0.1.8 (done)

- Android ends Windows less often: services share processes, so that there are fewer than Android's limit.
- Windows' message for programs that are not for ARM64 has its text.
- Sockets, jobs, processes and window classes answer more of what programs ask.

## 0.1.9 (done)

- Files, pictures and web pages open; a picture viewer; the screen stays on while a video plays.
- Windows' scale can be set, and pixels are sharp.
- Edge and RPCSS no longer end when many threads start, or programs end, at the same time.
- Programs for Intel and AMD get a clear message.

## 0.2.0 (done)

- **x64 programs run**, with Windows' own translator: windows, Direct3D on the GPU, sound, threads, exceptions, .NET, JIT compilers.
  All tests that have a program of their own pass with it built for x64 too.
- Twenty more programs tried, ten for each processor, and what they needed added. LibreOffice has a test of what it does, in both
  versions: texts, sheets, slides and drawings, made, saved and read again.

## 0.2.1 (done)

- Windows stays open: with a video in Edge there are 20 processes instead of 29, and .NET's libraries are compiled only while there is room.
- What users wrote: a virtual mouse, programs with one tap, Start among Android's apps, pictures in the clipboard, programs out of 32-bit
  installers, an upright desktop, Arabic, Spanish, and less memory.
- Hardware keyboards and trackpads, icons that stay where they are put, and PDF files in Edge.

## 0.2.2 (done)

- Updates in the app: what is new is shown, and one button downloads the new version and opens Android's installer.
- Programs are taken out of more installers, such as Firefox's and Helium's.
- The buttons of the virtual mouse fold and move; a mouse or trackpad can be kept for Windows only; the desktop can keep clear of the camera.
- The app says which GPU draws. System Properties opens.

## 0.2.3 (done)

- Faster on processors without ARMv8.1's atomic instructions, such as the Snapdragon 680 and 685 ([#154](https://github.com/everettjf/PocketNT/issues/154)).
- Edge without black borders ([#43](https://github.com/everettjf/PocketNT/issues/43)); Services stays open; one desktop only, always below the windows.
- MSI installers accept their directory ([#189](https://github.com/everettjf/PocketNT/issues/189)); icons in Start are transparent where they should be.
- The virtual mouse's buttons fold more easily and can be hidden.
- White pages of Edge on phones with a Mali GPU ([#148](https://github.com/everettjf/PocketNT/issues/148), [#182](https://github.com/everettjf/PocketNT/issues/182)): an attempt, not tried on such a phone yet.

Still open, and in need of their users' help: Edge's end right after the start on some phones ([#184](https://github.com/everettjf/PocketNT/issues/184)), the memory of the
Adreno 619 ([#108](https://github.com/everettjf/PocketNT/issues/108)), Huawei's tablets ([#111](https://github.com/everettjf/PocketNT/issues/111), [#146](https://github.com/everettjf/PocketNT/issues/146)).

## 0.2.5: 32-bit programs, and more of everything (done)

There is no 0.2.4: the app's languages are part of this version.

- **32-bit programs** ([#151](https://github.com/everettjf/PocketNT/issues/151), [#177](https://github.com/everettjf/PocketNT/issues/177)) with Windows' own translator, and their
  installers. Windows' 32-bit part is installed with Windows; a Windows that is there already gets it after the update. Direct3D and sound have drivers for x86.
- Programs that look after Windows: they start others without an administrator's rights, read a drive as a volume, and are told of the volume, the battery, the scale
  and the network. A first replacement of the taskbar, WinRust, runs.
- Programs with web pages in them (WebView2), such as Roblox Studio's login.
- Task Manager shows the use of the processor ([#13](https://github.com/everettjf/PocketNT/issues/13)). Its page for the GPU is still to do.
- Disc images (ISO). USB drives for CD and DVD ([#124](https://github.com/everettjf/PocketNT/issues/124), [#125](https://github.com/everettjf/PocketNT/pull/125)) need somebody who has one to test it.
- The app in 25 languages ([#130](https://github.com/everettjf/PocketNT/issues/130)), and on Android 10 and 11, which we could not try.

## 0.2.6: What users reported, and Windows in more languages (done)

- **Windows in 19 languages** ([#130](https://github.com/everettjf/PocketNT/issues/130), [#204](https://github.com/everettjf/PocketNT/issues/204)), each with its keyboard layout, and Arabic with windows from right to left. All tests pass with English, Chinese,
  Japanese, German and Arabic; the others had a short check. For Indonesian, Vietnamese, Hindi, Bengali, Malay and Filipino, Microsoft has no such image; they keep the
  English one.
- **Installers and .NET**: .NET 10's SDK, .NET Framework for x64, signed files, a serial number for the disk, *Add* for the 32-bit part in every window.
- **Programming on the phone**: Claude Code, Codex, Grok Build, OpenCode and Visual Studio Code, tested up to the sign-in.
- **Pictures and windows**: a simpler way to draw for older Mali drivers, the usual smaller sizes of the screen, a lower resolution, the X of programs with a frame of
  their own.
- Steam's client up to its sign-in, Anki on the GPU, Prism Launcher, Telegram and MetaTrader 5.
- Windows' files in Android's file manager, and a [first benchmark](development.md#how-fast-it-is).

## 0.2.7: More phones, and easier to use (done)

- **When Android ends Windows**, the app says why and leads to the settings that help on this phone ([#6](https://github.com/everettjf/PocketNT/issues/6), [#94](https://github.com/everettjf/PocketNT/issues/94), [#99](https://github.com/everettjf/PocketNT/issues/99), [#343](https://github.com/everettjf/PocketNT/issues/343)).
- **Tablets where something of the system is at an address that PocketNT needs** ([#259](https://github.com/everettjf/PocketNT/issues/259), [#340](https://github.com/everettjf/PocketNT/issues/340)): it looks for another one. We have no such tablet and wait for word
  from its users.
- **Google Play Protect**: the app no longer asks to install others, and the documentation says what to do about the warning. Only Google can take it back.
- **On a phone's screen**: a clearer menu and the newest versions in *Get programs* ([#356](https://github.com/everettjf/PocketNT/pull/356)), keys above the keyboard ([#357](https://github.com/everettjf/PocketNT/issues/357)), scrolling without zooming ([#358](https://github.com/everettjf/PocketNT/issues/358)), the wheel's
  direction ([#348](https://github.com/everettjf/PocketNT/issues/348)), windows that fit, a dark theme for programs ([#277](https://github.com/everettjf/PocketNT/issues/277)), and *Free up space* ([#320](https://github.com/everettjf/PocketNT/issues/320)).
- **The phone's processor and GPU by their names** ([#335](https://github.com/everettjf/PocketNT/pull/335)).
- **Faster starts** where much is installed, **LINE** up to its sign-in ([#252](https://github.com/everettjf/PocketNT/issues/252)), and the title bars of 32-bit programs.

## 0.2.8: Bad connections (done)

- The download of Windows says what is wrong with the connection, and tries again by itself for longer. One icon among Android's apps instead of two.

## 0.2.9: Many fixes (done)

What users reported since 0.2.5; the [changelog](https://github.com/everettjf/PocketNT/blob/main/CHANGELOG.md) has all of it.

- **The desktop**: Start is quick, has what is new, and puts programs on the desktop. Maximized windows fill the screen, and nothing flickers while a window's size changes. Landscape, portrait, or as the phone is held.
- **Touch, mouse and keys**: the wheel goes by lines, a finger draws at once in paint programs, and there are single keys for games.
- **Windows stays open, and its setup finishes**: a large leak of memory is gone, and Setup says at which step it stopped and why.
- **Programs**: ONLYOFFICE and ShareX run, and games are told of enough video memory.
- **The GPU of more phones**: Android's own buffers as a fifth way to share memory, and the Adreno 610 with newer drivers. Only users with such phones can confirm these.

## 0.2.10: What 0.2.9 left over (done)

A smaller version with fixes, before the work on games; the [changelog](https://github.com/everettjf/PocketNT/blob/main/CHANGELOG.md) has all of it.

- **Programs**: Visual Studio 2026 with C++ and MFC, up to a program that was built and started in it. Discord up to its sign-in, .NET programs that prefer 32-bit, and old programs with controls of their own such as Dev-C++.
- **Installers that hung**, and letters that were missing in Direct2D.
- **A start on Linux 3.18** ([#287](https://github.com/everettjf/PocketNT/issues/287)). Only users with such phones can confirm it.
- **The app**: a new version stays in the menu, reports have a better title, and there is a page about PocketNT.

## 0.2.11: Programs that stop (done)

A larger version of fixes from reports, before the work on games; the [changelog](https://github.com/everettjf/PocketNT/blob/main/CHANGELOG.md) has all of it.

- **x64 and 32-bit programs that ended at random** when several of their threads wrote beside translated code at the same moment ([#416](https://github.com/everettjf/PocketNT/issues/416)). The logs of OBS ([#352](https://github.com/everettjf/PocketNT/issues/352)), ShareX ([#367](https://github.com/everettjf/PocketNT/issues/367)),
  a game with Unreal Engine 4 ([#404](https://github.com/everettjf/PocketNT/issues/404)) and of [#414](https://github.com/everettjf/PocketNT/issues/414) show the same fault.
- **The part for 32-bit programs** can be added again ([#438](https://github.com/everettjf/PocketNT/issues/438)).
- **Twelve pull requests**: a quicker start, Edge that hung, programs that thought there was no network, dragging, LINE, keyboard hooks, Thai.
- **Programs tried here and repaired**: Geekbench 7's result ([#411](https://github.com/everettjf/PocketNT/issues/411)), PotPlayer's green video ([#429](https://github.com/everettjf/PocketNT/issues/429)), ShareX's capture ([#367](https://github.com/everettjf/PocketNT/issues/367)), scrolling in MetaTrader 5 ([#242](https://github.com/everettjf/PocketNT/issues/242)), Argus' service ([#435](https://github.com/everettjf/PocketNT/issues/435)),
  WordCraft ([#447](https://github.com/everettjf/PocketNT/issues/447)), Laragon with Apache ([#452](https://github.com/everettjf/PocketNT/issues/452)), Device Manager and Computer Management ([#450](https://github.com/everettjf/PocketNT/issues/450)). ArtCraft ([#436](https://github.com/everettjf/PocketNT/issues/436)) worked as it was.
- **Administrator**: scripts that ask are told ([#442](https://github.com/everettjf/PocketNT/issues/442)), and programs can be started without those rights ([#412](https://github.com/everettjf/PocketNT/issues/412)).
- **The app and the desktop**: the taskbar when a program brings its own ([#408](https://github.com/everettjf/PocketNT/issues/408), [#452](https://github.com/everettjf/PocketNT/issues/452)), title bars that minimized windows left behind ([#396](https://github.com/everettjf/PocketNT/issues/396)), dialogs outside a portrait
  screen, icons with few colours ([#440](https://github.com/everettjf/PocketNT/issues/440)), the size of the pointer ([#308](https://github.com/everettjf/PocketNT/issues/308)), a quicker report ([#430](https://github.com/everettjf/PocketNT/issues/430)).

## 0.2.12: Office documents, and an external screen (done)

A quick version after 0.2.11, most of it by contributors; the [changelog](https://github.com/everettjf/PocketNT/blob/main/CHANGELOG.md) has all of it.

- **Word, Excel and PowerPoint open documents** in Microsoft's viewer mode ([#480](https://github.com/everettjf/PocketNT/pull/480)), and with it most of `Windows.UI.Composition`.
- **An external screen** ([#500](https://github.com/everettjf/PocketNT/pull/500)).
- **The Task Scheduler** starts, and tasks can be made and deleted. Running them is open, see below.
- **Reports**: commands with their extension in PowerShell ([#514](https://github.com/everettjf/PocketNT/issues/514)), installers with a progress in the taskbar ([#511](https://github.com/everettjf/PocketNT/issues/511)), ShareX's white flash.

## 0.2.13: Memory, and Task Manager (done)

- **Memory** ([#517](https://github.com/everettjf/PocketNT/issues/517)): the registry takes far less of it in each process. What is left is mostly the programs' own.
- **Task Manager's processor column** ([#238](https://github.com/everettjf/PocketNT/issues/238)).
- **TongdaXin** ([#518](https://github.com/everettjf/PocketNT/issues/518)) up to its sign-in, at a scale of 100 %.

## After that

Left over from 0.2.9 to 0.2.12:

- **What users find in them**, above all on phones that we do not have: those with an older Linux ([#330](https://github.com/everettjf/PocketNT/issues/330), [#393](https://github.com/everettjf/PocketNT/issues/393), [#398](https://github.com/everettjf/PocketNT/issues/398)), and with a GPU by Huawei, Mali or Adreno.
- **A fixed list of ten well-known programs, run before every release**, by hand and on the phone, Task Manager among them. The automatic tests do not see what a program shows: 0.2.11 was announced with a processor column that still said 0 %.
- **Installers that fail**, and programs with .NET that end at their start ([#392](https://github.com/everettjf/PocketNT/issues/392)), where 0.2.10 did not help.
- **Programs that could not be tried for 0.2.11**, and wait for a log, a tester or time: Java 6 ([#427](https://github.com/everettjf/PocketNT/issues/427)), WorksLink ([#401](https://github.com/everettjf/PocketNT/issues/401)), Douyin ([#448](https://github.com/everettjf/PocketNT/issues/448)), the messages about helpers
  of Steam ([#449](https://github.com/everettjf/PocketNT/issues/449)), GP Bikes and the STOVE client. KaraFun ([#433](https://github.com/everettjf/PocketNT/issues/433)) checks itself and refuses to run; nothing is to be done about that here. Visual Studio's C3859 did not come back.
- **Signing in with a Microsoft account** ([#246](https://github.com/everettjf/PocketNT/issues/246), [#437](https://github.com/everettjf/PocketNT/issues/437)) and **downloads by BITS** stop at the same error, 0x80070520: the *User Manager* service does not know the user. On Windows winlogon tells it, and PocketNT has none.
- **Shut down on a Huawei phone that then restarts** ([#409](https://github.com/everettjf/PocketNT/issues/409)), also after quick taps: something below the app gives up, and we have no such phone.
- **The desktop**: windows that turn transparent when they are moved in from outside ([#440](https://github.com/everettjf/PocketNT/issues/440)), the flickering chart of the copy window ([#417](https://github.com/everettjf/PocketNT/issues/417)), the empty list of Device Manager ([#450](https://github.com/everettjf/PocketNT/issues/450)). Task Manager has no page for the GPU: Android does not
  let apps read how busy it is ([#238](https://github.com/everettjf/PocketNT/issues/238)).
- **Microsoft Office.** Click-to-Run setups ([#280](https://github.com/everettjf/PocketNT/issues/280), [#414](https://github.com/everettjf/PocketNT/issues/414)) load and unpack everything and stop at the licenses: the *Software Protection* service starts, checks itself, and ends with "access denied". It is made to
  refuse where it does not trust its surroundings, and we do not work around that. With an MSI there are 2007, 2010 and 2016 ([#302](https://github.com/everettjf/PocketNT/issues/302), [#280](https://github.com/everettjf/PocketNT/issues/280), [#373](https://github.com/everettjf/PocketNT/issues/373)); we have none to try with, so this needs logs.
- **Wishes**: the Windows key of a hardware keyboard, which Android keeps for itself, and the page for default apps in Windows' settings ([#482](https://github.com/everettjf/PocketNT/issues/482)).
- **Remote Desktop to a real computer** ([#289](https://github.com/everettjf/PocketNT/issues/289)), MoreLogin's login ([#307](https://github.com/everettjf/PocketNT/issues/307)), and the Unity game that stays black ([#202](https://github.com/everettjf/PocketNT/issues/202)).

Larger pieces, which would hold up the fixes:

- **Programs that do not know about DPI, enlarged as a picture**, as Windows does it. Here they are told the real DPI, which nearly all take well; TongdaXin ([#518](https://github.com/everettjf/PocketNT/issues/518)) puts its parts in the wrong places. The mouse, menus and what other programs see of such a window have to be converted, too.
- **Recording the screen and what programs play**, as OBS does ([#352](https://github.com/everettjf/PocketNT/issues/352)).
- **Tasks that run.** Since 0.2.12 the Task Scheduler keeps tasks, but does not start them: one of the system stays "Queued", and one of the user has "not run".
- **Windows' feature configuration.** Windows ships with about 5000 switches for parts of its programs; the kernel does not hand them out yet, so each program goes by its built-in state. A first version works, on the branch `feature-configuration`, and has to be tried with many programs before it can be on.
- **Debugging**: Visual Studio builds and starts programs, but *Start Debugging* (F5) fails with "Incorrect function", since the kernel has no debug objects yet.
- **The rest of Windows.UI.Composition**, with which newer programs and desktops, such as Smooth and [PixelPerch](https://github.com/Rover1218/PixelPerch), draw their windows. PixelPerch starts and shows
  its text, but not the shapes and the glass behind it.
- **`InternetGetConnectedState`** says that there is no network, though there is one. Some installers warn because of it; one can go on.
- **Another desktop instead of PocketNT's own**, such as WinRust: two taskbars get in each other's way ([#408](https://github.com/everettjf/PocketNT/issues/408)). Programs that change Windows' own taskbar from inside, such as [PuwBar](https://github.com/erikpuw/puwbar), find none here.
- **Devices**: other HID devices than controllers, and MIDI ([#379](https://github.com/everettjf/PocketNT/issues/379), [#372](https://github.com/everettjf/PocketNT/issues/372)). We have none of the MIDI ones to test with.
- Nitro PDF ([#248](https://github.com/everettjf/PocketNT/issues/248)), and the [verification of developers](https://developer.android.com/developer-verification), which Android will ask for everywhere in 2027.

Without a version yet: touches that reach programs as touches ([#698](https://github.com/everettjf/PocketNT/issues/698)), and several desktops ([#696](https://github.com/everettjf/PocketNT/issues/696)). Resource Monitor ([#126](https://github.com/everettjf/PocketNT/issues/126)) needs the kernel's trace events, which PocketNT does not have. USB devices, a camera ([#282](https://github.com/everettjf/PocketNT/issues/282)) and the phone's SD card are asked for as well. PocketNT on
Linux computers ([#247](https://github.com/everettjf/PocketNT/issues/247)) and Macs came with 0.5.0, below.

## 0.3.0: Games (done)

Games are what people ask for most. It is collected in [#132](https://github.com/everettjf/PocketNT/issues/132). In 0.3.0 came:

- **OpenGL 3.3**, for which Minecraft ([#310](https://github.com/everettjf/PocketNT/issues/310), [#311](https://github.com/everettjf/PocketNT/issues/311)), emulators ([#332](https://github.com/everettjf/PocketNT/issues/332)), OrcaSlicer ([#303](https://github.com/everettjf/PocketNT/issues/303)) and Bitwig Studio waited; Windows brings only version 1.1.
  It is a driver of our own that draws with Direct3D 11, so it runs wherever that does, and what helps the one helps the other.
- **Game controllers** ([#353](https://github.com/everettjf/PocketNT/issues/353)), as Xbox controllers.

## 0.3.1: OpenTTD (done)

A small one, for torn pictures in programs with Direct3D 11 ([#611](https://github.com/everettjf/PocketNT/issues/611)).

## 0.3.2: Many small things (done)

A longer version, made from what people reported and from more than 40 pull requests. The [changelog](../CHANGELOG.md) has all of it: the mouse in
games ([#621](https://github.com/everettjf/PocketNT/issues/621)), maximized windows above the taskbar ([#624](https://github.com/everettjf/PocketNT/issues/624)), programs that notice another network ([#546](https://github.com/everettjf/PocketNT/issues/546)), Direct3D's feature level
11.1 ([#609](https://github.com/everettjf/PocketNT/issues/609)), moving wallpapers ([#508](https://github.com/everettjf/PocketNT/issues/508)), programs made with Flutter ([#631](https://github.com/everettjf/PocketNT/issues/631)), translated code that is kept between starts, sleep,
a keyboard with all the keys of a PC, and the GPU in Task Manager.

## 0.3.3: File Explorer (done)

A small one: in 0.3.2 File Explorer did not open ([#691](https://github.com/everettjf/PocketNT/issues/691)).

## 0.5.1: Repairs (done)

Most of it comes from contributors: 45 pull requests, among them Edge's menus, files that kept the end of an old text, File Explorer on
Exynos phones, keyboards of several languages, and less memory for the desktop. Our own part is a fault in pipes that made `git clone` fail,
and full-screen games with Direct3D 9. The [changelog](../CHANGELOG.md) has them all.

## 0.5.2: Direct3D 9 on the GPU, faster graphics, Huawei phones (done)

- Direct3D 9 on the GPU. The match in the demo of PES 2011 runs at some 16 frames a second on the Pixel 10 Pro, instead of one in two
  seconds; what holds it up now is the game's own 32-bit code.
- Faster Direct3D 11 and OpenGL ([#789](https://github.com/everettjf/PocketNT/pull/789), [#790](https://github.com/everettjf/PocketNT/pull/790), [#791](https://github.com/everettjf/PocketNT/pull/791)), a Vulkan driver of one's own, such as Turnip ([#848](https://github.com/everettjf/PocketNT/pull/848)), and the screen's own frame rate ([#851](https://github.com/everettjf/PocketNT/pull/851)).
  Vulkan for Windows programs ([#849](https://github.com/everettjf/PocketNT/pull/849)) is there, but off until what it promises to programs is all true.
- Repairs that wait for a word from those who have the device or the program: Huawei ([#471](https://github.com/everettjf/PocketNT/issues/471), [#673](https://github.com/everettjf/PocketNT/issues/673)), a keyboard with keys on Huawei's input
  method ([#678](https://github.com/everettjf/PocketNT/issues/678)), [#404](https://github.com/everettjf/PocketNT/issues/404), [#488](https://github.com/everettjf/PocketNT/issues/488), [#654](https://github.com/everettjf/PocketNT/issues/654), [#808](https://github.com/everettjf/PocketNT/issues/808), [#846](https://github.com/everettjf/PocketNT/issues/846), [#856](https://github.com/everettjf/PocketNT/issues/856).

## 0.5.3: Repairs, and a gamepad on the screen (done)

Written after all 105 open issues were read on 2026-12-30. The [changelog](../CHANGELOG.md) has what was repaired. Not finished:

- Setup that ends on an OPPO phone ([#889](https://github.com/everettjf/PocketNT/issues/889)) is repaired as far as its log tells. We do not have the phone, so it waits for a word.
- `go build` ([#880](https://github.com/everettjf/PocketNT/issues/880)) works here, for ARM64 and x64. It waits for a log.
- TongdaXin ([#736](https://github.com/everettjf/PocketNT/issues/736)) and Java's installer ([#875](https://github.com/everettjf/PocketNT/issues/875), [#427](https://github.com/everettjf/PocketNT/issues/427)) get further, but were not tried to the end: they ask for a license to be accepted.

## 0.5.5: Repairs that could not wait (done)

Icons that were blank ([#895](https://github.com/everettjf/PocketNT/issues/895)), Huawei's newer devices ([#673](https://github.com/everettjf/PocketNT/issues/673)), and DLLs for another processor ([#705](https://github.com/everettjf/PocketNT/issues/705)), with what contributors had ready. The [changelog](../CHANGELOG.md) has all of it.

- Windows is not installed on a Mac with an M1 ([#917](https://github.com/everettjf/PocketNT/issues/917)): it works here, also with as little memory. Setup now keeps a log, for which this waits.

## 0.5.6: Repairs for the Mac and LibreOffice, and sound (done)

Again something could not wait: on a Mac, Windows was not installed when the app was where apps usually are ([#986](https://github.com/everettjf/PocketNT/issues/986)), and LibreOffice's windows stayed empty in dark colors ([#982](https://github.com/everettjf/PocketNT/issues/982)). The rest of the plan moves on by one version.

- Both of these, and a setup that does not end where there is a file *PocketNT* among the phone's downloads ([#990](https://github.com/everettjf/PocketNT/issues/990), [#954](https://github.com/everettjf/PocketNT/issues/954)).
- Nine pull requests that were ready, three of them about sound: [#976](https://github.com/everettjf/PocketNT/pull/976), [#977](https://github.com/everettjf/PocketNT/pull/977), [#978](https://github.com/everettjf/PocketNT/pull/978).

## 0.5.7: Graphics and games (done)

Older games in full screen, frames without a copy, and most of what had a known cause. The [changelog](../CHANGELOG.md) has all of it. Not finished:

- Firefox draws WebGL with the GPU only where its own list allows it. Mali and PowerVR are not on it; for Adreno it waits for a word ([#1034](https://github.com/everettjf/PocketNT/issues/1034)).
- What is said for older Vulkan drivers ([#692](https://github.com/everettjf/PocketNT/issues/692), [#1021](https://github.com/everettjf/PocketNT/issues/1021), [#1035](https://github.com/everettjf/PocketNT/issues/1035)) and for games that look at the graphics card ([#827](https://github.com/everettjf/PocketNT/issues/827), [#879](https://github.com/everettjf/PocketNT/issues/879)) waits for those who have the phone or the game.
- The rest has moved to 0.5.9.

## 0.6.0: Blender, OpenGL 4.3, and what 0.5.7 left over (done)

The first version of 2027. There is no 0.5.8. Microsoft 365 and the camera have moved to 0.6.1.

1. **OpenGL 4.3**: compute shaders, storage buffers, images that shaders write to. **Blender for ARM64**, 4.5 LTS, opens on both phones ([#713](https://github.com/everettjf/PocketNT/issues/713), [#1024](https://github.com/everettjf/PocketNT/issues/1024)).
2. **Vulkan** for programs of all three architectures ([#717](https://github.com/everettjf/PocketNT/issues/717)).
3. **Reports say why a program ended**, and one program that ends no longer takes the desktop with it ([#1152](https://github.com/everettjf/PocketNT/issues/1152)).
4. **Repairs**: File Explorer's menus ([#1120](https://github.com/everettjf/PocketNT/issues/1120)), games in full screen ([#614](https://github.com/everettjf/PocketNT/issues/614), [#1082](https://github.com/everettjf/PocketNT/issues/1082)), Dev-C++ ([#396](https://github.com/everettjf/PocketNT/issues/396)), the input method with a keyboard connected ([#678](https://github.com/everettjf/PocketNT/issues/678), [#1058](https://github.com/everettjf/PocketNT/issues/1058), [#1114](https://github.com/everettjf/PocketNT/issues/1114), [#1131](https://github.com/everettjf/PocketNT/issues/1131)), tools made with Node.js ([#1133](https://github.com/everettjf/PocketNT/issues/1133)).
5. **The look of Windows**: neutral dark gray instead of dark blue.
6. 13 pull requests by seven people.

**Done when** Blender 4.5 can be used on the Pixel 10 Pro, in its solid view on the Pixel 6 too, and all tests pass. Material preview on the Pixel 6 is put off: its GPU takes 512 threads in a group, and EEVEE asks for 1024.

## 0.6.1: A repair that could not wait (done)

A program with two windows on the GPU, such as Roblox Studio, used up the phone's memory within seconds, and Android then ended all of Windows. The plan for 0.6.1 has become that of 0.6.2, and so on.

## 0.6.2: Stability, and pull requests that wait

On 2027-01-01 all 230 open issues, the open pull requests and the chats were read again. New users most often meet programs that close by themselves, so that comes before new features. From here on a version has one subject, so that what is promised for it stays in it.

- **First**: video on the phone's hardware ([#1100](https://github.com/everettjf/PocketNT/issues/1100), for [#1208](https://github.com/everettjf/PocketNT/issues/1208)), and pages of 32-bit programs that are copied when they are written, as WeCom's documents need ([#1099](https://github.com/everettjf/PocketNT/issues/1099)).
- **Huawei**: 32-bit programs, which do not start at all there ([#1182](https://github.com/everettjf/PocketNT/issues/1182)), and Edge and Chrome, which close after some seconds ([#1177](https://github.com/everettjf/PocketNT/issues/1177), [#1195](https://github.com/everettjf/PocketNT/issues/1195), [#991](https://github.com/everettjf/PocketNT/issues/991)).
- **Programs that end**: Chrome ([#1199](https://github.com/everettjf/PocketNT/issues/1199)), music programs ([#1123](https://github.com/everettjf/PocketNT/issues/1123), [#1187](https://github.com/everettjf/PocketNT/issues/1187)), a service of Windows that ends again and again (seen in [#1183](https://github.com/everettjf/PocketNT/issues/1183)), *Open with* and the default programs ([#1168](https://github.com/everettjf/PocketNT/issues/1168), [#1191](https://github.com/everettjf/PocketNT/issues/1191), [#1192](https://github.com/everettjf/PocketNT/issues/1192), [#482](https://github.com/everettjf/PocketNT/issues/482)).
- **Memory**: fewer sessions that Android ends, and a word to the user when it happens ([#517](https://github.com/everettjf/PocketNT/issues/517), [#975](https://github.com/everettjf/PocketNT/issues/975)). The larger graphics memory for games ([#1164](https://github.com/everettjf/PocketNT/issues/1164)) is measured against this first.
- **Nothing ends the whole session**: one damaged table took all programs with it ([#1050](https://github.com/everettjf/PocketNT/issues/1050)), and one program could end the rest ([#1039](https://github.com/everettjf/PocketNT/issues/1039)).
- **Small pull requests**: sound ([#1146](https://github.com/everettjf/PocketNT/issues/1146)), the service for devices ([#1194](https://github.com/everettjf/PocketNT/issues/1194)), installing from an .iso file of the same build ([#1167](https://github.com/everettjf/PocketNT/issues/1167), for [#1142](https://github.com/everettjf/PocketNT/issues/1142)).
- **Repairs already promised**: WPS's settings ([#1153](https://github.com/everettjf/PocketNT/issues/1153), [#1161](https://github.com/everettjf/PocketNT/issues/1161)), the right mouse button that goes back ([#1160](https://github.com/everettjf/PocketNT/issues/1160)), the floating mouse button that jumps ([#1163](https://github.com/everettjf/PocketNT/issues/1163)), one finger that draws ([#1107](https://github.com/everettjf/PocketNT/issues/1107)), a window that shrinks to a strip in portrait ([#1170](https://github.com/everettjf/PocketNT/issues/1170)), the menu with KDE ([#1042](https://github.com/everettjf/PocketNT/issues/1042)).

**Done when** 32-bit programs start on a Huawei phone, as somebody who has one confirms, and Chrome, a music program and *Open with* run on our phones without ending.

## 0.6.3: Microsoft 365, and the camera

- **Microsoft 365** installs, opens and signs in ([#935](https://github.com/everettjf/PocketNT/issues/935), [#1033](https://github.com/everettjf/PocketNT/issues/1033)), with Microsoft's own sign-in and the user's own account.
- **The camera** ([#282](https://github.com/everettjf/PocketNT/issues/282), [#965](https://github.com/everettjf/PocketNT/issues/965), [#1064](https://github.com/everettjf/PocketNT/issues/1064)): through Media Foundation for newer programs, and DirectShow for older ones such as QQ ([#980](https://github.com/everettjf/PocketNT/issues/980)).
- **Discord**: sharing the screen, and the microphone ([#1205](https://github.com/everettjf/PocketNT/issues/1205), [#1044](https://github.com/everettjf/PocketNT/issues/1044)).
- **The taskbar** shows the battery and the volume ([#968](https://github.com/everettjf/PocketNT/issues/968), [#987](https://github.com/everettjf/PocketNT/issues/987), [#1180](https://github.com/everettjf/PocketNT/issues/1180)), programs can be pinned to it ([#1059](https://github.com/everettjf/PocketNT/issues/1059)), and a touch keyboard in Windows' style can be chosen instead of the phone's.

**Done when** a document can be written in Word after signing in, and two programs show the camera's picture.

## 0.6.5: Storage, and touch

- **USB drives and the SD card** as drive letters ([#453](https://github.com/everettjf/PocketNT/issues/453), [#795](https://github.com/everettjf/PocketNT/issues/795), [#1186](https://github.com/everettjf/PocketNT/issues/1186)), and network drives ([#446](https://github.com/everettjf/PocketNT/issues/446), [#929](https://github.com/everettjf/PocketNT/issues/929), [#1008](https://github.com/everettjf/PocketNT/issues/1008)). Other USB devices, as adb and fastboot need them, are a larger step and not promised for this version.
- Touches that reach programs as touches ([#698](https://github.com/everettjf/PocketNT/issues/698), [#529](https://github.com/everettjf/PocketNT/issues/529)).
- .msi packages on Linux ([#1070](https://github.com/everettjf/PocketNT/issues/1070)).

**Done when** a USB drive can be opened in File Explorer, and a file be copied to it and back.

## 0.6.6: Games, Vulkan and Steam

- **Steam** stays open and starts games ([#529](https://github.com/everettjf/PocketNT/issues/529)). People ask for it more than for anything else.
- **Vulkan for Windows programs** in real games ([#717](https://github.com/everettjf/PocketNT/issues/717), [#1038](https://github.com/everettjf/PocketNT/issues/1038)).
- **Playing by touch**: the mouse in first-person games ([#1203](https://github.com/everettjf/PocketNT/issues/1203)), games that do not react to the gamepad on the screen ([#971](https://github.com/everettjf/PocketNT/issues/971)), and layouts of it that can be saved ([#1010](https://github.com/everettjf/PocketNT/issues/1010)).
- **Wrong pictures**: characters in Dark Souls III ([#1198](https://github.com/everettjf/PocketNT/issues/1198)), launchers made with WPF ([#1184](https://github.com/everettjf/PocketNT/issues/1184)), a game that is white after coming back ([#1204](https://github.com/everettjf/PocketNT/issues/1204)).
- **Fewer pauses while playing**: shaders and pipelines made on several threads ([#1067](https://github.com/everettjf/PocketNT/issues/1067)), and kept between runs.
- **For players**: a counter of frames ([#738](https://github.com/everettjf/PocketNT/issues/738)), and Task Manager in front of a game in full screen ([#964](https://github.com/everettjf/PocketNT/issues/964)).
- GPUs that end or stand still: Mali-G610 and G68 ([#404](https://github.com/everettjf/PocketNT/issues/404)), Adreno ([#966](https://github.com/everettjf/PocketNT/issues/966), [#405](https://github.com/everettjf/PocketNT/issues/405), [#1188](https://github.com/everettjf/PocketNT/issues/1188)). There is no such phone here, so this needs those who have one.

**Done when** one free game from Steam can be installed and played.

## 0.6.7: Programs that end

One program after the other, those first that several people reported, ARM64 versions before x64 ones, and x64 before 32-bit.

- **.NET and older 32-bit programs**: windows that paint only where something moves ([#897](https://github.com/everettjf/PocketNT/issues/897), [#417](https://github.com/everettjf/PocketNT/issues/417)), menus that do not open ([#887](https://github.com/everettjf/PocketNT/issues/887), [#872](https://github.com/everettjf/PocketNT/issues/872)), DLLs that are not found ([#878](https://github.com/everettjf/PocketNT/issues/878), [#875](https://github.com/everettjf/PocketNT/issues/875), [#1046](https://github.com/everettjf/PocketNT/issues/1046)).
- **From China**: TongdaXin ([#736](https://github.com/everettjf/PocketNT/issues/736)), QQ ([#769](https://github.com/everettjf/PocketNT/issues/769), [#1181](https://github.com/everettjf/PocketNT/issues/1181)).
- **Tools of developers**: Go ([#880](https://github.com/everettjf/PocketNT/issues/880)), Android Studio ([#958](https://github.com/everettjf/PocketNT/issues/958)), Java ([#427](https://github.com/everettjf/PocketNT/issues/427)).
- **Edge's** sign-in and updates ([#681](https://github.com/everettjf/PocketNT/issues/681), [#992](https://github.com/everettjf/PocketNT/issues/992)), and the uninstaller of Office 2007 ([#1206](https://github.com/everettjf/PocketNT/issues/1206)).
- **Slow tablets**: less memory and work for the desktop ([#409](https://github.com/everettjf/PocketNT/issues/409), [#1065](https://github.com/everettjf/PocketNT/issues/1065), [#1207](https://github.com/everettjf/PocketNT/issues/1207)).

## 0.6.8: Direct3D 12

The first pieces: a device, and the samples of a triangle and a texture ([#235](https://github.com/everettjf/PocketNT/issues/235), [#455](https://github.com/everettjf/PocketNT/issues/455)). How far it gets is open.

## 0.7.0: Packaged apps

Settings, Paint, and apps from .msix packages ([#131](https://github.com/everettjf/PocketNT/issues/131), [#260](https://github.com/everettjf/PocketNT/issues/260), [#617](https://github.com/everettjf/PocketNT/issues/617), [#1053](https://github.com/everettjf/PocketNT/issues/1053)). This is the largest open piece, and it is not certain that it can be done. The step with Windows' licensing (see *To decide* below) has to be settled before.

---

**Programs that end.** Each has to be installed and looked at by itself: Argus ([#533](https://github.com/everettjf/PocketNT/issues/533), [#883](https://github.com/everettjf/PocketNT/issues/883)), Edge's sign-in ([#681](https://github.com/everettjf/PocketNT/issues/681)), Navicat ([#647](https://github.com/everettjf/PocketNT/issues/647)), AVEVA E3D ([#722](https://github.com/everettjf/PocketNT/issues/722)),
DICloak ([#660](https://github.com/everettjf/PocketNT/issues/660)), MetaTrader's Expert Advisors ([#605](https://github.com/everettjf/PocketNT/issues/605)), Douyin and Soda Music ([#627](https://github.com/everettjf/PocketNT/issues/627), [#448](https://github.com/everettjf/PocketNT/issues/448)), Steam's window ([#529](https://github.com/everettjf/PocketNT/issues/529)), pictures from the phone's camera ([#644](https://github.com/everettjf/PocketNT/issues/644)), UltraViewer ([#909](https://github.com/everettjf/PocketNT/issues/909)), and what packers find
different from Windows ([#613](https://github.com/everettjf/PocketNT/issues/613), [#433](https://github.com/everettjf/PocketNT/issues/433)), as far as it is a plain fault of ours. Protections are not worked around.

**Without a version yet,** though people ask for them: MIDI ([#379](https://github.com/everettjf/PocketNT/issues/379)), DVD drives ([#124](https://github.com/everettjf/PocketNT/issues/124)), printing ([#969](https://github.com/everettjf/PocketNT/issues/969)), several
desktops ([#696](https://github.com/everettjf/PocketNT/issues/696)), programs in windows of their own on Linux ([#859](https://github.com/everettjf/PocketNT/issues/859)), and virtual network adapters for VPN programs ([#892](https://github.com/everettjf/PocketNT/issues/892)).

**Waiting for a log:** reports that cannot be followed without one are closed with the label [needs info](https://github.com/everettjf/PocketNT/issues?q=is%3Aissue+label%3A%22needs+info%22+is%3Aclosed),
and are opened again when it comes.

**To decide:** Microsoft Paint ([#617](https://github.com/everettjf/PocketNT/issues/617)) and Office's setup ([#302](https://github.com/everettjf/PocketNT/issues/302)) both end in Windows' licensing for Store programs (C0020036), whose
service does not run here. Windows leaves that step out by itself where `clipc.dll` is missing. Whether PocketNT leaves the file out is open, and it has
not been tried; until then both wait. Office 2016 from an .msi package may need another service, so this may not help there.

## 0.5.0: Computers (done, in beta)

The same kernel on computers with Linux ([#247](https://github.com/everettjf/PocketNT/issues/247)) and on Macs with an Apple chip. The phone versions go on meanwhile.

What was finished for a 0.3.5 is in it, too. Linux and the Mac stay in beta until more computers than ours have
run it.

- **The command line** for [Linux](linux.md), on ARM64 and x64, and for the [Mac](macos.md).
- **The Windows desktop in a window** on both: a guided installation, input methods, the clipboard, full screen, sound. Windows' own programs and
  most of the [list](programs.md) were tried on the Mac.
- **The GPU**: on Linux through its Vulkan driver, on the Mac through Metal. On Linux it has been tried with Mesa's software driver only; what
  drivers of AMD, Intel and NVIDIA do, those who have them will have to tell.

## 0.5.x: More games


1. A list of ten free games, for ARM64 and x64, each measured, so that progress can be seen. Unity games are among them, since they run
   since 0.2.5 ([#202](https://github.com/everettjf/PocketNT/issues/202)), and Kerbal Space Program ([#243](https://github.com/everettjf/PocketNT/issues/243)) is looked at with them.
2. Shaders that are kept between runs: x64 and 32-bit programs with OpenGL wait for the translated compiler at their start.
3. Full screen, even frame times, and the drivers for graphics and sound as ARM64EC code, so that x64 games do not translate them.
4. Vulkan for Windows programs, of which the first pieces are there, and with it a way to Direct3D 9 and 12 on the GPU.
5. OpenGL 4, if programs turn up that cannot do without.

**Done when** the ten games can be played on the Pixel, and users have confirmed some of them on Adreno and on Mali.
Games that need an anti-cheat driver will not work. 32-bit games come after the 64-bit ones.

## All along: more phones

PocketNT is developed on two phones, a Pixel 10 Pro with a PowerVR GPU and a Pixel 6 with a Mali; there is none with Adreno to test on.
Users have confirmed that the desktop runs and programs draw with the GPU on phones with Adreno. More phones have no version of
their own, and go as far as reports from users carry them.

- Reports from other phones come first among the fixes. The app makes them: *Help and feedback* → *Report a problem*.
- Where a GPU fails its check, the processor draws, so that the desktop and ordinary programs can be used.
- **Huawei's Maleoon** ([#146](https://github.com/everettjf/PocketNT/issues/146), [#111](https://github.com/everettjf/PocketNT/issues/111), [#237](https://github.com/everettjf/PocketNT/issues/237)): its driver cannot share memory as PocketNT needs it. Android's own buffers may be a way around that.
- **Adreno with older drivers or an older Linux** ([#108](https://github.com/everettjf/PocketNT/issues/108), [#149](https://github.com/everettjf/PocketNT/issues/149), [#150](https://github.com/everettjf/PocketNT/issues/150)): the processor draws there. Another driver, such as Turnip ([#91](https://github.com/everettjf/PocketNT/issues/91)), is a possible way.
- Also not tried for real yet: a microphone, an external display with mouse and keyboard, and Android's split screen. Several people asked for the display.

## 1.0: Everyday use

Goal: enough programs, well enough tested, to rely on.

- The [compatibility list](https://pocketnt.com/software), 62 programs with 0.2.6, keeps growing, and more of it is tried beyond the first window.
- Benchmarks of these programs, kept from version to version: start time, memory, frame rate.
- Stronger walls between programs: security descriptors, restricted tokens and integrity levels are enforced.
- **Done when** all tests of the list pass three times in a row.

## Later

- **Packaged apps** ([#131](https://github.com/everettjf/PocketNT/issues/131)): the package platform and XAML, with `Windows.UI.Composition` drawn on the GPU.
  Settings, the Store's apps and `.msix` packages ([#260](https://github.com/everettjf/PocketNT/issues/260)) need them. It is planned, but we do not know yet whether it can be done.
  They would also bring Windows' own Start menu and taskbar, which are XAML programs in such packages; until then
  PocketNT has its own. XAML talks to the compositor in an undocumented protocol, and the packages need
  identity, a state repository and activation, so this is a project of its own.

## Known limits

Apart from what the next versions are about:

- The firewall keeps the rules that programs add, but none has an effect. Task Scheduler and Print Management do not work, since their services do not run; Start
  leaves them out. Local Users and Groups and `net user`
  need services that are not started.
- .NET programs start slowly in the first minutes after Windows was installed, until the libraries of .NET are compiled.
- The folder `C:\Windows\Fonts` shows no fonts, though programs have them all.
- 32-bit PowerShell prints an error at its end after commands such as `Get-CimInstance`. Their results are right.
- Debuggers do not work: a program cannot be started under one, nor one be attached.
- Remote Desktop Connection stops where it asks for the password, in a window made with XAML.
- AAC sound does not play: Windows' decoder asks for a license check that PocketNT does not have.
- Where a program draws its caret itself, PocketNT looks for it in the picture after a tap. A caret that does not blink, or
  fades, is not found; then the keyboard has to be opened from the bar.
- Edge's pages do not run in app containers, which need the firewall's service, and its first-run pages
  are turned off. Restricted tokens and integrity levels are kept but not enforced, so its sandbox
  protects less than on Windows.
- Edge's own PDF viewer stays empty ([#112](https://github.com/everettjf/PocketNT/issues/112)): its process asks for 64 GB of addresses in one
  piece, and an Android process has 512 GB in all, which are divided already. Another PDF program works.
- Programs cannot share textures with each other that they draw with Direct3D 11 on the GPU. Inside one program it works.
- On GPUs without `VK_EXT_vertex_attribute_divisor`, an indirect draw takes new per-instance data for every instance, whatever step the program asked for.
- The 32-bit Firefox ends now and then in its first start, about once in ten times in our tests. It starts the next time.
- The only devices are the computer, its processors, the display adapter, the disk, the network, the sound and game controllers: programs that look for USB
  devices or printers find none.
- Hooks for all threads, but for the low-level ones, see only what goes to the program that set them.
- Security descriptors are kept with files but not enforced.
- There is one DPI for the whole session, set when Windows starts. Programs that do not know about DPI are not scaled; they
  are told that they are aware of it.
- Performance Monitor lacks some counters, `tasklist` needs WMI, which does not run, and the on-screen
  keyboard, Magnifier and Narrator do not start.

## Measurements

On a Pixel 10 Pro. The desktop at rest takes 255 MB of memory and 13 processes, and its icons are on the screen 7.5 seconds after
the start.

Direct3D 11, by `gpu.exe -b` (1280×720, no window, time until the frame is finished):

| Load | WARP | GPU |
| --- | --- | --- |
| one textured triangle | 16–19 ms | 1.4–2.2 ms |
| 100 cubes, new constants for each | 172–182 ms | 3.8–4.4 ms |
| 2000 cubes, one set of constants | 186–205 ms | 12–17 ms |
| the whole target, 50 steps a pixel | 141–145 ms | 17–19 ms |
