# Changelog

## 0.6.1

- **Programs with two or more windows that draw on the GPU**, such as Roblox Studio, no longer use up the phone's memory. Since 0.5.7, each of their frames had new pictures made for the display, and the old ones were not given back: about 2 GB in 5 seconds on a Pixel. Android then ended PocketNT, and all of Windows with it ([#1159](https://github.com/everettjf/PocketNT/issues/1159)).
- **x64 and 32-bit programs that fail at every start** get well by themselves when the cause is a damaged file among those that Windows keeps of their translation, as can be left when Android ends the app. Such a file was used again each time; now it is thrown away after the first failure, and the program is translated anew. Seen with Steam.
- **On a Mac**, PocketNT may have as many files open as it needs. Started from the Finder it could have 256, and large programs such as Steam stopped the whole machine ([#1174](https://github.com/everettjf/PocketNT/issues/1174)).

## 0.6.0

**Graphics**

- **Blender 4.5 LTS for ARM64** opens with OpenGL and shows its scene, in the solid view on a Pixel 10 Pro and a Pixel 6, and in the material preview on the Pixel 10 Pro ([#713](https://github.com/everettjf/PocketNT/issues/713), [#695](https://github.com/everettjf/PocketNT/issues/695)). On the Pixel 6 the material preview stops the GPU and Blender ends: one of its shaders works in groups of 1024 threads, and that GPU takes 512.
- **OpenGL 4.3**: compute shaders, storage buffers, images that shaders write to, and buffers that stay mapped. Tessellation is not there yet.
- **Vulkan** for programs of all three architectures, x86, x64 and ARM64. It was written anew, for all of Vulkan 1.3 ([#132](https://github.com/everettjf/PocketNT/issues/132), [#717](https://github.com/everettjf/PocketNT/issues/717)).
- **Games in full screen have the whole screen.** One that asks for a smaller screen, as most older games do, was pushed aside by the margin for the phone's round corners, and the taskbar lay over its bottom ([#614](https://github.com/everettjf/PocketNT/issues/614), [#1082](https://github.com/everettjf/PocketNT/issues/1082)).
- **Text in games that draw with 16 bits**: Windows' own text was refused on such a picture, so a game showed everything but its words ([#521](https://github.com/everettjf/PocketNT/issues/521)).
- **Games that ask for the statistics of their frames** no longer end with a division by zero in `dxgi.dll` ([#1017](https://github.com/everettjf/PocketNT/issues/1017), [#449](https://github.com/everettjf/PocketNT/issues/449)).
- **Minecraft and other programs with an older GLFW** may ask about every pixel format; the answer to one of Windows' own ended them with "Failed to retrieve pixel format attributes" ([#1024](https://github.com/everettjf/PocketNT/issues/1024)).
- **The taskbar is drawn at once** when the display scale changes or the screen turns, by VdanielVPL ([#1134](https://github.com/everettjf/PocketNT/pull/1134)).

**Programs**

- **File Explorer's menus are where they belong**: *File*, *New*, *Properties* and the other drop-down menus of its ribbon opened in the corner of the screen, or were not seen at all ([#1120](https://github.com/everettjf/PocketNT/issues/1120)).
- **Dev-C++ shows what a program prints.** So does every console program that a 32-bit program starts in a console of its own ([#396](https://github.com/everettjf/PocketNT/issues/396)).
- **Programs made with Node.js take a file for the same one.** Its volume had one number when it was asked for by the file's name and another by a handle; AI tools said that a file *changed while it was being read* ([#1133](https://github.com/everettjf/PocketNT/issues/1133)).
- **Programs that wait for a pipe of messages** find it ([#1081](https://github.com/everettjf/PocketNT/issues/1081)).
- **The Startup folder works**: what is in it starts with Windows, and so do screen readers such as NVDA that are set to start after signing in ([#1049](https://github.com/everettjf/PocketNT/issues/1049)).
- **Programs start faster where large ones are installed**, such as Visual Studio or Office: changes to the registry are tidied up sooner, which every program reads when it starts.
- **x64 games on newer phones** no longer end with `c000008e` when they take the logarithm of 0, as some did while loading a world or a room (#1144, #1165).
- **DISM** has its files. This is for a Windows that is installed from now on; what is there already is not changed ([#1143](https://github.com/everettjf/PocketNT/issues/1143)).
- **Programs see who they are**: one that is installed as a package learns its name and its place from Windows, and others are told clearly that they are none. By Tushar-AI-Dev, [#1060](https://github.com/everettjf/PocketNT/pull/1060), [#1061](https://github.com/everettjf/PocketNT/pull/1061), [#1062](https://github.com/everettjf/PocketNT/pull/1062).
- **Large pictures take less memory** where nothing is drawn on them, and Start closes when the display scale changes. By VdanielVPL, [#1096](https://github.com/everettjf/PocketNT/pull/1096), [#1097](https://github.com/everettjf/PocketNT/pull/1097).
- **Programs hear that Windows' first setup is over**, and a desktop's name that does not fit is told as they expect. By sinyuryuu, [#1118](https://github.com/everettjf/PocketNT/pull/1118), [#1128](https://github.com/everettjf/PocketNT/pull/1128).
- **32-bit programs** see the processor's memory nodes as Windows tells them. By mf9593, [#1103](https://github.com/everettjf/PocketNT/pull/1103).

**Keyboard, sound and looks**

- **Chinese and Japanese with a keyboard that has keys**: Backspace, Esc and the arrows are for what the input method composes, also if it shows that in a window of its own, and a tap of Shift switches it. *Keyboard with keys for Windows only* in the menu keeps Android's input method out; Ctrl+Alt+Space brings the keyboard on the screen ([#678](https://github.com/everettjf/PocketNT/issues/678), [#1058](https://github.com/everettjf/PocketNT/issues/1058), [#1114](https://github.com/everettjf/PocketNT/issues/1114), [#1131](https://github.com/everettjf/PocketNT/issues/1131)).
- **The bars of Android stay away** after the app comes back to the front ([#678](https://github.com/everettjf/PocketNT/issues/678)).
- **Sound** has more in reserve when it begins, and keeps what it has learned about the phone, so it stutters less ([#841](https://github.com/everettjf/PocketNT/issues/841)); memory that a program never wrote is not played. By sinyuryuu, [#1116](https://github.com/everettjf/PocketNT/pull/1116).
- **Dark programs with buttons of their own in the menu bar**, such as MetaTrader 5, should have all of it dark now ([#1045](https://github.com/everettjf/PocketNT/issues/1045)).
- **Dark colors like Windows'**: the app's own keyboard, touchpad and pages are neutral dark gray, no longer dark blue.

**When something goes wrong**

- **One program no longer takes the whole desktop with it** when Task Manager or Windows' error report looks at a program that is just ending. All of Windows closed then ([#1152](https://github.com/everettjf/PocketNT/issues/1152)).
- **The report says why a program ended**: which one, what happened, in which library and where it was called from, how much memory it and the phone had, and what the last exception was if another program ended it, as browsers do. It is kept over the next starts of Windows, so a report may also be made later.
- **The report says when Android ended PocketNT**, in words: most often because memory was short. The log notes how memory goes down and which programs have it.
- **Web addresses are typed once** with keyboards that take up a word again after a dot, such as Samsung's: *discord.com* became *discord.discord.com*. We have no such keyboard here to try it with.

**Linux and Mac**

- **32-bit programs run on older x64 processors, too**, those without `fsgsbase` (before about 2012) on Linux. By hjfisher, [#1098](https://github.com/everettjf/PocketNT/pull/1098).
- **Full screen** is also in the menu of PocketNT's icon in the system's tray, not only Ctrl+Alt+Enter ([#1138](https://github.com/everettjf/PocketNT/issues/1138)).
- **Vulkan** on Linux for programs of all three architectures.
- **x64 programs** keep instructions that only look like a read of the clock. By sinyuryuu, [#1115](https://github.com/everettjf/PocketNT/pull/1115).
- The kernel can be built without Android's NDK. By er2off, [#1127](https://github.com/everettjf/PocketNT/pull/1127).

## 0.5.7

**Graphics and games**

- **Older games in full screen are seen.** Those that use Direct3D 8 had sound, but the screen stayed white or black. It may be what [#964](https://github.com/everettjf/PocketNT/issues/964) and [#974](https://github.com/everettjf/PocketNT/issues/974) are about.
- **Direct3D 9 in full screen is twice as fast**: it waited 30 ms before each frame, so no game had more than about 27 frames a second.
- **Games with 256 colors** (DirectDraw, 8 bits) start, with the right colors.
- **Games that look at the graphics card first** find its name, its maker, its driver and its memory, also with Direct3D 9 and in 32-bit programs. DxDiag tells them, too ([#827](https://github.com/everettjf/PocketNT/issues/827), [#879](https://github.com/everettjf/PocketNT/issues/879)).
- **Frames go to the display without a copy**, in full screen and in a window that is not covered. By BunnHack, [#890](https://github.com/everettjf/PocketNT/pull/890).
- **Faster Direct3D and OpenGL**: images lie in the GPU's memory as it likes them best, and memory for data on the way is used again. By BunnHack, [#881](https://github.com/everettjf/PocketNT/pull/881).
- **Compressed textures** (BC1) stay small on phones whose GPU does not know them, such as those with a Mali. By Tapo4ku4D, [#807](https://github.com/everettjf/PocketNT/pull/807).
- **Phones with an older Vulkan driver** (1.1, without SPIR-V 1.4) should draw with the GPU now; there is no such phone here to try it on ([#692](https://github.com/everettjf/PocketNT/issues/692), [#1021](https://github.com/everettjf/PocketNT/issues/1021), [#1035](https://github.com/everettjf/PocketNT/issues/1035)).
- **Gamepads** work in games that ask Windows' newer interface for them, `Windows.Gaming.Input` ([#1017](https://github.com/everettjf/PocketNT/issues/1017), [#971](https://github.com/everettjf/PocketNT/issues/971)).

**Programs**

- **Blender 3.6** for x64 opens, on the phone's GPU: its scene can be seen, turned and changed ([#695](https://github.com/everettjf/PocketNT/issues/695)). Rendering a picture was not tried.
- **OpenGL in x64 programs**: those that write to a buffer in place (`glMapBufferRange`) got a wrong address and ended.
- **Sublime Text** starts, and so may other programs that ended while they loaded their icon ([#985](https://github.com/everettjf/PocketNT/issues/985)).
- **Dark programs** paint their menu bar dark ([#1045](https://github.com/everettjf/PocketNT/issues/1045)).
- **UniGetUI and other programs with a see-through background** show what is in their windows, and stay dark when they are maximized or come back; programs made with .NET no longer end when a file is read to its end. By vthonte, [#993](https://github.com/everettjf/PocketNT/pull/993), [#994](https://github.com/everettjf/PocketNT/pull/994), [#995](https://github.com/everettjf/PocketNT/pull/995).
- **Text in Japanese, Chinese and Korean** is right in older programs that draw with ANSI calls, and their lists of fonts have the fonts of the language. By LuKazuu, [#1007](https://github.com/everettjf/PocketNT/pull/1007).
- **OpenSSH for Windows** connects; it ended with "Unexpected IO state". It is in *Get programs* now, and it accepts its own settings in the user's folder, because the files there belong to the user and no longer to everyone. By MosheL, [#1018](https://github.com/everettjf/PocketNT/pull/1018), [#1020](https://github.com/everettjf/PocketNT/pull/1020), [#1026](https://github.com/everettjf/PocketNT/pull/1026).
- **Firefox** finds the version of the graphics driver, which it wants before it draws with an Adreno GPU ([#1034](https://github.com/everettjf/PocketNT/issues/1034)). Mali and PowerVR are not on its list: there it goes on to draw with the processor.
- **Named pipes** keep the permissions that a program gives them ([#1028](https://github.com/everettjf/PocketNT/issues/1028)).
- **Start** closes on a tap beside it also in the first half minute ([#1016](https://github.com/everettjf/PocketNT/issues/1016)).

**Sound**

- **Sound comes sooner**, about 30 ms after the program instead of 90, without clicks when it starts, stops or changes its volume. Programs can also record what the speaker plays. By s32323, [#1015](https://github.com/everettjf/PocketNT/pull/1015).

## 0.5.6

- **On a Mac**, Windows is installed also when PocketNT is in *Applications*. The last step ended with "the drivers could not be added" ([#986](https://github.com/everettjf/PocketNT/issues/986)). Windows that is there already is not touched.
- **LibreOffice in dark colors** shows what is in its windows and menus. It painted them again without end, and other programs may have done the same ([#982](https://github.com/everettjf/PocketNT/issues/982)).
- **Setup on a phone** goes on where the folder *Download* has a file with the name PocketNT, for example an app that was saved without its ending ([#990](https://github.com/everettjf/PocketNT/issues/990), [#954](https://github.com/everettjf/PocketNT/issues/954)).
- **The gamepad on the screen, and any other,** work in games that bring an XInput library of their own (`xinput1_1.dll` to `xinput1_3.dll`), or use `xinput9_1_0.dll`. Such games saw none ([#971](https://github.com/everettjf/PocketNT/issues/971)).

**Sound,** all by sinyuryuu

- **LINE and other programs made with Qt** find the speaker and the microphone ([#976](https://github.com/everettjf/PocketNT/pull/976)).
- **The microphone** has a volume, a mute and a meter of its own; they were the speaker's ([#977](https://github.com/everettjf/PocketNT/pull/977)).
- **Sound at another rate than the phone's**, as in calls, no longer has tones that were not there ([#978](https://github.com/everettjf/PocketNT/pull/978)).

**Programs**

- **Programs from Start see a changed PATH** without a restart of Windows. By asidko, [#945](https://github.com/everettjf/PocketNT/pull/945).
- **Excel, maximized**, leaves no white strip over the taskbar. By asidko, [#955](https://github.com/everettjf/PocketNT/pull/955).
- **UDP**: a datagram that nobody took is told to the next receive, as on Windows, and no longer makes the next send fail. By BIANper, [#961](https://github.com/everettjf/PocketNT/pull/961).
- **Signals between threads** cost less in programs with many threads. By BIANper, [#962](https://github.com/everettjf/PocketNT/pull/962).
- **x64 programs** are faster on some large cores of Arm's, such as the Cortex-X4 and C1-Ultra, where they wait less for memory. By BIANper, [#963](https://github.com/everettjf/PocketNT/pull/963).

## 0.5.5

**Repairs that could not wait**

- **Icons on the desktop are there again** where only their names were left. It happened with a display scaling above 250 %, in all versions ([#895](https://github.com/everettjf/PocketNT/issues/895), [#940](https://github.com/everettjf/PocketNT/issues/940)).
- **Newer phones and tablets of Huawei**: the desktop comes up. It ended at each start, with "Bus error in kernel code" or "setjmp checksum mismatch" in the log. lycoinphanit found the cause, and TC12345bro tried the
  repair on such a phone ([#673](https://github.com/everettjf/PocketNT/issues/673), [#471](https://github.com/everettjf/PocketNT/issues/471), [#941](https://github.com/everettjf/PocketNT/issues/941)).
- **Programs that bring a DLL of Windows for another processor** start: Windows' own is used then ([#705](https://github.com/everettjf/PocketNT/issues/705)).

**Programs**

- **OLE DB and ADO**, by which programs reach databases, are installed. By sinyuryuu, [#924](https://github.com/everettjf/PocketNT/pull/924). A Windows that is there already gets them with *Install Windows again*.
- **Classes for .NET that a program's manifest names** are found. By sinyuryuu, [#921](https://github.com/everettjf/PocketNT/pull/921).
- **Windows that were layered** and are not any more are opaque at once. By sinyuryuu, [#923](https://github.com/everettjf/PocketNT/pull/923).
- Smaller answers that programs count on: the order in which they are shut down ([#920](https://github.com/everettjf/PocketNT/pull/920)), and access to a program's file ([#922](https://github.com/everettjf/PocketNT/pull/922)). By sinyuryuu.
- **Direct3D 9**: shapes that begin between two vertices are drawn from the right place. By LuKazuu, [#926](https://github.com/everettjf/PocketNT/pull/926).
- **Disc images**: one that is mounted from a program is in the drive, and when it cannot be, the reason is said. By LuKazuu, [#938](https://github.com/everettjf/PocketNT/pull/938).

**Phones and touch**

- **The PC keyboard on the screen** can be hidden, and gives its room back. By asidko, [#933](https://github.com/everettjf/PocketNT/pull/933).

**Linux and macOS**

- **When Windows cannot be installed**, setup says why, and keeps a log: `~/Library/Logs/PocketNT/setup.log` on a Mac, beside Windows on Linux ([#917](https://github.com/everettjf/PocketNT/issues/917)).

## 0.5.3

**Programs**

- **Programs that share the screen**, such as a meeting in Edge or Chrome, no longer close the browser: the screen can be shared ([#682](https://github.com/everettjf/PocketNT/issues/682)).
- **Windows speaks**: programs that read a text aloud, and those that only look for a voice, such as EQuake, which ended at once ([#784](https://github.com/everettjf/PocketNT/issues/784)). This adds about 120 MB of files. A Windows that is installed
  already gets them by itself, if the image it came from is still on the phone.
- **32-bit programs**:
  - Old ones with a part that has to be at one address start ([#878](https://github.com/everettjf/PocketNT/issues/878)).
  - Games that bring half of Visual C++ 2005's runtime with them find the other half where it is installed ([#827](https://github.com/everettjf/PocketNT/issues/827)).
  - A program whose windows call each other often has as much room for it as an ARM64 one. It was ended before, as Java's installer was ([#875](https://github.com/everettjf/PocketNT/issues/875)).
- **The end of a stack** is an exception that a program can handle, as in Windows. Before, it was ended without a word.
- **Only the wallpaper, at each start**: a list that Windows keeps could stay empty when the app was ended while it was written, and every program that read it failed ([#913](https://github.com/everettjf/PocketNT/issues/913)).
- **A picture with less memory than it says** no longer ends the program, and no program gets more of one than it has room for. That is where TongdaXin failed ([#736](https://github.com/everettjf/PocketNT/issues/736)).

**Windows and menus**

- **A dialog of a program in a window of its own** is always in sight. It could be outside, and the program waited for an answer to a question nobody saw. By simonpham, [#888](https://github.com/everettjf/PocketNT/pull/888).
- **LINE** no longer has a second title bar, or a white window after it was minimized. By sinyuryuu, [#901](https://github.com/everettjf/PocketNT/pull/901), [#903](https://github.com/everettjf/PocketNT/pull/903).
- **Task Manager's menus** have thin lines between their groups again. By sinyuryuu, [#902](https://github.com/everettjf/PocketNT/pull/902).
- **File Explorer in dark mode**: the buttons of the title bar are in its middle, and there are no white lines at its edges. By JamieJiami, [#898](https://github.com/everettjf/PocketNT/pull/898).
- **Consoles**: a status line that fills the last row stays there. By akhandagrwl-29, [#906](https://github.com/everettjf/PocketNT/pull/906). What is on the screen of a console can be read back by programs; they got nothing before.

**Phones and touch**

- **A gamepad on the screen**: *Keys on the screen* offers one with two sticks, for games that want a controller. Its parts can be moved and made larger. By katsumiryuu, [#865](https://github.com/everettjf/PocketNT/pull/865) ([#737](https://github.com/everettjf/PocketNT/issues/737), [#874](https://github.com/everettjf/PocketNT/issues/874), [#885](https://github.com/everettjf/PocketNT/issues/885)).
- **The keyboard** no longer opens at each tap in programs made with Flutter. By simonpham, [#884](https://github.com/everettjf/PocketNT/pull/884).
- **The setup goes on** on phones that refuse its notification ([#889](https://github.com/everettjf/PocketNT/issues/889)). We could not repeat this one; please tell us whether it works.

**Linux**

- The icons of Windows programs are in the tray ([#861](https://github.com/everettjf/PocketNT/pull/861)), their notifications are shown by the desktop ([#864](https://github.com/everettjf/PocketNT/pull/864)), and *Show in folder* opens the file manager ([#863](https://github.com/everettjf/PocketNT/pull/863)). By andyching168. A file that could run when it is opened is
  only shown in its folder.

## 0.5.2

**Graphics**

- **Direct3D 9 is drawn by the phone's GPU**, not by the processor any more, for ARM64, x64 and 32-bit programs. Most games from before 2010 use it.
- **Direct3D 11 and OpenGL draw up to three times as many things** in the same time: commands are sent while the program goes on, and what is set already is not sent again. By Tapo4ku4D, [#790](https://github.com/everettjf/PocketNT/pull/790).
- **OpenGL programs start faster** the second time: their compiled shaders are kept. By Tapo4ku4D, [#789](https://github.com/everettjf/PocketNT/pull/789).
- **x64 programs** draw faster, since the drivers for graphics and sound they use need no translation. By Tapo4ku4D, [#791](https://github.com/everettjf/PocketNT/pull/791).
- **Another Vulkan driver** than the phone's, such as Turnip for Adreno, can be imported and chosen in the settings. One that crashes is given up by itself. By Azer-Tea, [#848](https://github.com/everettjf/PocketNT/pull/848).
- **Vulkan for Windows programs** draws in windows. It is not finished, and off unless `POCKETNT_VULKAN=1` is set. By Azer-Tea, [#849](https://github.com/everettjf/PocketNT/pull/849).
- **A game goes on** when the GPU's driver crashes at one of its shaders, as some Mali drivers do ([#404](https://github.com/everettjf/PocketNT/issues/404)).
- **The screen's own frame rate** is used, such as 120 a second, and there is no black bar beside the camera. By dragonx943, [#851](https://github.com/everettjf/PocketNT/pull/851).

**Phones, touch and keyboards**

- **Huawei phones**: the desktop no longer ends with `setjmp checksum mismatch` ([#471](https://github.com/everettjf/PocketNT/issues/471), [#673](https://github.com/everettjf/PocketNT/issues/673)). We have no such phone; please tell us whether it works.
- **Chinese with a keyboard with keys** on input methods that show what is typed in a field of their own, such as Huawei's ([#678](https://github.com/everettjf/PocketNT/issues/678)).
- **Programs that ask for touch devices**, such as Unity games, get an answer ([#488](https://github.com/everettjf/PocketNT/issues/488)).
- **The virtual mouse's pointer** shows when a program is busy. By henryz78, [#854](https://github.com/everettjf/PocketNT/pull/854).
- **.NET Framework for x64 programs** is offered to a Windows that was installed with a PocketNT before 0.2.6 ([#654](https://github.com/everettjf/PocketNT/issues/654)).

**Network**

- **Remote Desktop and other programs with a protocol of their own over UDP** no longer freeze after a minute or lose what comes at once. By BIANper, [#876](https://github.com/everettjf/PocketNT/pull/876).

**Linux**

- An icon in the tray hides and shows the window ([#857](https://github.com/everettjf/PocketNT/pull/857)), Chinese, Japanese and Korean have their letters on Fedora ([#853](https://github.com/everettjf/PocketNT/pull/853)), and programs with many files no longer run out of them ([#855](https://github.com/everettjf/PocketNT/pull/855)). By andyching168.
- Programs are told the real size of the graphics card's memory ([#856](https://github.com/everettjf/PocketNT/issues/856)).

## 0.5.1

**Files and network**

- **Files that are written over are cut off again.** A shorter text saved over a longer one kept the end of the old one, in Notepad++ and others. If you use an older version, please update. By VdanielVPL, [#748](https://github.com/everettjf/PocketNT/pull/748).
- **`git clone` over HTTPS** no longer fails now and then: a program that read from a pipe could get the beginning of the next message with the one it was waiting for.
- **The download service, WMI and the service behind administrator prompts** no longer end five minutes after the start. By sinyuryuu, [#779](https://github.com/everettjf/PocketNT/pull/779).
- **WPS Office for ARM64** starts again. By gggame2, [#761](https://github.com/everettjf/PocketNT/pull/761) ([#667](https://github.com/everettjf/PocketNT/issues/667)).
- **Pages in Edge** no longer take 20 to 50 seconds now and then: Windows' list of root certificates was made again each time, and Edge closed its connections. By sinyuryuu, [#835](https://github.com/everettjf/PocketNT/pull/835).

**Desktop and windows**

- **Edge's menus are seen again**, those of a right click and of the "…" button, and full-screen video no longer shows the desktop. By sinyuryuu, [#729](https://github.com/everettjf/PocketNT/pull/729) ([#703](https://github.com/everettjf/PocketNT/issues/703), [#704](https://github.com/everettjf/PocketNT/issues/704)).
- **A window that is dragged to an edge** of the screen gets half of it, or all at the top. By henryz78, [#799](https://github.com/everettjf/PocketNT/pull/799) ([#464](https://github.com/everettjf/PocketNT/issues/464)).
- **Icons on the desktop** stay where they were put, after *Refresh* and after a start. By VdanielVPL, [#814](https://github.com/everettjf/PocketNT/pull/814) ([#725](https://github.com/everettjf/PocketNT/issues/725)).
- **Scroll bars** take the mouse in File Explorer's tree and in most programs ([#730](https://github.com/everettjf/PocketNT/pull/730), [#702](https://github.com/everettjf/PocketNT/issues/702)); headers of lists no longer repeat while scrolling ([#732](https://github.com/everettjf/PocketNT/pull/732)); group boxes have no lines too many ([#733](https://github.com/everettjf/PocketNT/pull/733)); lists no longer
  flash empty under the mouse ([#793](https://github.com/everettjf/PocketNT/pull/793)). By sinyuryuu.
- **Tooltips** come when the mouse rests on a button, and where it is. By asidko, [#753](https://github.com/everettjf/PocketNT/pull/753), and sinyuryuu, [#731](https://github.com/everettjf/PocketNT/pull/731).
- **Restart** no longer ends with "Windows stopped". By VdanielVPL, [#828](https://github.com/everettjf/PocketNT/pull/828).
- **AnyDesk's window** opens. By asidko, [#816](https://github.com/everettjf/PocketNT/pull/816) ([#751](https://github.com/everettjf/PocketNT/issues/751)).
- **Task Manager closes at once**, and it and File Explorer no longer wait 40 seconds now and then. By sinyuryuu, [#837](https://github.com/everettjf/PocketNT/pull/837), [#840](https://github.com/everettjf/PocketNT/pull/840).

**Phones, touch and keyboards**

- **File Explorer and Task Manager open on Exynos phones** that do not tell the speed of their counter. By asidko, [#815](https://github.com/everettjf/PocketNT/pull/815) ([#706](https://github.com/everettjf/PocketNT/issues/706), [#797](https://github.com/everettjf/PocketNT/issues/797)).
- **Keyboards of several languages**: choose them in the menu, and switch with Alt+Shift, or Ctrl+Shift, on a keyboard with keys. By MosheL, [#721](https://github.com/everettjf/PocketNT/pull/721).
- **The phone is a keyboard and touchpad** while Windows is on an external display. By felix021, [#741](https://github.com/everettjf/PocketNT/pull/741).
- **Windows goes on when its display goes away**, as that of Phone Link does when the computer disconnects. By sinyuryuu, [#838](https://github.com/everettjf/PocketNT/pull/838).
- **Two-finger scrolling** goes on when one finger is lifted; in pointer mode, two resting fingers drag. A tap with three fingers can open the menu, if you turn that on. By BunnHack, [#775](https://github.com/everettjf/PocketNT/pull/775).

**Graphics and sound**

- **Direct3D 9 fills the screen** in full-screen games whose window was somewhere else.
- **On Adreno**: reflections and parts that are cut off at a plane are right ([#830](https://github.com/everettjf/PocketNT/pull/830)), and textures with three numbers no longer end the GPU's process ([#801](https://github.com/everettjf/PocketNT/pull/801)). By asidko.
- **GZDoom** starts ([#829](https://github.com/everettjf/PocketNT/pull/829)), and **PPSSPP's** menu has its text ([#798](https://github.com/everettjf/PocketNT/pull/798)). By asidko.
- **Games no longer wait for the GPU** after each frame. By asidko, [#774](https://github.com/everettjf/PocketNT/pull/774).
- **Compressed textures** are unpacked up to 13 times as fast on GPUs that do not have them, such as many Mali. By Tapo4ku4D, [#755](https://github.com/everettjf/PocketNT/pull/755).
- **Sound** stutters less in translated programs, and programs can share video pictures between devices. By BunnHack, [#710](https://github.com/everettjf/PocketNT/pull/710).

**Speed and memory**

- **Less memory**: the desktop needs some 20 MB less and File Explorer 44 MB less on a large screen. By asidko, [#813](https://github.com/everettjf/PocketNT/pull/813), [#778](https://github.com/everettjf/PocketNT/pull/778).
- **The desktop's icons come 0.8 seconds sooner.** By asidko, [#802](https://github.com/everettjf/PocketNT/pull/802).
- **Phones with older processors** (ARMv8.0) are faster with x64 and 32-bit programs, and CPU-Z sees the GPU. By BunnHack, [#762](https://github.com/everettjf/PocketNT/pull/762).
- **Long videos in Edge** no longer end with "Out of Memory". By sinyuryuu, [#734](https://github.com/everettjf/PocketNT/pull/734).

**Programs that crashed or hung**

- After a thread was ended by force ([#817](https://github.com/everettjf/PocketNT/pull/817)), when a new thread was suspended ([#824](https://github.com/everettjf/PocketNT/pull/824)), and with a wrong thread address on Linux before 4.7 ([#812](https://github.com/everettjf/PocketNT/pull/812)). Threads that wait for the GPU let others in ([#825](https://github.com/everettjf/PocketNT/pull/825)). By asidko.
- Who waits for something gets it, not who asks again at once: Citrix Workspace stopped at "Starting" ([#839](https://github.com/everettjf/PocketNT/pull/839)). Programs can ask how many processes, threads and handles there are ([#836](https://github.com/everettjf/PocketNT/pull/836)). By sinyuryuu.
- Errors of Android while reading files are looked at in more places, and two more calls of Windows are there. By BaranBey1331, [#742](https://github.com/everettjf/PocketNT/pull/742), [#743](https://github.com/everettjf/PocketNT/pull/743), [#744](https://github.com/everettjf/PocketNT/pull/744), [#745](https://github.com/everettjf/PocketNT/pull/745), [#746](https://github.com/everettjf/PocketNT/pull/746).

## 0.5.0

- **On a Mac with an Apple chip (beta)**, the Windows desktop runs in a window, with sound and the Mac's GPU, and `cmd.exe`, PowerShell and other console programs run in the terminal ([docs/macos.md](docs/macos.md)).
- **On Linux (beta)**, too, on ARM64 and x64, both without a virtual machine and without root ([docs/linux.md](docs/linux.md), [#247](https://github.com/everettjf/PocketNT/issues/247)). On x64, programs for x64 and 32-bit programs run on the processor itself.
- **On a computer, too, PocketNT says when there is a new version**, at most once a day, and opens its page if you want it. It can be turned off.
- **Geometry shaders and stream output** are right on more GPUs: Mali lost most of what a shader wrote to a second stream, and PowerVR has one stream only.
- **OpenGL** converts matrices of every size into each other, without which Godot showed nothing of its scenes.
- **Folders with many files** are faster where a program asks for one file at a time, as `xcopy` and installers do.
- **File Explorer opened right after the start** of Windows no longer says now and then that a token does not exist.
- **A sentence or password that comes at once**, from an input method or a password manager, keeps its capitals and signs: `from Windows, 1!` could become `from WindoWs, 11`.
- **Console programs no longer end at random**: a request to the console could be read wrongly, depending on what was in memory before. Installers that start many of them were hit most.
- **Programs hear of changes in the registry**, those of other programs too. Google Chrome's installer could fail with error 1603 without that.
- **`copy *.txt`** and other names with wildcards work in every program.
- **Message boxes** of PocketNT are as large as the rest of the desktop.
- **A monitor** is among the devices, with its size: DB Browser for SQLite and others look for it.
- **Installers can add signed drivers** to Windows' driver store, so those that bring one go on. The drivers themselves do not run. By sinyuryuu, [#686](https://github.com/everettjf/PocketNT/pull/686) and [#687](https://github.com/everettjf/PocketNT/pull/687).
- **Pipes that are not to wait** (`PIPE_NOWAIT`) no longer do: the installer of WeCom stopped at that before its window came ([#684](https://github.com/everettjf/PocketNT/issues/684)).

## 0.3.3

- **File Explorer opens again.** In 0.3.2 it ended at once in most cases: it asked how the battery is, and got an answer that was already gone ([#691](https://github.com/everettjf/PocketNT/issues/691)).

## 0.3.2

- **Names in every alphabet.** `żółć.txt` and `ŻÓŁĆ.txt` are the same file, as on Windows. The same goes for the registry and other names. By VdanielVPL, [#567](https://github.com/everettjf/PocketNT/pull/567), and faster by BaranBey1331, [#560](https://github.com/everettjf/PocketNT/pull/560).
- **Sleep** pauses all of Windows while you do something else: from the menu or the notification, or by itself after a time that you set (off by default). By felix021, [#565](https://github.com/everettjf/PocketNT/pull/565).
- **Scale and resolution** change at once, without starting Windows anew. By felix021, [#554](https://github.com/everettjf/PocketNT/pull/554).
- **A tap into a Command Prompt** or another console brings up the keyboard ([#612](https://github.com/everettjf/PocketNT/issues/612)).
- **Games that turn the view with the mouse** no longer stop at the edge of the screen: PocketNT takes the mouse from Android while a game holds it, and gives it back afterwards. A pointer that a program hides is hidden, so that there are not two ([#621](https://github.com/everettjf/PocketNT/issues/621)).
- **Tools that watch the mouse** (low-level mouse hooks) see its moves, buttons and wheel, and can keep them from others ([#625](https://github.com/everettjf/PocketNT/issues/625)).
- **A window hears that it lost the mouse** also when Windows takes it, for a menu or to move the window. Edge's pages could stop taking clicks before. By sinyuryuu,
  [#638](https://github.com/everettjf/PocketNT/pull/638).
- **Less work for the processor.** Of a window that Edge and others draw through DirectComposition, only the part that has changed is drawn again, and a
  program that asks for the display's rate gets it, where it drew hundreds of frames before that nobody saw. By BIANper, [#643](https://github.com/everettjf/PocketNT/pull/643). A window of its own is
  not drawn while it is behind Android's Home screen, [#642](https://github.com/everettjf/PocketNT/pull/642).
- **Maximized windows** of programs that draw their own frame, such as many made with Electron, end above the taskbar, and so do the icons on the desktop ([#624](https://github.com/everettjf/PocketNT/issues/624)).
- **Open programs go on when the network changes**: they hear of another Wi-Fi, of mobile data and of a VPN that comes or goes, look their names up again and connect
  anew. Before, a browser stayed without a network until PocketNT was started again ([#546](https://github.com/everettjf/PocketNT/issues/546)).
- **Windows within a window** open in older programs, such as those made with Visual Basic 6: they stopped with "Out of memory"
  ([#598](https://github.com/everettjf/PocketNT/issues/598)).
- **Direct3D feature level 11.1**, which games made with Unity 2022.3 and later ask for: logic operations, and pixel shaders that draw to no target with several samples
  ([#609](https://github.com/everettjf/PocketNT/issues/609)). On Mali GPUs that cannot write to buffers from a vertex shader such writes are left out.
- **The taskbar's icons can be in the middle**, and Start opens there: right-click the taskbar, or keep a finger on it, and choose *Icons in the middle*
  ([#606](https://github.com/everettjf/PocketNT/issues/606)).
- **System Protection** opens without an error and shows that it is off ([#525](https://github.com/everettjf/PocketNT/issues/525)).
- **A small picture can fill the whole screen**: *Display* → *Stretch the picture over the whole screen*, for games in 640 x 480 and the like. Off by
  default ([#622](https://github.com/everettjf/PocketNT/issues/622)).
- **The mouse on the screen has a button for the keyboard** ([#629](https://github.com/everettjf/PocketNT/issues/629)).
- **Programs made with Flutter no longer close after about 15 seconds**, FlClash among them ([#631](https://github.com/everettjf/PocketNT/issues/631)).
- **x64 and 32-bit programs start faster from the second time on.** Windows keeps the translated code of a program when it ends, and now that works here:
  a video player shows its first picture after 1.1 seconds instead of 2.7, on a Pixel 6. It needs some megabytes for each program, in `C:\Windows\XtaCache`.
- **32-bit programs are faster on processors before ARMv8.4**, such as the Pixel 6's: a kind of memory access that stopped them up to 430,000 times a second no longer
  does. Douyin is one of them ([#627](https://github.com/everettjf/PocketNT/issues/627)).
- **Programs that read the windows of others** through UI Automation, as screen readers and many tools do, get an answer for each. Before, it failed about
  every third time, and could close the program that asked: Soda Music was one ([#627](https://github.com/everettjf/PocketNT/issues/627)).
- **x64 programs no longer close at their start** once in a while: a thread that began at the wrong moment got no place for its x64 state.
- **Programs with many threads** lose less time where these wait for each other.
- **Moving wallpapers** work, with Lume for example: programs that put a window behind the desktop's icons no longer turn the desktop black
  ([#508](https://github.com/everettjf/PocketNT/issues/508)).
- **A program that puts a window into itself** gets an error. Before, it took all of Windows with it, and PocketNT closed
  ([#636](https://github.com/everettjf/PocketNT/issues/636), [#639](https://github.com/everettjf/PocketNT/issues/639)).
- **Letters from the on-screen keyboard** are the keys of the layout to programs that look at keys, and not only characters.
- **Esc on a keyboard** does not count as Android's Back ([#620](https://github.com/everettjf/PocketNT/issues/620)).
- **The computer's name** can be changed, for example by `Rename-Computer` in PowerShell. It counts from the next start on ([#618](https://github.com/everettjf/PocketNT/issues/618)).
- **The form for a report** opens in the browser, since GitHub's app leaves its questions out ([#566](https://github.com/everettjf/PocketNT/issues/566)).
- **32-bit programs that start many threads** no longer run out of memory after some 1800 of them. By asidko, [#579](https://github.com/everettjf/PocketNT/pull/579).
- **Sockets close when the program closes them**, also while one of its threads waits. By asidko, [#588](https://github.com/everettjf/PocketNT/pull/588).
- **Scrolling and moving**: no strip of old text at the edge, no tearing while a window is dragged, and no background is missing in windows that are larger than the screen ([#440](https://github.com/everettjf/PocketNT/issues/440)). By asidko, [#589](https://github.com/everettjf/PocketNT/pull/589), [#553](https://github.com/everettjf/PocketNT/pull/553) and [#550](https://github.com/everettjf/PocketNT/pull/550).
- **Menus** of dark programs are dark, and large pictures beside their items fit. Timers go on while a menu is open. By asidko, [#586](https://github.com/everettjf/PocketNT/pull/586) and [#558](https://github.com/everettjf/PocketNT/pull/558).
- **Task Manager shows the GPU**, with its memory and an estimate of how busy it is, and what the phone's memory is used for. Programs start with less work, too. By BunnHack,
  [#655](https://github.com/everettjf/PocketNT/pull/655).
- **A keyboard with all the keys of a PC**, *PC keyboard* in the menu: Ctrl, Alt, Win, F1 to F12, shortcuts and what was copied before. Android's keyboard stays the one that
  opens by itself. By felix021, [#531](https://github.com/everettjf/PocketNT/pull/531).
- **The display is remembered for portrait and for landscape** on its own, and the desktop can end above the keyboard while you type: *Display* → *Desktop height for typing*.
  By felix021, [#530](https://github.com/everettjf/PocketNT/pull/530).
- **Room at both edges in landscape**, for screens with a camera or round corners there: *Display*. Off by default. By felix021, [#527](https://github.com/everettjf/PocketNT/pull/527).
- **CD and DVD drives on USB**, as drive E:, from the menu while one is connected. By BaranBey1331, [#125](https://github.com/everettjf/PocketNT/pull/125). We have no such drive, so this is new and
  untested: tell us how it goes ([#124](https://github.com/everettjf/PocketNT/issues/124)).
- **Remote Desktop takes what is typed on Android's keyboard**, Chinese as well. By BIANper, [#665](https://github.com/everettjf/PocketNT/pull/665) and [#670](https://github.com/everettjf/PocketNT/pull/670).
- **Icons on the desktop stay where they are** after a restart, for each size of the screen, and never lie on each other ([#651](https://github.com/everettjf/PocketNT/issues/651)). By henryz78, [#671](https://github.com/everettjf/PocketNT/pull/671).
- **More icons next to the clock** than fit are behind an arrow, as in Windows 11. By henryz78, [#669](https://github.com/everettjf/PocketNT/pull/669).
- **Text is no longer missing** in Direct3D programs on GPUs without a certain format of textures. By asidko, [#672](https://github.com/everettjf/PocketNT/pull/672).
- **Citrix Workspace** and others: the folders that every Windows has are there, a program's service no longer holds up the start for two minutes, and two questions of
  programs get their answer. By sinyuryuu, [#674](https://github.com/everettjf/PocketNT/pull/674), [#675](https://github.com/everettjf/PocketNT/pull/675), [#676](https://github.com/everettjf/PocketNT/pull/676) and [#677](https://github.com/everettjf/PocketNT/pull/677).
- **OpenGL**: structures without a name in shaders, textures with signed 16-bit numbers, and how many pixel formats there are ([#661](https://github.com/everettjf/PocketNT/issues/661)).
- **32-bit programs learn where the taskbar is** each time they ask.
- **Two calls that draw a window's frame or title anew** do so, where they were unknown before ([#656](https://github.com/everettjf/PocketNT/issues/656)).
- For developers: more of the Vulkan driver, by BaranBey1331, [#663](https://github.com/everettjf/PocketNT/pull/663) and [#374](https://github.com/everettjf/PocketNT/pull/374). Programs do not find it yet, as it cannot show a picture in a window.
- **Installers** show no stray line across their first and last page. By asidko, [#615](https://github.com/everettjf/PocketNT/pull/615).
- **Programs that ask who is logged on** no longer get the error 0x80070520. By asidko, [#593](https://github.com/everettjf/PocketNT/pull/593).
- **A program whose service crashes** gets an error instead of waiting forever. By asidko, [#616](https://github.com/everettjf/PocketNT/pull/616).
- **Device Manager** has its list of devices again ([#568](https://github.com/everettjf/PocketNT/issues/568)), and `pnputil` and programs that look for devices find the same ones. By asidko, [#551](https://github.com/everettjf/PocketNT/pull/551) and [#599](https://github.com/everettjf/PocketNT/pull/599).
- **The times of programs that have ended** are kept, for PowerShell and others. By asidko, [#596](https://github.com/everettjf/PocketNT/pull/596).
- **A crash** when a program queues a call for a thread that is just starting. By asidko, [#603](https://github.com/everettjf/PocketNT/pull/603).
- **Windows that let others shine through** cost half the time on small processor cores ([#557](https://github.com/everettjf/PocketNT/pull/557)), and several questions of programs get the right answer ([#561](https://github.com/everettjf/PocketNT/pull/561), [#562](https://github.com/everettjf/PocketNT/pull/562), [#563](https://github.com/everettjf/PocketNT/pull/563), [#569](https://github.com/everettjf/PocketNT/pull/569), [#570](https://github.com/everettjf/PocketNT/pull/570), [#571](https://github.com/everettjf/PocketNT/pull/571), [#572](https://github.com/everettjf/PocketNT/pull/572)). By BaranBey1331.
- **32-bit programs that write code** and ask for the protection 0x60000080 are not refused ([#610](https://github.com/everettjf/PocketNT/issues/610)).

## 0.3.1

- **Torn pictures in programs that draw with Direct3D 11**, OpenTTD for one, whenever the window's width was no multiple of 8 ([#611](https://github.com/everettjf/PocketNT/issues/611)). It was so on every phone.

## 0.3.0

- **OpenGL up to 3.3**, for ARM64, x64 and 32-bit programs, drawn by the phone's GPU. Windows itself brings only version 1.1, and most games and many programs with 3D ask for more: SuperTuxKart, Luanti, Teeworlds and mGBA run ([#310](https://github.com/everettjf/PocketNT/issues/310), [#311](https://github.com/everettjf/PocketNT/issues/311), [#332](https://github.com/everettjf/PocketNT/issues/332), [#303](https://github.com/everettjf/PocketNT/issues/303)).
- **Game controllers** ([#353](https://github.com/everettjf/PocketNT/issues/353)): what is connected to the phone, by Bluetooth or USB, is an Xbox 360 controller to Windows, for games with XInput, DirectInput or raw input. Up to four, with their motors, and they can come and go while a game runs.
- **Direct3D 11 on Mali**: pictures with geometry shaders are right, and what a program cuts off at a plane of its own (clip distances) is cut off.
- **Programs that ask at their start whether there is a network** no longer hear "no" in the first second after Windows started.
- **After an update the desktop could stay black, or without its taskbar**, until one left the app and came back.
- **Text that is turned**, as on the axes of charts or a label at 90 degrees in MetaTrader 5, was drawn from left to right.
- **Windows that a program makes maximized** before it shows them, as VEGAS Pro may, were a small strip at the corner ([#512](https://github.com/everettjf/PocketNT/issues/512)), and went back to the wrong size when they were restored.
- **The taskbar goes on when a program hangs.** By asidko, [#534](https://github.com/everettjf/PocketNT/pull/534).
- **Services can be installed again** after an installer deleted them, without starting Windows anew. By asidko, [#545](https://github.com/everettjf/PocketNT/pull/545).
- **Task Manager opens each time.** It often ended before its window came, and then did so until Windows was started anew. By asidko, [#585](https://github.com/everettjf/PocketNT/pull/585) and [#591](https://github.com/everettjf/PocketNT/pull/591).
- **Steam**: no more messages at its start about missing files such as MSVCR120.dll ([#449](https://github.com/everettjf/PocketNT/issues/449)), its sign-in window is whole on screens with a high DPI ([#451](https://github.com/everettjf/PocketNT/issues/451)), and it ends when that window is closed, so that it can be started again. By asidko, [#576](https://github.com/everettjf/PocketNT/pull/576), [#578](https://github.com/everettjf/PocketNT/pull/578) and [#580](https://github.com/everettjf/PocketNT/pull/580).
- **Office 2016 installs, and Word 2016 opens.** As with other versions, editing needs an activation, which does not work in PocketNT. By asidko, [#556](https://github.com/everettjf/PocketNT/pull/556), [#573](https://github.com/everettjf/PocketNT/pull/573) and [#584](https://github.com/everettjf/PocketNT/pull/584).
- **Icons on the desktop** come and go with their files, without F5. By asidko, [#595](https://github.com/everettjf/PocketNT/pull/595).
- **An open menu closes when a message comes up**, instead of covering it. By asidko, [#590](https://github.com/everettjf/PocketNT/pull/590).
- **Windows' RPC service no longer ends** when a program is closed in the middle of a call. By asidko, [#587](https://github.com/everettjf/PocketNT/pull/587).

## 0.2.13

- **Task Manager shows how busy the processor is**, in all and for each program. The column often said 0 %, depending on which programs ran ([#238](https://github.com/everettjf/PocketNT/issues/238)).
- **Less memory** ([#517](https://github.com/everettjf/PocketNT/issues/517)): each process kept a list of everything in the registry, and read all changes since Windows was installed when it started. With much installed, a small process now takes 8 MB of its own instead of 35, and starts in half the time.
- **Direct3D 11 on Mali**: what a program draws from vertices that the GPU wrote before (stream output) is no longer missing.
- **TongdaXin (通达信)** draws its sign-in window ([#518](https://github.com/everettjf/PocketNT/issues/518)). Its parts are in the wrong places as long as Windows is enlarged: set *Scale* to 100 % in the display settings for it.
- **Faster drawing** of windows, pictures and text, above all on the way to the screen. By BaranBey1331, [#522](https://github.com/everettjf/PocketNT/pull/522), [#524](https://github.com/everettjf/PocketNT/pull/524) and [#526](https://github.com/everettjf/PocketNT/pull/526).
- **Programs that start another one asleep and wake it later**, as launchers do, no longer wait for ever. By Azer-Tea, [#528](https://github.com/everettjf/PocketNT/pull/528).
- **Programs that ask whether a debugger is attached to the system** get an answer. By BaranBey1331, [#523](https://github.com/everettjf/PocketNT/pull/523).

## 0.2.12

- **Word, Excel and PowerPoint open documents**, to read and print them: Microsoft 365 Apps for enterprise, in Microsoft's viewer mode, which needs no license. Editing is not possible, since Windows' license service does not run in PocketNT.
  [How to install it](https://github.com/everettjf/PocketNT/blob/main/docs/programs.md#microsoft-office). By asidko, [#480](https://github.com/everettjf/PocketNT/pull/480).
- **More programs with new windows of Windows' own kind** draw and scroll: most of `Windows.UI.Composition` works, and programs with a `DispatcherQueue` no longer freeze. By asidko, in the same pull request.
- **An external screen**: PocketNT can fill it while the phone becomes its touchpad, and the picture can be scaled to fill a screen of another shape. By KhanhNguyen9872, [#500](https://github.com/everettjf/PocketNT/pull/500). We have no such screen here to try it with.
- **PowerShell finds commands that are typed with their extension**, such as `cmd.exe` or `script.ps1`. Masks such as `*.` find the same names as on Windows, too ([#514](https://github.com/everettjf/PocketNT/issues/514)).
- **Tasks can be made, listed and deleted** with `schtasks` and by installers that make one, as those of Office 2016 do: the Task Scheduler starts when a program asks for it ([#302](https://github.com/everettjf/PocketNT/issues/302)). **Not yet: a task does not run** when its time comes.
- **x64 and 32-bit programs that hung for good**: some of their locked instructions did not work at addresses that are not aligned. By voersumohaymon-rgb, [#516](https://github.com/everettjf/PocketNT/pull/516).
- **Scripts that look for administrator rights in `whoami /groups`** find them ([#442](https://github.com/everettjf/PocketNT/issues/442)).
- **Installers that show their progress in the taskbar** no longer end with "Runtime error 229" ([#511](https://github.com/everettjf/PocketNT/issues/511)).
- **Weixin and Ren'Py start**: a lock that is taken twice, and the code page that a program names in its manifest. By BunnHack, [#497](https://github.com/everettjf/PocketNT/pull/497).
- **The first click on a window that just opened** counts, and a program no longer ends when two of its threads change the same memory. By asidko, [#487](https://github.com/everettjf/PocketNT/pull/487).
- **Direct3D**: clearing a part of a picture no longer wipes what was drawn after it, and two faults of Adreno's driver 512.615 are worked around. By asidko, [#486](https://github.com/everettjf/PocketNT/pull/486).
- **ShareX's capture opens without a white flash**, as do other windows that bring their own picture.
- **Google's updater and other programs that hand a pipe to a child** no longer try to connect for ever.
- **Faster drawing** of half transparent pictures. By BaranBey1331, [#513](https://github.com/everettjf/PocketNT/pull/513).
- **For tablets with HarmonyOS**: another repair on the way to the desktop ([#471](https://github.com/everettjf/PocketNT/issues/471)). By BaranBey1331, [#490](https://github.com/everettjf/PocketNT/pull/490). Programs also get more answers about the system, their priorities and their files, by the same author: [#492](https://github.com/everettjf/PocketNT/pull/492), [#493](https://github.com/everettjf/PocketNT/pull/493), [#494](https://github.com/everettjf/PocketNT/pull/494).
- **Not fixed yet**: Task Manager still shows 0 % for the processor ([#238](https://github.com/everettjf/PocketNT/issues/238)). What it asks the system for is right; why it shows nothing of it is not found yet.

## 0.2.11

- **x64 and 32-bit programs that ended at random** with an access violation (0xC0000005): when several threads wrote at the same moment to memory that also holds translated code, as programs that make their own code while they run do, one of the writes was refused
  ([#416](https://github.com/everettjf/PocketNT/issues/416)).
- **The part for 32-bit programs can be added again** to a Windows that was installed without it. Since 0.2.6 this always failed with "the download did not arrive whole", in English, Chinese and Spanish ([#438](https://github.com/everettjf/PocketNT/issues/438)).
- **A quicker start** on phones where Windows' update services kept starting and failing, and those services stay off for good. By ringnow, [#424](https://github.com/everettjf/PocketNT/pull/424).
- **Edge could hang for good** after a new tab was opened, and other programs that hand things to a process that just ended. By sinyuryuu, [#444](https://github.com/everettjf/PocketNT/pull/444).
- **Programs know that there is a network**: some were told that there is none, and did not even try. Network cards have a hardware address, too. By sinyuryuu, [#439](https://github.com/everettjf/PocketNT/pull/439) and [#419](https://github.com/everettjf/PocketNT/pull/419).
- **Windows that draw their own title bar** jumped when they were dragged, and a tap on the bar held the mouse. By sinyuryuu, [#420](https://github.com/everettjf/PocketNT/pull/420).
- **LINE sends and gets messages**: programs can ask when the user was last there, and whether a file is the one that a process runs. By sinyuryuu, [#415](https://github.com/everettjf/PocketNT/pull/415) and [#418](https://github.com/everettjf/PocketNT/pull/418).
- **Programs that listen to all keys** (`WH_KEYBOARD_LL`) get those that go to their own windows, also from Android's keyboard; remote desktops and shortcuts need it. By ringnow, [#423](https://github.com/everettjf/PocketNT/pull/423).
- **Less work while nothing happens**: a signal wakes only the threads that wait for it. By ringnow, [#425](https://github.com/everettjf/PocketNT/pull/425).
- **Services of programs that depend on Windows' own drivers** can start, and a wrong way to set a window's pointers is refused as on Windows. By ringnow, [#422](https://github.com/everettjf/PocketNT/pull/422) and [#421](https://github.com/everettjf/PocketNT/pull/421).
- **Start opens what it finds.** After a program was installed, Enter in the search could say that Windows cannot find it, although it was in the list.
- **Videos in PotPlayer are no longer green**, nor in other players that hand pictures to the graphics card as decoders make them (NV12)
  ([#429](https://github.com/everettjf/PocketNT/issues/429)). A picture that a program wants shown as it is, not stretched to its window, is shown like that.
- **Device Manager and Computer Management open** instead of ending with the error 0xC015000F, and so do other programs that use a style of their own
  for some of their windows. The list of devices is still empty ([#450](https://github.com/everettjf/PocketNT/issues/450)).
- **Not fixed yet**: Task Manager still shows 0 % for the processor most of the time ([#238](https://github.com/everettjf/PocketNT/issues/238)). The counters that it asks for are right now, and other programs that read them get true values; what Task Manager misses is not known yet.
- **WordCraft and other programs that draw frame by frame no longer freeze** after their first picture
  ([#447](https://github.com/everettjf/PocketNT/issues/447)), and take what is typed with Android's keyboard.
- **ShareX captures a region** of the screen, and windows without a picture of their own have a title bar that is not transparent
  ([#367](https://github.com/everettjf/PocketNT/issues/367)).
- **More programs open web pages**: those that ask Windows to "open" a link by that word got an error when no browser had been chosen. Geekbench 7
  could not show its results for that reason ([#411](https://github.com/everettjf/PocketNT/issues/411)).
- **Folders of Windows and of programs belong to the system**, as programs expect that check it before they install a service there: Argus' privileged
  service works ([#435](https://github.com/everettjf/PocketNT/issues/435)).
- **Lists and texts have their scroll bars**: windows drawn in Windows' present style showed an empty strip in their place, and programs that asked where a
  scroll bar stands got no answer, so that MetaTrader 5 and others did not scroll as they should
  ([#242](https://github.com/everettjf/PocketNT/issues/242)). They are dark in dark programs.
- **Another taskbar can take the place of PocketNT's**, without the two flickering ([#408](https://github.com/everettjf/PocketNT/issues/408),
  [#452](https://github.com/everettjf/PocketNT/issues/452)). Ours comes back when the program with the other one ends.
- **Minimized windows leave no small title bars** at the bottom of the screen ([#396](https://github.com/everettjf/PocketNT/issues/396)), and dialogs open within the
  screen, also when it is upright.
- **Scripts see that they are run by an administrator**, whichever of the usual ways they ask (`fltmc`, `fsutil dirty query`, `reg query HKU\S-1-5-19`), and
  that they are not when they were started without those rights ([#442](https://github.com/everettjf/PocketNT/issues/442)).
- **Run without administrator rights in Start**: hold a program, or click it with the right button
  ([#412](https://github.com/everettjf/PocketNT/issues/412)).
- **Laragon works**, with Apache and PHP, and its pages open in Edge ([#452](https://github.com/everettjf/PocketNT/issues/452)). It stood still after its start, as other programs made with Lazarus could,
  since it was told only once that there is something to do. **Apache for Windows** answered one request and no more, or waited for a browser that had
  connected ahead.
- **x64 and 32-bit programs that still ended at random** on phones with Linux 5.10, as those with a Snapdragon 8+ Gen 1 or a Dimensity 8000, and
  32-bit programs such as Telegram on any phone. By asidko, [#467](https://github.com/everettjf/PocketNT/pull/467) and [#465](https://github.com/everettjf/PocketNT/pull/465).
- **Icons next to the clock** are back: programs that go on there after they are closed, such as KeePassXC and Steam, were out of reach, and their
  notifications were not shown ([#457](https://github.com/everettjf/PocketNT/issues/457)). By asidko, [#460](https://github.com/everettjf/PocketNT/pull/460), which also keeps the processor's counters right for programs that watch them for long.
- **Telegram's installer and others made with a recent Inno Setup** open. By asidko, [#462](https://github.com/everettjf/PocketNT/pull/462).
- **Files can be moved between C: and D:**, and **32-bit programs open `.msi` files**. By asidko, [#459](https://github.com/everettjf/PocketNT/pull/459) and [#470](https://github.com/everettjf/PocketNT/pull/470).
- **Our taskbar takes its room back** when a program with its own one has ended ([#408](https://github.com/everettjf/PocketNT/issues/408)). By asidko, [#466](https://github.com/everettjf/PocketNT/pull/466).
- **The pointer no longer flickers with *Mouse and trackpad for Windows only***: the app took the mouse and let it go again, without end, on some phones
  ([#468](https://github.com/everettjf/PocketNT/issues/468)).
- **The desktop does not wait a minute** for a service of Windows that has ended, as on a phone with an Exynos 850, where the service for accounts ends at every
  start ([#461](https://github.com/everettjf/PocketNT/issues/461)). Why it does is not known yet.
- **For tablets with HarmonyOS** on which Windows ended before the desktop: their Android side seems to answer Windows' system calls itself, and
  PocketNT goes another way there now ([#471](https://github.com/everettjf/PocketNT/issues/471)). We have no such tablet, so please tell us how far it gets.
- **Icons in all their colours**: of a program that brings the same icon with 16, 256 and all colours, the one with 16 was shown, with jagged edges, as with
  Everything and Huorong ([#440](https://github.com/everettjf/PocketNT/issues/440)).
- **The pointer can be smaller or larger**: with the mouse on, the menu's *More* has *Pointer size*, from 50 to 150 % ([#308](https://github.com/everettjf/PocketNT/issues/308)).
- **A report is ready much sooner**: a long log is gone through about twenty times as fast ([#430](https://github.com/everettjf/PocketNT/issues/430)).
- **Installers that load with Windows' own service for it** (BITS) get their answer at once instead of after two minutes, and go on by themselves. Adding a download
  to the service does not work yet. Click-to-Run setups of Office use it: they load and unpack all of Office now, but cannot finish, since the service for
  licenses does not stay up ([#280](https://github.com/everettjf/PocketNT/issues/280), [#414](https://github.com/everettjf/PocketNT/issues/414)).
- **Better Thai.** By Thakonkert, [#426](https://github.com/everettjf/PocketNT/pull/426).

## 0.2.10

- **About PocketNT**, at the end of the menu's *More* and in *Help and feedback*: which version this is, the website, the source code and the license.
- **A new version stays in the menu** until you have it, also after *Later* or *Skip this version*, where it was not seen any more. *More* → *Check for a new version* looks at once.
- **A wish for a star on GitHub**, in the menu once the desktop has started three times. Closed, it is one line at the end of *More*, and it is gone for good once you have given one.
- **Better reports.** *Report a problem* asks in a few words what goes wrong, for the title on GitHub, and fills in the language of Windows too, beside the version and the phone.
- **Phones with a Linux older than 4.7**, as the Moto G5S Plus ([#287](https://github.com/everettjf/PocketNT/issues/287)): Windows stopped with "sigaltstack: Invalid argument" now that 0.2.9 brought it past "Illegal instruction". Here, the
  tests of windows pass with that part of Linux taken away. We have no such phone, so please tell us how far it gets.
- **Older programs written with Delphi**, and others that build their own controls from Windows' with text that is not Unicode, showed garbled text or crashed. **Dev-C++** opens now ([#396](https://github.com/everettjf/PocketNT/issues/396)).
- **Programs that use DDE** crashed at their start, also Dev-C++.
- **32-bit programs with the .NET Framework reach the Internet.** Every HTTPS connection of theirs failed, so installers and programs that load something could not go on.
- **Keys and signatures of CNG**, Windows' newer way to keep keys, work: programs that make or open one got the error 0x800706d9.
- **Visual Studio 2026 installs and works**, with the C++ tools and MFC: a new MFC program was made, built and started in it. Starting is *without* debugging (Ctrl+F5) so far: the debugger does not work yet. For this, programs can have a registry
  file of their own, load libraries of another processor that hold only texts and pictures, and list the named pipes there are.
- **Programs with the .NET Framework that "prefer 32-bit"** start. Visual Studio sets this for new programs, so it is common, and all of them ended at once, without a word.
- **Discord** installs and runs, for ARM64 and x64, up to its sign-in ([#342](https://github.com/everettjf/PocketNT/issues/342)). The same helps other programs with this kind of installer, Squirrel, and Electron programs whose crash reporter never ended.
- **Installers that hung** halfway: a long message through a pipe could arrive in part. The Windows SDK's was one of them, and others made with WiX may be.
- **Missing letters** in programs that draw their text with Direct2D: with much text in several sizes, part of the letters stayed away on phones with a PowerVR GPU, such as the Pixel 10, and maybe on others.
- **Programs that bring their COM parts along** without registering them find them now, by their manifests.
- **Programs with a title bar of their own**, once maximized, no longer reach under the taskbar, and MFC's own look draws its buttons.
- **Windows without a frame that are partly transparent**, as docks and tips have them, were white blocks where nothing is drawn. One sees through them now.
- **Two fingers do not zoom** in the trackpad mode either when that is turned off under *Display* ([#396](https://github.com/everettjf/PocketNT/issues/396)).

## 0.2.9

Many fixes, for what was reported since 0.2.5.

- **Start is quick** ([#380](https://github.com/everettjf/PocketNT/issues/380)): the list slides on when the finger lets go, a tap counts always, new programs are in a group *Recently added* ([#67](https://github.com/everettjf/PocketNT/issues/67)), and holding a program offers to put it on the
  desktop ([#388](https://github.com/everettjf/PocketNT/issues/388)). Files and programs in File Explorer have *Pin to Start* in their menu.
- **Less memory.** For each icon that a program made, PocketNT lost up to 768 KB until the program ended. The desktop itself takes about 30 MB less, and programs with many icons, such as File Explorer,
  no longer grow. That should help where Android ended Windows ([#6](https://github.com/everettjf/PocketNT/issues/6), [#79](https://github.com/everettjf/PocketNT/issues/79), [#94](https://github.com/everettjf/PocketNT/issues/94), [#99](https://github.com/everettjf/PocketNT/issues/99), [#150](https://github.com/everettjf/PocketNT/issues/150), [#343](https://github.com/everettjf/PocketNT/issues/343), [#365](https://github.com/everettjf/PocketNT/issues/365)).
- **Setup says at which step it stopped and why**, also when Android ended it, and the report has it too ([#276](https://github.com/everettjf/PocketNT/issues/276), [#314](https://github.com/everettjf/PocketNT/issues/314), [#331](https://github.com/everettjf/PocketNT/issues/331), [#386](https://github.com/everettjf/PocketNT/issues/386)).
- **Phones with an older Linux**, as many with Android 10 and 11 have: Windows stopped at its start with "Illegal instruction". 0.2.6 was to fix it and did not ([#330](https://github.com/everettjf/PocketNT/issues/330), [#393](https://github.com/everettjf/PocketNT/issues/393), [#287](https://github.com/everettjf/PocketNT/issues/287), [#331](https://github.com/everettjf/PocketNT/issues/331)).
  We have no such phone, so please tell us whether the desktop comes.
- **Landscape, portrait, or as the phone is held**: *Display* has the choice now ([#378](https://github.com/everettjf/PocketNT/issues/378)).
- **Maximized windows fill the screen**: beside the phone's round corners there is the window's colour, not a strip of the desktop ([#366](https://github.com/everettjf/PocketNT/issues/366)). **Windows do not flicker** while their size changes ([#262](https://github.com/everettjf/PocketNT/issues/262), [#245](https://github.com/everettjf/PocketNT/issues/245)).
- **A mouse's wheel scrolls by lines** and not by screens, and programs that change the number of lines are heard ([#67](https://github.com/everettjf/PocketNT/issues/67)).
- **Drawing with a finger** begins at once where the pointer is a cross, a pen or a brush, as in paint programs. It scrolls everywhere else.
- **Keys on the screen**, for games: single keys, chosen, sized and placed by yourself. By [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#383](https://github.com/everettjf/PocketNT/pull/383)).
- **Start among Android's apps**, for who wants it, by [@juliogiraldo](https://github.com/juliogiraldo) ([#387](https://github.com/everettjf/PocketNT/pull/387)). There is still one icon unless you turn it on.
- **Games are told of video memory**: 512 MB to 1 GB of its own, by the phone's memory, where it was none, and DirectDraw said 32 MB ([#250](https://github.com/everettjf/PocketNT/issues/250)).
- **32-bit programs with a browser inside** that ask Windows not to show them as hung no longer stop there ([#381](https://github.com/everettjf/PocketNT/issues/381)), by [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#384](https://github.com/everettjf/PocketNT/pull/384)).
- **Programs that hand Windows a wrong address** get an error, as on a PC, instead of ending. By [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#391](https://github.com/everettjf/PocketNT/pull/391)). Programs that ask for Windows' first library by its known name get it, also by [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#389](https://github.com/everettjf/PocketNT/pull/389)).
- **Programs installed for one user**, in AppData, start faster from the second time on, by [@BunnHack](https://github.com/BunnHack) ([#395](https://github.com/everettjf/PocketNT/pull/395)).
- **ONLYOFFICE and ShareX** run in our tests, for x64, ShareX with its installer ([#361](https://github.com/everettjf/PocketNT/issues/361), [#367](https://github.com/everettjf/PocketNT/issues/367)).
- **The GPU of more phones.** We have none of these, so please tell us how it goes:
  - Where the driver shares memory in none of the ways so far, as on Huawei's Maleoon and some with a Mali, PocketNT tries Android's own buffers ([#146](https://github.com/everettjf/PocketNT/issues/146), [#111](https://github.com/everettjf/PocketNT/issues/111), [#294](https://github.com/everettjf/PocketNT/issues/294), [#300](https://github.com/everettjf/PocketNT/issues/300)).
  - The Adreno 610 with newer drivers, by [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#385](https://github.com/everettjf/PocketNT/pull/385), [#382](https://github.com/everettjf/PocketNT/issues/382)); the same may help its relatives, such as the 619 ([#108](https://github.com/everettjf/PocketNT/issues/108)).
  - One more possible cause of white pages with a Mali ([#148](https://github.com/everettjf/PocketNT/issues/148)).
- **Not fixed yet**: Task Manager still shows 0 % for the processor most of the time ([#13](https://github.com/everettjf/PocketNT/issues/13), [#89](https://github.com/everettjf/PocketNT/issues/89), [#238](https://github.com/everettjf/PocketNT/issues/238)). Its counters answer now as Windows 11 26H2 expects, but that was not all.

## 0.2.8

- **Downloading Windows on a bad connection.** The page now shows the speed, and says when there is no internet, when the server does not answer and when the connection is weak.
  It goes on trying for half an hour instead of three minutes, at once when the connection is back, and *Try again* does not wait for that. If the Wi-Fi is lost, it asks before it goes on over a
  connection that may cost money.
- **Get programs** says the same, tries again when the first try fails, and offers *Try again*. The part for 32-bit programs waits longer for a lost connection too, and no longer ends
  with "Stream closed".
- **One icon among Android's apps.** The second one, *Start*, is not added by itself any more: hold PocketNT's icon for it, or choose *Start on the Home screen* in the menu.
- **Install Windows again** no longer ends the app after some seconds. 0.2.7 brought that.
- **The handle at the left edge** is not shown any more while Windows starts, only when the taskbar with the menu's button does not come.

## 0.2.7

- **When Android ends Windows**, PocketNT says why, and *What to do* leads to the settings that help on this phone ([#6](https://github.com/everettjf/PocketNT/issues/6), [#94](https://github.com/everettjf/PocketNT/issues/94), [#99](https://github.com/everettjf/PocketNT/issues/99), [#343](https://github.com/everettjf/PocketNT/issues/343)). It is under *Help and feedback* as well.
- **Tablets where Windows did not start** with "cannot map the session" ([#259](https://github.com/everettjf/PocketNT/issues/259), [#340](https://github.com/everettjf/PocketNT/issues/340)): PocketNT now looks for a free place in memory. We have no such tablet, so please tell us how it goes.
- **Google Play Protect** blocked the app for some. It no longer has the permission to install apps: *Update* opens the download in your browser instead. The
  [documentation](https://pocketnt.com/docs/use#when-google-play-protect-warns) says what to do, and what to check.
- **A clearer menu**: six tiles for what is needed most, and the rest below. A button for the keyboard can be put on the screen, *Android's Back opens the keyboard* does the same without a button, and *Get programs* installs the newest versions. By [@Alihkhawaher](https://github.com/Alihkhawaher) ([#356](https://github.com/everettjf/PocketNT/pull/356)).
- **The phone stays cooler with programs made with .NET**, PowerShell among them: one that only waited kept a processor busy, ten seconds after its start. Found and fixed by
  [@Alihkhawaher](https://github.com/Alihkhawaher) ([#369](https://github.com/everettjf/PocketNT/pull/369)).
- **Programs start faster where much is installed.** After LibreOffice and .NET, each program read 86,000 changes to the registry when it started. Now it reads those that it needs.
- **The phone's processor and GPU by their names** in Task Manager, Device Manager and programs that show the hardware, by [@gradenGnostic](https://github.com/gradenGnostic) ([#335](https://github.com/everettjf/PocketNT/pull/335)).
- **LINE starts** ([#252](https://github.com/everettjf/PocketNT/issues/252)), up to its sign-in. x64 programs that read and write memory at odd addresses ran many times slower than they should, and those that
  change their own code or the system's could end; all of them gain from it.
- **Programs follow a dark Android** ([#277](https://github.com/everettjf/PocketNT/issues/277)), and so do their title bars.
- **Windows fit the screen**: one that is larger than an upright phone, or partly outside after the phone was turned, gets a size and a place that fit.
- **32-bit programs that draw into their own title bar**, such as SumatraPDF, show it. It was black.
- **`msedge`** starts Edge from *Run* and from scripts.
- **Two fingers scroll without zooming** by accident, and the zoom can be turned off under *Display* ([#358](https://github.com/everettjf/PocketNT/issues/358)). The virtual mouse's wheel turns the right way ([#348](https://github.com/everettjf/PocketNT/issues/348)), by [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#360](https://github.com/everettjf/PocketNT/pull/360)).
- **The row with Esc and Ctrl** is above the keyboard on phones with Android's three buttons, too, when held upright ([#357](https://github.com/everettjf/PocketNT/issues/357)).
- **Free up space** in the menu ([#320](https://github.com/everettjf/PocketNT/issues/320)).
- **Setups that bring Visual C++ 2005 or 2008** have the shared assemblies that they need, by [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#359](https://github.com/everettjf/PocketNT/pull/359)).
- **Downloads in *Get programs*** go on where they were when the connection is lost.
- A step towards Vulkan, which programs cannot show pictures with yet: one can draw into memory with the phone's GPU and read the picture. By
  [@BaranBey1331](https://github.com/BaranBey1331) ([#208](https://github.com/everettjf/PocketNT/pull/208), [#316](https://github.com/everettjf/PocketNT/pull/316),
  [#317](https://github.com/everettjf/PocketNT/pull/317)).

## 0.2.6

- **Windows in 17 more languages** ([#130](https://github.com/everettjf/PocketNT/issues/130), [#204](https://github.com/everettjf/PocketNT/issues/204)): Arabic, Chinese (Traditional), Czech, Dutch, French, German, Italian, Japanese, Korean, Polish, Portuguese (Brazil),
  Romanian, Russian, Spanish, Thai, Turkish and Ukrainian. Setup proposes the phone's language. The keyboard's layout is that of the language. In Arabic, windows run
  from right to left. We tested German, Japanese and Arabic thoroughly and the others briefly; please tell us what is wrong. The entry for Spanish is by [@juliogiraldo](https://github.com/juliogiraldo) ([#270](https://github.com/everettjf/PocketNT/pull/270)).
- **Claude Code, Codex, Grok Build, OpenCode and Visual Studio Code** install with their own installers and run, as far as one gets without an account; Zed runs too
  ([#271](https://github.com/everettjf/PocketNT/issues/271), [#286](https://github.com/everettjf/PocketNT/issues/286)).
- **Steam** installs, updates itself and shows its sign-in ([#141](https://github.com/everettjf/PocketNT/issues/141), [#86](https://github.com/everettjf/PocketNT/issues/86)). [@BaranBey1331](https://github.com/BaranBey1331) found the same place for
  `AcceptEx`'s addresses ([#339](https://github.com/everettjf/PocketNT/issues/339), [#344](https://github.com/everettjf/PocketNT/pull/344)). We did not sign in, so its games are **not tried**. **Google Chrome's own installer** works.
- **Installers that stopped go on**: .NET 10's SDK ([#253](https://github.com/everettjf/PocketNT/issues/253), [#257](https://github.com/everettjf/PocketNT/issues/257)), Codex, those that ask for the disk's serial number ([#256](https://github.com/everettjf/PocketNT/issues/256)) or for room in the registry, such
  as Office 2016 ([#302](https://github.com/everettjf/PocketNT/issues/302)). Windows' files are signed now for programs that check, such as LINE ([#252](https://github.com/everettjf/PocketNT/issues/252)). PocketNT itself has not run Office.
- **.NET Framework programs for x64 and x86** have their files ([#256](https://github.com/everettjf/PocketNT/issues/256)).
- **Telegram Desktop starts** ([#200](https://github.com/everettjf/PocketNT/issues/200)), by [@asidko](https://github.com/asidko) ([#306](https://github.com/everettjf/PocketNT/pull/306)), and **MetaTrader 5** and other protected programs install and run ([#242](https://github.com/everettjf/PocketNT/issues/242), [#288](https://github.com/everettjf/PocketNT/issues/288)), by [@asidko](https://github.com/asidko) ([#290](https://github.com/everettjf/PocketNT/pull/290)).
- **Anki and other programs with a browser inside** draw with the GPU ([#236](https://github.com/everettjf/PocketNT/issues/236)): Direct3D 11 programs can share textures between their devices, and have fences.
- **White pages with a Mali GPU** ([#148](https://github.com/everettjf/PocketNT/issues/148), [#67](https://github.com/everettjf/PocketNT/issues/67), [#182](https://github.com/everettjf/PocketNT/issues/182)): older drivers get what is drawn in a simpler way, and the check at the start draws a picture and looks at it.
  **The GPU is used where the driver prints a line at its start** ([#291](https://github.com/everettjf/PocketNT/issues/291), [#234](https://github.com/everettjf/PocketNT/issues/234), [#273](https://github.com/everettjf/PocketNT/issues/273)), by [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#322](https://github.com/everettjf/PocketNT/pull/322)). We have no phone with a Mali: please tell us.
- **Windows without garbled tiles on the Adreno 610**, by [@BunnHack](https://github.com/BunnHack), who found the cause on such a tablet ([#338](https://github.com/everettjf/PocketNT/pull/338)).
- **PocketNT starts on phones with a Linux before 4.11** ([#287](https://github.com/everettjf/PocketNT/issues/287)), by [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#325](https://github.com/everettjf/PocketNT/pull/325)).
- **Links in programs open the browser** ([#230](https://github.com/everettjf/PocketNT/issues/230), [#262](https://github.com/everettjf/PocketNT/issues/262)), as many programs need to log in. By [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#327](https://github.com/everettjf/PocketNT/pull/327)).
- **Windows' files in Android's file manager** ([#244](https://github.com/everettjf/PocketNT/issues/244)): the user's folders and drive C:, also while Windows does not run.
- **Older games** can switch the screen to the usual smaller sizes, with 16 or 32 bits, by DirectDraw and Direct3D 9 too ([#250](https://github.com/everettjf/PocketNT/issues/250)). By [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#328](https://github.com/everettjf/PocketNT/pull/328)).
- **Display** has a lower resolution for slow phones and for games, by
  [@delusional-png](https://github.com/delusional-png) ([#255](https://github.com/everettjf/PocketNT/pull/255)).
- **A window's X closes it** in Visual Studio Code and other programs that draw their own frame ([#183](https://github.com/everettjf/PocketNT/issues/183)). Floating windows have no wide white border any more, by
  [@JamieJiami](https://github.com/JamieJiami) ([#254](https://github.com/everettjf/PocketNT/pull/254)).
- ***Always use it* is remembered** for text files ([#161](https://github.com/everettjf/PocketNT/issues/161)).
- **The pointer no longer jumps to the middle** of the screen at the left and the upper edge, in games ([#263](https://github.com/everettjf/PocketNT/issues/263)). By [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#323](https://github.com/everettjf/PocketNT/pull/323)).
- **The virtual mouse**: two taps away from a pointer that rests open what is under the finger.
- **Typing in programs with web pages in them (WebView2)**, and **text from Android's keyboard that waited in the corner of the screen**: fixed by [@juliogiraldo](https://github.com/juliogiraldo) ([#265](https://github.com/everettjf/PocketNT/pull/265), [#267](https://github.com/everettjf/PocketNT/pull/267)), who also
  made Setup's buttons fit on Samsung's phones ([#269](https://github.com/everettjf/PocketNT/pull/269)), the menu open right after Setup ([#266](https://github.com/everettjf/PocketNT/pull/266)), and shared memory safer ([#268](https://github.com/everettjf/PocketNT/pull/268)).
- **Start stays open** when it is tapped in the first seconds after Windows starts. The desktop's icons, which appear a moment later, closed it.
- **Start's search** finds programs when Android's keyboard adds a space after the word, and with every region.
- **Files are found faster**: opening and closing one takes a fifth to a third less time. By [@felix021](https://github.com/felix021) ([#279](https://github.com/everettjf/PocketNT/pull/279)).
- **x64 programs that change their own code**, as many with a compiler inside do, run at full speed.
- **Memory that programs say they can do without** goes back to Android when it runs short, by [@BaranBey1331](https://github.com/BaranBey1331) ([#334](https://github.com/everettjf/PocketNT/pull/334)), who also made the log clearer about processes that Windows
  must not lose ([#318](https://github.com/everettjf/PocketNT/pull/318)).
- **Services have a session of their own**, as on Windows. By [@JamieJiami](https://github.com/JamieJiami) ([#249](https://github.com/everettjf/PocketNT/pull/249)). Those that programs installed start by themselves.
- **32-bit programs** hand open files to the programs they start. The 32-bit part of Windows can be added from every window ([#251](https://github.com/everettjf/PocketNT/issues/251)).
- Programs that list devices, ask who is at the other end of a connection, wait for the network to change, or ask whether there is one get Windows' answers. `netstat -o`
  works. Before, some asked again and again, and kept a processor busy.
- Fewer broken pictures in games that write to buffers from the GPU, by [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#329](https://github.com/everettjf/PocketNT/pull/329)). Programs whose manifest names Windows 10 with a prefix see it, by
  [@akhandagrwl-29](https://github.com/akhandagrwl-29) ([#336](https://github.com/everettjf/PocketNT/pull/336)). The disk has a test, by [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#326](https://github.com/everettjf/PocketNT/pull/326)), and so do the counters of programs ([#324](https://github.com/everettjf/PocketNT/pull/324)).
- A step towards OpenGL, which programs cannot use yet: shaders for OpenGL 3.2 are translated, and `pntgl --gl32` draws with one. By [@BaranBey1331](https://github.com/BaranBey1331)
  ([#333](https://github.com/everettjf/PocketNT/pull/333)).
- **The first benchmark**: how fast ARM64, x64 and 32-bit programs run is in the [documentation](docs/development.md#how-fast-it-is).

A Windows that is installed already keeps running. *Install Windows again* brings it what is new among its files: the signatures, the .NET Framework for x64 and the
parts that .NET 10's installer needs.

## 0.2.5

- **32-bit programs (x86) run**, with the translator that comes with Windows, and so do the many installers that are 32-bit programs: tried with
  Firefox, 7-Zip, Notepad++, WinMerge, VLC, SumatraPDF, PuTTY, MPC-HC, Python and Microsoft's Visual C++ libraries
  ([#151](https://github.com/everettjf/PocketNT/issues/151), [#177](https://github.com/everettjf/PocketNT/issues/177)). They have Direct3D on the phone's GPU, sound and the network.
- **Windows' 32-bit part comes with Windows**, and takes 1.1 GB. A Windows that is installed already gets it after the update: by itself if Windows' image is still on
  the phone, else PocketNT asks first, since it downloads about 3.5 GB.
- **Android 10 and 11**: PocketNT no longer needs Android 12. We have no phone with these versions, so please tell us how it goes. The GPU's driver is
  often older there, and what it cannot do is drawn by the processor.
- **Disc images (.iso)**: opening one puts it into drive E:, as on Windows, and *Eject* takes it out. It needs hardly any space: files are read from the image, and
  only what runs as a program is copied first. With code by [@BaranBey1331](https://github.com/BaranBey1331) ([#124](https://github.com/everettjf/PocketNT/issues/124), [#125](https://github.com/everettjf/PocketNT/pull/125)). USB drives for CD and DVD are not supported yet.
- **Unity games no longer freeze after a few frames** ([#202](https://github.com/everettjf/PocketNT/issues/202)), nor other programs that wait until Direct3D takes the next frame. Tried with Daggerfall Unity.
- **Games that turn the view with the mouse** hear how far it went (raw input).
- **Games can keep the mouse inside their window**, with the virtual mouse and with *Mouse and trackpad for Windows only*. By
  [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#233](https://github.com/everettjf/PocketNT/pull/233)).
- **Launchers with a picture as their window** no longer turn into a white rectangle ([#229](https://github.com/everettjf/PocketNT/issues/229)). By
  [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#232](https://github.com/everettjf/PocketNT/pull/232)).
- **MoreLogin starts**, and so may other programs with Chromium's older sandbox ([#197](https://github.com/everettjf/PocketNT/issues/197)): processes say how trusted they are.
- **The console's text no longer repeats or garbles when it scrolls** in the programs that scroll a picture in memory ([#220](https://github.com/everettjf/PocketNT/issues/220)). With code by [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#222](https://github.com/everettjf/PocketNT/pull/222)).
- **Java programs, such as HMCL, no longer end as they start** ([#223](https://github.com/everettjf/PocketNT/issues/223)): Windows' own libraries ask the processor for something
  that Android refuses, and now they get Windows' answer. Java also hears of the processors' caches, and its windows close. Tried with OpenJDK 25. By [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#225](https://github.com/everettjf/PocketNT/pull/225)).
- **The desktop can have the shape of a PC's screen**: *Display*, *Shape of the desktop*, 16:9, 16:10 or 4:3 ([#224](https://github.com/everettjf/PocketNT/issues/224)). By
  [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#226](https://github.com/everettjf/PocketNT/pull/226)).
- **Task Manager shows how busy the processor is**, in all and for each program ([#13](https://github.com/everettjf/PocketNT/issues/13)), and the sizes of its caches.
- **Programs with web pages in them (WebView2) work**: such as those that log in with one. **Roblox Studio** installs, starts and shows its login; what
  comes after needs an account, and we have not tried it. Programs that ask whether x64 runs here hear that it does.
- **Programs that start with Windows do**, as they asked in the registry (`Run`), unless Task Manager has them turned off, and while Android has room for their
  processes.
- **WinRust, a desktop of its own, installs and runs**: taskbar, Start and file manager. Its file search needs the Task Scheduler, which PocketNT does not have yet.
- **Programs choose how they follow the screen's scale** while they run, as many do. It was refused above 100 %.
- **Run without administrator rights**, in the menu of every program: some refuse to run as an administrator, which the account here is. Programs can
  start others like that too.
- **The handle at the left edge is gone while the taskbar is there**: its button with three lines opens the same menu. Under a program with the whole screen, or
  another taskbar, the handle comes back, at the very edge, clear of the camera, and pale.
- **The pointer of the virtual mouse is larger**: it was hard to see on tablets.
- **Quick taps on text** in Task Manager, the Control Panel and other programs of that kind are no longer lost ([#228](https://github.com/everettjf/PocketNT/issues/228)). By [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#231](https://github.com/everettjf/PocketNT/pull/231)).
- **A drive can be opened as a whole**: the list of all its files and the journal of what changed, which quick searches and programs that show what fills a disk ask for.
- Programs that ask Windows for its displays (`QueryDisplayConfig`) get an answer on 26H2 too.
- **.NET programs for any processor have the network** also after the 32-bit part came: their encrypted connections failed.
- Folders list `.` and `..` first. Installers that count on it copied files to where they do not belong.
- **A light theme** for the app, Start and the taskbar: *Display*, *Theme*. It follows Android unless you choose one. By [@asidko](https://github.com/asidko) ([#217](https://github.com/everettjf/PocketNT/pull/217)).
- **The app in 20 more languages** ([#130](https://github.com/everettjf/PocketNT/issues/130)): Bengali, Czech, Dutch, Filipino, French, German, Hindi, Indonesian, Italian, Japanese, Korean, Malay, Polish, Portuguese, Romanian,
  Russian, Thai, Traditional Chinese, Ukrainian and Vietnamese. We do not speak all of them: please tell us what sounds wrong.
- **The app in Turkish** ([#204](https://github.com/everettjf/PocketNT/issues/204)). By [@BaranBey1331](https://github.com/BaranBey1331) ([#205](https://github.com/everettjf/PocketNT/pull/205)).
- **Programs start faster**: the registry compares names without copying them. By [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#211](https://github.com/everettjf/PocketNT/pull/211)).
- **Take out the program** brings the whole program, also what is beside its folder `bin`, and opens Squirrel's installers. For those made
  with Inno Setup it says why nothing can be taken out. By [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#212](https://github.com/everettjf/PocketNT/pull/212), [#201](https://github.com/everettjf/PocketNT/pull/201)).
- **Installers (.msi) with parts for 32-bit programs**, such as that of Node.js, can go on. By [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#218](https://github.com/everettjf/PocketNT/pull/218)).
- **When a DLL is missing, PocketNT says which one**, by [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#213](https://github.com/everettjf/PocketNT/pull/213)), and the log names it and the place of an exception, by
  [@BaranBey1331](https://github.com/BaranBey1331) ([#210](https://github.com/everettjf/PocketNT/pull/210)).
- Direct3D 11 programs with very many queries, or with one that is never ended, no longer freeze. By [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#203](https://github.com/everettjf/PocketNT/pull/203)).
- The GPU's process keeps the pipelines it made for the next start, and chooses memory faster on Samsung's Xclipse. By [@BaranBey1331](https://github.com/BaranBey1331) ([#216](https://github.com/everettjf/PocketNT/pull/216)).
- First steps for Vulkan and OpenGL, which programs cannot use yet: a Windows program draws a triangle with Vulkan and makes buffers, images and fences,
  and `pntgl` draws one with OpenGL ES. By [@BaranBey1331](https://github.com/BaranBey1331) ([#206](https://github.com/everettjf/PocketNT/pull/206), [#207](https://github.com/everettjf/PocketNT/pull/207), [#185](https://github.com/everettjf/PocketNT/pull/185)).

## 0.2.3

- **Faster on phones without ARMv8.1's atomic instructions**, such as those with a Snapdragon 680 or 685. Windows uses these instructions
  everywhere, and each one was a detour through the kernel. Now PocketNT puts code of its own in their place: taking a lock of Windows is about 40
  times faster in our measurement, which hides the instructions on a Pixel ([#154](https://github.com/everettjf/PocketNT/issues/154)). The first start after the update takes longer.
- **Installers (.msi) that said "Installation directory must be on a local hard drive"** go on ([#189](https://github.com/everettjf/PocketNT/issues/189)). The check was a 32-bit library inside the
  package, also in packages for x64 and ARM64.
- **Icons in Start** are no longer black where they should be transparent, on screens with a scale such as 125 %.
- **Services, and other consoles of Windows' administration**, no longer end when the properties of an entry are closed.
- **White or garbled pages in Edge on phones with a Mali GPU** ([#148](https://github.com/everettjf/PocketNT/issues/148), [#182](https://github.com/everettjf/PocketNT/issues/182)): pictures are now kept without the compression that we
  suspect in older drivers (before r44). We have no such phone and could not try it there: please tell us.
- **Edge has no thick black borders** any more after its window was resized ([#43](https://github.com/everettjf/PocketNT/issues/43)).
- **The desktop's icons no longer lie on top of the windows**, and take their clicks. It happened now and then, when the desktop was started twice.
- x64 programs hear that the processor is x64, as on Windows. Some installers took it for a 32-bit one. By
  [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#198](https://github.com/everettjf/PocketNT/pull/198)).
- Fixes for the readers of Windows' image and of discs, by [@voersumohaymon-rgb](https://github.com/voersumohaymon-rgb) ([#193](https://github.com/everettjf/PocketNT/pull/193)), and for the Arabic texts, by
  [@Alihkhawaher](https://github.com/Alihkhawaher) ([#192](https://github.com/everettjf/PocketNT/pull/192)): one of them ended the app when a wrong file was chosen.
- **The virtual mouse's buttons are easier to fold**: a round button with an arrow does it, where there were only small dots. *Mouse buttons* in the menu
  hides them altogether, for those who use only the gestures.
- The handle of the menu keeps clear of a camera at the left edge. By [@felix021](https://github.com/felix021) ([#186](https://github.com/everettjf/PocketNT/pull/186)).
- Direct3D 11 programs that read a buffer from its middle draw right on Adreno GPUs such as the 750. By
  [@felix021](https://github.com/felix021) ([#188](https://github.com/everettjf/PocketNT/pull/188)).
- The log says when a program's process disappeared without a word, instead of giving it an error code only. By
  [@felix021](https://github.com/felix021) ([#187](https://github.com/everettjf/PocketNT/pull/187)).
- A program that crashes leaves in the log where it was, and the log no longer fills with the same line again and again.
- `pntvk --triangle` draws a first triangle with Vulkan, as a test. By [@BaranBey1331](https://github.com/BaranBey1331) ([#164](https://github.com/everettjf/PocketNT/pull/164)).

## 0.2.2

- **Updates in the app**: when there is a new version, PocketNT shows what is new in it, and in those between. *Update* downloads it and opens
  Android's installer, which asks before it installs. *Later* and *Skip this version* are there as before. Google Play Protect may offer to scan
  the new version first.
- **Take out the program works for more installers**: Firefox's, Helium's and Notepad++'s for ARM64 are tested. The message that a 32-bit program
  cannot run offers it, and when there is more than one program inside, the main one is first in the list. In Start it
  has the name the program gives itself, so Helium is no longer *chrome*. By
  [@BaranBey1331](https://github.com/BaranBey1331) ([#171](https://github.com/everettjf/PocketNT/pull/171)).
- **The virtual mouse takes less room**: its buttons are smaller, can be moved, and fold to one small button. Without them the gestures work: a tap
  with two fingers is the right button, two fingers scroll ([#173](https://github.com/everettjf/PocketNT/issues/173)).
- **Mouse and trackpad for Windows only**: a choice in the menu while one is connected. Android then keeps no gestures and no edges of the
  screen for itself. After an idea and code by [@xuzhunzhi](https://github.com/xuzhunzhi) ([#155](https://github.com/everettjf/PocketNT/pull/155)). Tested with a simulated mouse and trackpad; please
  say how your trackpad does.
- **Keep clear of the camera and the gesture bar**: a choice in *Display*, for phones where they cover a part of the desktop ([#176](https://github.com/everettjf/PocketNT/issues/176)).
- **Which GPU draws** is said in *Display*. Task Manager does not list the GPU, also where Windows is drawn with it ([#75](https://github.com/everettjf/PocketNT/issues/75)).
- **System Properties** opens without an error, and programs learn the name of the workgroup ([#176](https://github.com/everettjf/PocketNT/issues/176)).
- **Better Spanish**, by [@juliogiraldo](https://github.com/juliogiraldo) ([#175](https://github.com/everettjf/PocketNT/pull/175)).
- **A first step to Vulkan for Windows programs**, by [@BaranBey1331](https://github.com/BaranBey1331) ([#135](https://github.com/everettjf/PocketNT/pull/135)). Programs do not use it yet.

## 0.2.1

**Windows stays open, and much of what you wrote for PocketNT is in it.**

Android allows all apps together 32 processes of the kind PocketNT uses, and ends Windows when there are more. That was behind most
reports of a "crash".

- **Fewer processes**: 20 where there were 29 with a video playing in Edge, on the Pixel 10 Pro. More of Windows' services share a process, and
  Edge and Chrome are started as on a phone with little memory: services within the browser, no page in waiting, and tabs that share
  processes. Pages of different sites stay apart as before.
- **.NET's libraries are compiled only while there is room.** This work of the first minutes used to run into whatever you opened. It waits
  now, and after a restart it goes on where it was, instead of from the beginning.
- **Less memory**: leaks in the session are gone, by [@BaranBey1331](https://github.com/BaranBey1331).

**New**

- **A virtual mouse**, by [@yuzi0915](https://github.com/yuzi0915): *Mouse* in the menu turns the screen into a trackpad, with a pointer and buttons.
- **Get programs**, by [@Alihkhawaher](https://github.com/Alihkhawaher): Google Chrome, VLC, Notepad++ and 7-Zip with one tap, from their
  makers' own sites. **Windows features** says what Windows does beside running programs; what is off starts no services.
- **The app in Arabic**, by [@Alihkhawaher](https://github.com/Alihkhawaher). Please say so where a text is wrong.
- **Start**, a second icon among Android's apps, by [@juliogiraldo](https://github.com/juliogiraldo): Windows' programs in a list, and each opens in a window
  of its own without the desktop.
- **Pictures in the clipboard**, by [@villager1314](https://github.com/villager1314): copy one in Android and paste it in Windows, and the other way round. Large
  ones are made smaller, to three million pixels. Programs get a picture in the format they ask for, whichever one it was copied in.
- **Programs inside 32-bit installers**, by [@BaranBey1331](https://github.com/BaranBey1331): when you open one, *Take out the program* unpacks the ARM64 or x64 program in it
  and puts it into Start. 7-Zip is fetched when it is not there.
- **Hardware keyboards**: what is typed is for Windows, also after a button of the app was tapped. Shortcuts no longer go to Android's keyboard
  first, and on Android 17 the Windows key, Alt+Tab and others come to Windows, too. The number pad works
  ([#129](https://github.com/everettjf/PocketNT/issues/129)).
- **Trackpads**: two fingers scroll, and apart or together they zoom, as Ctrl with the wheel does ([#110](https://github.com/everettjf/PocketNT/issues/110)).
- **Icons on the desktop** go where you drag them, and are there again the next time. When their pictures are lost, they come back.
- **The app in Spanish**, and **its language can be chosen in it** (from Android 13 on), by [@juliogiraldo](https://github.com/juliogiraldo).
- **An upright desktop**, by [@BaranBey1331](https://github.com/BaranBey1331): *Display* → *Turn the desktop with the phone*.

**Fixed**

- **Edge shows PDF files** ([#112](https://github.com/everettjf/PocketNT/issues/112)). Its viewer keeps blocks of 64 GB of addresses, not memory, for
  itself, and most phones have 512 GB of them. A page's sandbox and PocketNT itself left too little.
- The processor's cycle counter runs at the speed that the cycles of threads and processes are counted in.
- A window gets no smaller than its program allows: Task Manager could be on the taskbar with a window of no size. A program in a window of
  its own no longer changes the size of the desktop behind it. Both by [@juliogiraldo](https://github.com/juliogiraldo).
- Direct3D programs with smoothed edges (MSAA) no longer make a new picture for every frame. Trace sessions are remembered from their start to their
  end, sockets for IPv6 take IPv4 addresses, and files and processes answer a few more questions. By [@BaranBey1331](https://github.com/BaranBey1331).
- Where the address of Windows' shared page is only kept by the system, as may be on Huawei's tablets, PocketNT takes it. Otherwise the log now says what is
  there ([#111](https://github.com/everettjf/PocketNT/issues/111)). Not tried on such a tablet yet.

For developers: readers for ISO 9660 and UDF discs, the first part of USB drives for CD and DVD
([#124](https://github.com/everettjf/PocketNT/issues/124)), and groundwork for Vulkan, both by [@BaranBey1331](https://github.com/BaranBey1331).
Nothing uses them yet.

## 0.2.0

**Programs for Intel and AMD processors (x64) run.**

Until now PocketNT ran ARM64 programs only. Windows 11 for Arm brings a translator for x64 programs, Prism, and PocketNT can
run it now. It is part of the Windows you have already installed: update the app, and start an x64 program like any other.

- **Tried so far**: LibreOffice, Audacity 4, Obsidian, qBittorrent, XnView MP, RetroArch, ScummVM, Chocolate Doom, MPC-HC, FFmpeg, 7-Zip,
  Notepad++, PuTTY, Node.js, Python, Git, and PowerShell 7 with .NET, all in their x64 versions. 7-Zip's benchmark reaches 80 % of
  what its ARM64 version does on the same phone.
- **Direct3D 11 on the phone's GPU, and sound**, work for x64 programs too.
- **Windows' own DLLs stay ARM64 code** in these programs. Only the program's own code is translated.
- An ARM64 program can start an x64 one, and the other way round.
- Where a program has an ARM64 version, that is still the better one: it starts faster.

**Not supported: 32-bit programs (x86).** Many 64-bit programs come in a 32-bit installer. PocketNT says so now when you start one;
take the ZIP, portable or MSI download then.

**More programs**

Ten more ARM64 programs were tried: Everything, KeePassXC, DB Browser for SQLite, gVim, mpv, OpenTTD, DOSBox-X, Godot, PicView and Zen.
[The list](docs/programs.md) says what to get and what does not work. What they and the x64 ones needed helps others too:

- **LibreOffice is tested in depth**, for ARM64 and x64: texts, sheets with formulas and charts, slides and drawings, saved as
  OpenDocument, Microsoft Office and PDF files and read again.
- **The right keys in games**: programs get the true scan codes of keys, and menus show the keys' names.
- Programs that bring their own fonts see them. Chinese text is no longer hair-thin in some programs.
- Programs that draw text from its outlines get them.
- What a program for the console prints is seen when another program started it.
- Videos and pictures with more than 8 bits per color are shown.
- Programs that cannot be moved in memory start.
- Batch files (.cmd, .bat) open from the desktop, and from programs.
- **The screen no longer freezes when a window is closed, minimized or scrolled** at the moment a timer runs out, as in Task Manager ([#105](https://github.com/everettjf/PocketNT/issues/105)).
- File Explorer opens also when it is the first thing you open, right after Windows has started.
- **From the phone**, by [@villager1314](https://github.com/villager1314): the same text can be copied again after Android has cleared its
  clipboard; programs learn at once when the battery's state changes, and which processors are the fast ones; sound plays also on phones that
  refuse the fast path; and correcting a word while it is being composed no longer drops the rest of it.
- The desktop no longer restarts when a program tells all windows of a changed setting, as LibreOffice does at its start.
- Programs with WPF windows no longer end with an error now and then when they are closed.
- Programs learn that Windows' H.264 decoder is not available, instead of trying it in vain. Those with a decoder of their own use that.

This is new, and we have one phone, a Pixel 10 Pro: if you have another, please
[tell us](https://github.com/everettjf/PocketNT/issues/new/choose) which programs and games work and which do not.

## 0.1.9

Files open, and Windows is more stable.

**Files, pictures and videos**, by [@Alihkhawaher](https://github.com/Alihkhawaher)

- **Files open**: a double tap on a video, a song, a picture, a page or a PDF opens it, in VLC, Chrome, Notepad++ or what else is
  installed, and in an Android app when nothing here can. Before, videos gave an error and a picture was sent to a printer that is
  not there. Web addresses open in Edge.
- **A picture viewer**: the folder's pictures one after another, by swiping, with the arrows or the keys; a double tap enlarges.
- **Open with** works, and can remember the program for a type.
- **The screen stays on while a video plays**, as long as PocketNT is in front. *Keep the screen on* in the menu does the same for
  as long as you like.
- **The menu is easier to find**: a button in the taskbar opens it, and the handle at the left edge is larger.
- *Set as desktop background* and *Personalize* change the picture of the desktop.
- What a program registers for the user only, such as file types, is seen. When the desktop's process ends, it comes back by itself.
- The phone's keyboard comes in Start only when its search box is tapped. It covered the menu of the power button.

**Display**, by [@delusional-png](https://github.com/delusional-png)

- **Display** in the menu sets how large Windows shows everything, from 100 to 350 %.
- The picture is sharp where a pixel of Windows is a pixel of the phone, and scrolling follows the finger in finer steps.

**Fixed**

- **A cause of Edge and other large programs closing at random is gone.** When several of their threads started at the same moment,
  they could break a table that all programs share.
- **"The remote procedure call failed" (0x800706BF).** Windows' central service, RPCSS, could crash when a program ended in the
  middle of a call, and everything that needs it failed from then on. A program that was ended could also stop all of Windows.
- **Programs for Intel and AMD processors get a clear message**, instead of "not a valid application". Many installers that have ARM64 in
  their name are such programs themselves; the message says what to do then.
- **Japanese text is no longer boxes**, by [@motookofuji-beep](https://github.com/motookofuji-beep): fonts are found whatever the case of
  their file's name.
- Programs that read performance counters get values, where they crashed or saw nothing. Task Manager shows the processors' speed and
  all processes; its use of the CPU in percent still stays at 0.
- Reading what processes use costs less, by [@BaranBey1331](https://github.com/BaranBey1331).

## 0.1.8

Windows stays open.

**Fixed**

- **Android ends Windows less often.** Android allows all apps together 32 processes of the kind PocketNT uses and ends the oldest
  when there are more, which was Windows itself, often soon after Edge was opened and with plenty of free memory. Windows'
  services share processes now: with Edge open there are 24 where there were 36. Many programs or tabs at once can still
  reach the limit; the message then says what helps.
- **The blue box without text has its text**: Windows' own message "This app can't run on your PC", which comes for
  programs that are not for ARM64. Text that other programs draw in the same way appears too.
- Choosing a file from the trash as the Windows image no longer crashes the app.

**What programs are told**, by [@BaranBey1331](https://github.com/BaranBey1331)

- Sockets have timeouts, linger and error codes as on Windows; jobs know the processor time and the data their
  processes used; more questions about processes, threads, memory and window classes have answers.
- Reports count a missing system call once, however often it was called, so more of the log's important lines fit.

## 0.1.7

- **Windows keeps the user's own folder**, by [@Alihkhawaher](https://github.com/Alihkhawaher). After a program such as Edge had loaded
  the profile, Windows went on with a temporary one: File Explorer said that `C:\Users\TEMP\Desktop` is unavailable, and what
  programs saved could be lost. A Windows that has it is put right at its next start, with what programs have saved in the temporary
  folders.
- **Smoother windows**, by [@BaranBey1331](https://github.com/BaranBey1331): transparent windows are put together about three times as
  fast, and the time that takes counts towards the next picture instead of delaying it.

## 0.1.6

- **The log is a file now**: *Help and feedback* → *Report a problem* saves it in `Download/PocketNT`, to attach to an issue or to share.
  It has the whole logs of the last three starts of Windows with the time of each line, so a crash is still in it after Windows
  was started again.
- For developers: GitHub installs Windows and runs the guest tests for every pull request.

## 0.1.5

More phones reach the desktop, and what users of PocketNT wrote for it.

**Fixed**

- **The desktop appears on phones with older processors**, such as the Snapdragon 680 (SM6225): ARMv8.0, with Cortex-A53, A57,
  A72 or A73. Windows 11 uses instructions that came with ARMv8.1, and they stopped it without a word. PocketNT does their
  work there now, which is slower than on newer phones. We have no such phone: it was tried on a Pixel that does without
  them.
- **When the phone's storage was full once**, Windows forgot every later change to its registry, also after there was space
  again: settings and installed programs did not stay. That no longer happens, and a registry that has it already is mended
  at the next start.

**Google Chrome and video**, by [@Alihkhawaher](https://github.com/Alihkhawaher)

- Google Chrome starts maximized, and on processors before ARMv8.3 JavaScript no longer crashes. Without a GPU it drew one
  picture in two seconds; now a composed frame gives its place in the queue back.
- Video is smoother: programs find the display through DXGI and are told when its next picture begins, and windows are put
  together beside the program that draws.
- VLC shows its picture as it comes: the GPU driver speaks Direct3D 11.1 and has the video interface, which video players ask
  for. It decodes no video yet, so they do that on the processor. VLC's window opens to the size of the video.
- The taskbar goes away while a program fills the whole screen, as a video in full screen does.
- Programs made with Qt, VLC among them, no longer show half-size letters with wide gaps.
- Programs read the performance counter from the processor, without a system call.
- The keyboard has more time to come by itself after a tap on a text field, for slower phones.
- The services for printing and for finding devices on the network start. Windows' printers are not there yet.

**Touch**, by [@delusional-png](https://github.com/delusional-png)

- Three and four fingers do what they do on a Windows touchpad: all windows, the desktop, the next window, a window to one side
  ([list](docs/use.md)). Android's own gestures with three fingers have to be off for that.

**For programs and reports**, by [@BaranBey1331](https://github.com/BaranBey1331)

- Threads keep their names, and more of what .NET, Electron and tools for measuring ask Windows and the processor is answered.
- A report keeps the lines about errors from the middle of a long log.

## 0.1.4

The GPU of more phones. Until now Direct3D 11 was drawn by the GPU only on phones with a PowerVR like the Pixel 10's; on others the
processor drew everything.

- **Adreno** (Snapdragon), by [@yuzi0915](https://github.com/yuzi0915), who tried it on an Adreno 840.
- **Xclipse** (Exynos 2200 and later). [@BaranBey1331](https://github.com/BaranBey1331) and
  [@zmxnpquryet-gif](https://github.com/zmxnpquryet-gif) found out what these drivers need, on an Xclipse 940.
- **Mali**, on new phones and old ones.
- **Phones whose driver has only Vulkan 1.1**, by [@Alihkhawaher](https://github.com/Alihkhawaher), who tried it on a Mali-G76.
- Text is sharp on these phones too, since Windows draws at the DPI of the screen where the GPU can be used.
- If pictures are wrong with the GPU: *Help and feedback* → *Pictures wrong? Draw without the GPU*. Please also report it there.

We have none of these phones. What they need was tried on a Pixel that does without the same things, where all 41 test
scenes look as they should; whether each phone's own driver does its part, only its users can tell. The app checks the
GPU before it uses it, and the processor still draws where the check fails.

## 0.1.3

The current Windows, more programs, sharp text, and less waiting.

**Programs**

- **[A list of programs that work](docs/programs.md)**, with where to get each and how to install it. 19 of them are started or used
  with every version from now on. New are Firefox, Visual Studio Code, LibreOffice, Paint.NET, HandBrake, VLC, SumatraPDF,
  WinMerge, Git, Node.js with npm, Python, PowerShell 7, Neovim, Edit and ImageMagick.
- What they needed:
  - programs that other programs start are told Windows 10 as well, and what their manifests say of Windows versions they know;
  - programs that bring a newer copy of Windows' core messaging library, such as Firefox, start;
  - installers that ask the registry for the processor find `ARM64`, and choose the right files;
  - a program can open another that has just ended, as Git does;
  - sockets sort addresses and say which there are, so that Windows' own HTTP and certificate checks work;
  - window stations and desktops of a program's own;
  - Windows' colour profiles are installed. A Windows that is there already gets them with *Install Windows again*; without them,
    Paint.NET does not start;
  - files can have a second name (hard links); Android does not let apps make them, so there it is a copy.
- Installers take less time in folders with thousands of files.

**Windows**

- **Windows 11 26H2** (build 26300.10251) is what the app installs now, in English or Simplified Chinese. 24H2 is no longer offered
  or tested. One that is installed goes on working, and *Install Windows again* replaces it with 26H2: files in Documents, on the
  desktop and in the other folders of the user stay, programs have to be installed again. If the file of 24H2 is still in
  Download/PocketNT, you can delete it.
- Programs are told the version of the Windows that is installed.

**On the phone**

- **Sharp text.** Windows draws at the DPI of the phone's screen, in the steps it has itself (175 % on a Pixel 10 Pro), and a
  pixel of its is one of the screen. Before, the app enlarged a picture of 96 DPI. Programs that do not
  know about DPI draw at it as well, as far as Windows does it for them; their own pictures and distances stay small.
  Without a GPU that fits, everything stays at 96 DPI, as the processor has to draw every pixel.
- **The keyboard comes by itself in Edge** and other programs that draw their own caret: PocketNT looks for it in the picture
  after a tap. It goes again when the caret does.
- **PowerShell starts in 2 seconds** on a Pixel 10 Pro instead of 9, and other .NET programs start faster too. Windows has the
  libraries of .NET compiled for the phone's processor once after its setup; PocketNT now lets it do that. It
  happens in the background, behind everything else, some minutes after the desktop first came, and takes 220 MB.
- **Less power** while nothing happens, and much less while the desktop is not on the screen.
- **Edge ends when its last window closes**, instead of leaving some forty processes in memory.
- Programs that ask to run behind the others (idle and below normal priority) do.

**Fixed**

- On **Android 12** the app closed by itself when Windows was to start. The build now checks that the app calls
  nothing that Android 12 does not have.
- On phones with **Linux 4.14 to 4.16** (many with Android 12) no program could start, with `status 0xc0000145,
  parameters ffffffffc0000017` in PocketNT's log.
- The app could close by itself when a finger was already down as the desktop appeared (reported on a Xiaomi 14).
- A program, or all of them, could stop for good when a process ended at the wrong moment. A lock that processes share was taken
  and its holder noted in two steps; whoever was killed in between left it locked by nobody.
- A program could now and then hang, and hold up all others, when two of its threads closed the same shared object.
- When a program closed a pipe or socket that it was still reading from, the end of that request could be written into memory
  that was in use for something else by then.
- Programs with a current .NET crashed now and then while it cleaned up memory.
- A program that shows an animation through DirectComposition could stop for good.
- Edge's window could have black sides, and translucent windows had a yellow tint.

**Tests**

- They can run as on a phone with an older Linux (`OLD_LINUX=1 scripts/test_device.sh`), run a program at 200 %, tap into a field
  whose caret the program draws, and see a crash of the program itself.
- Installed and tested on a third Android: version 12, in an emulator.

## 0.1.2

For those who could not install it, and so that what works stays that way.

- **Android 11 and older** said "There was a problem parsing the package" and no more. Now the app can be installed there, and
  says that it needs Android 12. Windows still needs Android 12 or later.
- Installed and tested on a second Android: version 15, in an emulator, without a GPU that PocketNT can use. Windows installs
  and starts, and Edge runs, drawn by the processor.
- The tests now watch the app itself: starting Windows, programs in windows of their own, whether Edge stays open, starting
  without the GPU, and starting again after Windows was killed. Faults of the kernel in any program make them fail.
- The report says more clearly why a GPU does not fit.

## 0.1.1

For other phones than the one PocketNT was made on: it says what is wrong, and helps to report it.

- **A GPU that does not fit is no obstacle.** The app tries the phone's GPU before Windows starts. If the driver lacks something,
  crashes or hangs, the processor draws instead, and the app says so once. The desktop and ordinary programs work as before;
  programs that use Direct3D are slower.
- **A report about the phone.** *Report a problem* shows what a report says: phone, GPU, how Windows started and ended, and the
  log, without the names of your files. It goes nowhere until you copy or share it.
- **Reasons instead of a blank screen.** When Windows does not start, stops, or takes very long, the app says why as far as it
  knows. A phone with 16 KB memory pages, on which Windows cannot run, is told before the download.
- **New versions.** Once a day the app asks GitHub whether there is one, and leads to the download. This can be turned off in
  *Help and feedback*.
- The taskbar and the desktop keep clear of the screen's round corners.
- The start animation is half as big and stays until the taskbar is there. The setup is blue.
- Fixed: Microsoft Edge could close by itself a few seconds after it started, and was missing from Start.
- Fixed: the desktop stayed black after going back from *Install Windows again*.

## 0.1.0

The first public version.

- **Windows programs on Android, natively.** A user-mode NT kernel runs unmodified ARM64 programs and Microsoft's own DLLs in
  ordinary Android processes: no virtual machine, no translation, no JIT.
- **Setup on the phone.** The app downloads Windows 11 Pro 24H2 for Arm from Microsoft, in English or Simplified Chinese, checks
  it and installs it. Interrupted downloads go on where they stopped. Windows can be installed again without losing your files.
- **A desktop.** Explorer's icons and folder windows, with PocketNT's own Start menu, taskbar, window switcher and
  notifications.
- **Programs.** Notepad, Registry Editor, Task Manager, 7-Zip, Notepad++, PuTTY, Microsoft Edge, PowerShell, .NET Framework
  programs, MSI packages.
- **Graphics and sound.** Direct3D 11 on the phone's GPU through Vulkan; Direct2D, DirectWrite, Direct3D 9 and 12; sound in and
  out.
- **Made for a phone.** Touch, the on-screen keyboard, programs as Android windows of their own, the phone's files as drive D:.
- The app is in English and Simplified Chinese. Its help menu leads to Discord, Telegram and the list of issues.

[Known limits](docs/roadmap.md#known-limits)
