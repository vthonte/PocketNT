# Use

This page is about phones and tablets. The keys, the clipboard and the files on a computer are on the pages for [Linux](linux.md#the-desktop) and
[the Mac](macos.md#the-app), both in beta.

## Touch

| You do | Windows gets |
| --- | --- |
| tap | a click |
| long press, or tap with two fingers | a right click |
| one finger moves | scrolling, or a title bar that is dragged |
| long press, then move | a drag with the left button |
| two fingers | zoom, moving the picture, and scrolling |
| three fingers, up or down | all windows, or the desktop |
| three fingers, left or right | the next window, or the one before |
| tap with three fingers | Start |
| four fingers, left or right | the window to that side of the screen |
| four fingers, up or down | the window larger or smaller |
| tap with four fingers | the notification area |

Three and four fingers work while the picture is not zoomed, and only where Android does not take them for itself: many phones
make a screenshot with three. Their settings can turn that off.

A window that you drag by its title bar to the left or right edge of the screen gets that half of it, unless the screen is upright, and at the
top all of it. Dragged away, it has its size back.

The **keyboard** appears when you tap where text goes, in Edge too, with a row for Esc, Tab, Ctrl, Alt and other keys above it.
Android's Back closes it. Under *More* are two other ways to open it: *Keyboard button on the screen*, a button that can be drawn to where you like it, and
*Android's Back opens the keyboard*. With the latter, Android's Home leaves PocketNT. If Back is a swipe on your phone, Android takes the first one to show its
bars, and the second opens the keyboard. With a keyboard connected, Back leaves PocketNT as before.

*Keys on the screen*, also under *More*, puts single keys on the desktop, such as W, A, S and D for a game. Choose them, and *Put in place* shows them: drag
each to where you want it, and tap it for another size. Then a key is down for as long as a finger is on it, and several work at once, also together with
the virtual mouse. They are hidden while the menu or the keyboard is there. Choose *Keys on the screen* again for others, or to hide them.

![File Explorer on a Pixel 10 Pro](../site/static/images/explorer.jpg)

## Mouse

*Mouse* in the menu turns touches on the desktop into a trackpad for a pointer drawn over the picture:

| You do | Windows gets |
| --- | --- |
| one finger moves | the pointer moves, faster the faster the finger goes |
| tap | a click where the pointer is |
| long press | the left button held, to drag |
| two fingers move | the wheel, or a zoom of the view |
| two fingers apart or together | zoom |
| tap with two fingers | the right button |
| tap twice away from a pointer that rests | opens what is under the finger |
| three fingers move | panning the view, when zoomed in |

A small dock holds the left and right buttons and the wheel. The round button with the arrow folds it to one small button;
a tap on that brings it back. Drag either of them to move the dock. *Mouse buttons* in the menu, there
while the mouse is on, hides the dock altogether and shows it again. Hold a button and slide to drag, drag the wheel to
scroll, down to go on in the page, or hold it to scroll further, and tap the wheel for the middle button. It hides while the keyboard is up. An
outside mouse or pen hides the drawn pointer and points for itself. *Mouse* again goes back to touching the desktop
directly; the choice is remembered. While the mouse is on, the three- and four-finger gestures above do not apply.

## Keyboard, mouse and trackpad

What you connect to the phone works in Windows. On a trackpad two fingers scroll, and moving them apart or together zooms, where the program can
do that. Android keeps some shortcuts for itself; from Android 17 on, Win and Alt+Tab come to Windows.

On the default Windows keyboard, a physical keyboard types with the layout chosen in Android. To use another Windows keyboard,
open **More → Additional Windows keyboards**, select the keyboards you want and save. Save your work before restarting Windows.
This uses keyboard files already in Windows and needs no language pack. The first time the app runs, it turns on the Windows
keyboard of each language the phone uses.

In a Windows program, **Alt+Shift** changes the input language and **Ctrl+Right Shift** goes to the next keyboard,
**Ctrl+Left Shift** to the previous one, as on Windows. One keyboard per language is enough. The focused window hears
`WM_INPUTLANGCHANGE`. Android keeps **Alt+Space**, **Ctrl+Space** and **Meta+Space**.

In editors that support paragraph direction, **Ctrl+Right Shift** sets the paragraph right-to-left (RTL) and
**Ctrl+Left Shift** left-to-right (LTR): the chord still reaches the program, and the keyboard switches too.
**Ctrl+Shift** switching can be turned off with *Ctrl+Shift switches keyboards* in the same menu; with it off,
Ctrl+Right Shift / Ctrl+Left Shift only reach the program, so they set the paragraph direction and the keyboard
stays as it is. PocketNT shows the keyboard name after each switch.

*Mouse and trackpad for Windows only* is in the menu while one is connected. Android then keeps no gestures and no edges of the screen for
itself, and the pointer is the one of the virtual mouse. Choose it again to go back. Games that keep the mouse in their window need this; a
finger can still tap outside of it.

*Keyboard with keys for Windows only* is there too while such a keyboard is connected. Its letters then go to Windows at once, and never to Android's
input method. Without it, an input method that makes characters of several letters gets them first, with Backspace, Esc and the arrows, and a tap of
Shift switches it. **Ctrl+Alt+Space** brings the keyboard of the screen, or sends it away.

## Game controllers

A controller that is connected to the phone, by Bluetooth or USB, is an Xbox 360 controller to Windows: games find it by themselves, also
when it is connected while they run. Up to four are. While the menu of PocketNT is open, the controller moves in that.
Shaking works where Android can make the controller shake. Older games that only know the keyboard need a program that turns the one into the other.

## Display

*Display* in the menu has the size of texts and windows, and:

- *How the desktop lies*: in landscape, in portrait, or as the phone is held;
- *Shape of the desktop*: as the screen, or 16:9, 16:10 or 4:3 as on a PC, with black bars beside it;
- the resolution Windows draws in: a lower one makes slow phones and games faster, and is stretched to the screen;
- *Theme*, for the app, Start, the taskbar and the programs that ask Windows for it: as Android is, light or dark;
- *Zoom with two fingers*: without it they only scroll;
- *Keep clear of the camera and the gesture bar*, where they cover a part of the desktop;
- a line that says which GPU draws Windows.

A window that is larger than the screen when it opens is made to fit, if its size can be changed at all.

## The menu

The button with three lines in the taskbar opens it. While the taskbar is covered, by a program with the whole screen, say, a pale handle at the left edge does. What is needed most is on six
tiles: programs to install, the keyboard, the mouse, the display, keeping the screen on, and help. The rest is below them and under *More*.

- **Keyboard button on the screen** adds a button that opens the keyboard, and then the keyboard comes only with it.
- **Free up space** removes Windows' temporary files, what browsers keep of web pages, and what is left of programs that are gone. It says how
  much that is before it does so. Your files, programs and logins stay. Windows starts again for it.

- **Keep the screen on** does so while PocketNT is in front. While a program plays a video the screen stays on by itself.
- **Display** sets how large Windows draws, from 100 to 350 %, once Windows has started again. *How the desktop lies* keeps it in
  landscape or in portrait, or turns it with the phone.
- **Window of its own** turns a program's window into an Android window, with its own card among the recent apps.
- **Add to Home screen** makes an icon that starts the program that way.
- **App language** is for PocketNT's own menus and messages, from Android 13 on. Windows keeps the language it was installed in.
- **Phone storage** asks Android for access and gives Windows the phone's files as drive D:. Without it, files can be opened in
  PocketNT from other apps, and handed to them with *Open in Android* and *Share with Android* in Explorer's menu.
- **Disc images** (`.iso`): open one in Explorer, and its files are in drive E:. It stays there until you choose *Eject* in the drive's menu or open
  another one. Leave the `.iso` where it is meanwhile. Protected video DVDs do not play.
- **CD and DVD drives on USB** become drive E: with *USB optical drive* under *More* in the menu, which is there while one is connected. Windows
  starts again for it. Nobody has tried this with a real drive yet.
- **Install Windows again** gives you a new Windows, in another language if you like. What is on the desktop and in Documents,
  Downloads, Pictures, Music and Videos stays; programs and settings go.
- **Help and feedback** → *Report a problem* shows a report about the phone and the last start of Windows. *Save and open GitHub* puts
  it into a text file in the phone's `Download/PocketNT` folder, together with the whole logs of the last three starts, to attach to an
  issue. It asks in a few words what goes wrong, which becomes the title, and fills in the version, the phone and the language of Windows; *Share* hands the file to another app. Names of your files and web addresses are taken out, and nothing is sent by itself.

## Programs

Download programs with Edge, or on the phone, and open them as on a PC. Take the ARM64 version where there is one, else the one for x64.
32-bit programs run too, since 0.2.5. [Programs that work](programs.md) says what to get.

## Start, without the desktop

Hold PocketNT's icon and tap *Start*. It lists the programs of Windows as the desktop's Start does, with those pinned there first. A tap opens one in an Android window of its own,
or goes back to the window it has; Windows starts for it if it does not run, and the desktop is not shown. A long press puts the
program on the home screen. *Start on the Home screen*, in the menu below *More*, gives it an icon of its own; until 0.2.7 it had one from the beginning.
*Start among Android's apps*, below it, shows it in the list of apps as well, as until then.
The list comes from Start: it is there after the desktop has started once.

## Files

A double tap opens a file in the best program that is installed: videos and music in VLC, pages and PDFs in Chrome, text in Notepad++ or
Notepad, pictures in PocketNT's own viewer. What nothing here opens goes to Android's apps. **Open with** in the menu of a file lists the
programs, and *Always use it* keeps the choice for the type. An installer that registers its own program for a type is respected.

Android's file manager shows Windows' files, too, also while Windows does not run: **PocketNT** is in its menu twice, once with the user's own
folders (`C:\Users\user`) and once with the whole drive C:. Copy, move, rename and delete there as anywhere else; other apps can open and
save files there as well. What is in `C:\Windows` can only be read.

## Start and the taskbar

Start searches: type a program's name, in English or in the language of Windows. Its power button shuts Windows down or restarts it.

![The Start menu](../site/static/images/start.jpg)

Windows keeps running when you leave the app. The notification leads back to it, or turns it off.

## A larger screen, a mouse, a keyboard

The desktop takes the size of its window, also on another display. With a keyboard: Alt+Tab, Ctrl+Shift+Esc, and the Windows key with E,
R, D, M, S, N, Tab and the arrows. Android may keep the Windows key for itself.

![The window switcher](../site/static/images/switcher.jpg)

## When Android ends Windows

Every Windows program is a process, and Android allows some 32 of them for all apps together, besides the apps' own. Browsers alone take ten
or more. When there are too many, or when memory runs short, Android ends Windows without a warning. PocketNT says so afterwards; *What to do*
there, and *Help and feedback* → *When Android ends Windows*, open the right pages of Android's settings:

1. **Android 14 and later**: *Disable child process restrictions* in the developer options takes the limit away. Those options are hidden until you tap the
   build number seven times. It is in *About phone*, on some phones in *Software information* or *Version* there.
2. **Battery**: let PocketNT run in the background without restrictions. On Samsung's phones, also keep it out of the sleeping apps. Other makers call it
   *Autostart* or *Background activity*.
3. **Memory**: close other apps, and open fewer programs and tabs at once.

On Android 12L and 13 the first one needs a computer with `adb`, once:

```
adb shell settings put global settings_enable_monitor_phantom_procs false
```

Android 12 has only the limit itself, and may set it back later:

```
adb shell device_config put activity_manager max_phantom_processes 2147483647
```

## When Google Play Protect warns

Play Protect may say that it does not know the app, or even that it is harmful. PocketNT is not in Google Play, and what it does is unusual: it runs
programs that were not made for Android. Its source is public, and every release is built from it.

- Download PocketNT only from its [releases on GitHub](https://github.com/everettjf/PocketNT/releases). Copies from elsewhere may be changed.
- Each release there names the SHA-256 of its APK. Android itself takes an update only if it is signed with the same key as the one you have.
- Leave Play Protect turned on: it protects you from other apps. Where it lets you, *More details* → *Install anyway* is for this app alone.
- If it blocks PocketNT, please [tell us](https://github.com/everettjf/PocketNT/issues) with a screenshot. We have such blocks looked at by Google.

What the app asks Android for: the network, notifications while Windows runs, the microphone when a program records, and all files only if you choose *Phone storage*.
Since 0.2.7 it cannot install other apps, not even its own updates.

## New versions

Once a day the app asks GitHub whether there is a new PocketNT. GitHub sees that request like a visit to its website; nothing about you or
the phone is added to it. *Help and feedback* → *Check for a new version* turns it off. Which version you have is in the menu under *More* → *About PocketNT*.
*Update* opens the new version's download in your browser. Open the file when it is there, and Android installs it over the old one. Windows, your programs and files stay.

## Security

Programs run with the rights of the Android app that hosts them, and nothing more. Inside, PocketNT does not enforce Windows' own
boundaries: file permissions, restricted tokens and app containers are kept but not checked. A browser's sandbox starts, but protects
less than it does on Windows. Do not use PocketNT to open what you do not trust.
