# Windows 11 Settings (`SystemSettings.exe`) — Debug Notes

**Last updated:** 2027-01-01T08:06Z  
**Repo / branch:** `/data/data/com.termux/files/home/pocketNT`, branch `test-settings-ui` (HEAD `ee621e28`). Do not push/PR unless asked.  
**Device:** Samsung Galaxy S23 Ultra `SM-S918B`, ADB serial `emulator-5554`, app `com.pocketnt.app.cam` (`targetSdk=36`).

## Goal
Get real Windows 11 Settings (`C:\Windows\ImmersiveControlPanel\SystemSettings.exe`, package `windows.immersivecontrolpanel_10.0.8.1000_neutral_neutral_cw5n1h2txyewy`) launching cleanly and rendering its GUI properly in PocketNT (no `cmd.exe` popup, no hangs/kills), wired into `shell/logon.cpp` and `ms-settings:` with direct GUI shortcuts and clean debug-log-free code.

## 1. Setup Upgrades Completed (this session)
- **Static RE tools:** Installed `rizin 0.9.1`, `capstone 5.0.9` (`libcapstone.so`), and `pefile 2024.8.26` (`pip3 install --only-binary=:all: pefile`). Used `apt-get download` + `dpkg -i --force-confold` to leave half-configured `oci-cli` untouched in `dpkg`. (Python `capstone` bindings have no wheel for Termux Python 3.14 / no `python-capstone` apt pkg.)
- **Build speed:** Installed `ccache 4.14.4` (verified `ccache+ndk OK` with `android-ndk-r30`). Reconfigured `build/android` to **`-G Ninja`**, `CMAKE_C/CXX_COMPILER_LAUNCHER=ccache`, and **`-O2 -g0 -DNDEBUG`** (`-g0` overrides NDK's default `-g` in `android-legacy.toolchain.cmake:461`).
  - `build/android/pocketnt` shrank from **67 MB -> 19 MB**.
  - Incremental single-file rebuild + repack + install: **`cmake=5.1s`, `pack=2.3s`, `install=2.0s` (~9.5s total)**.
  - Cached `build-apk/template.apk` kept intact. All 118 C++ objects cached in `ccache`.
- **Helper script:** Created [re_dll.sh](file:///data/data/com.termux/files/home/pocketNT/scripts/local/re_dll.sh) (pulls DLL/EXE once into `~/.cache/pocketnt-re/` and runs `rizin`). Note: `scripts/local/` is untracked.

## 2. Exact Root Cause Found (`sihost.exe` main CoreUI thread hang)
All 3 open failures (`SystemSettings.exe` hang at `CoreMessaging.dll+0x49820`, `psmserviceexthost.dll+0x17974` job kill, and `ShellAppRuntime.exe` 60s `0x80270233` timeout) trace to **`sihost.exe`'s main CoreUI thread** (entry `sihost.exe+0xd500` -> `+0x2d68` `navigationservercomponent.cpp`: `CoreUICreate` -> `CoreUIFactoryCreate` -> `CoreUIServerCreate` -> `vtable[3]("NavigationServer Started", "Stop NavigationServer")`).

### Confirmed live in `ss96.log` (tid `219268`, `CoreMessaging.dll` base `0x20e2d80000`)
- After `sihost` 2nd thread (`tid=219916`) registers `System\ApplicationActivationConversation_BAMO` (`op=0x14`, `id=1e34`, reply `len=124`), `CMR` (`pid=27319` / `218552`) sends `id=1e40` (`len=160`) to `tid=219268`:
  ```
  0 0 0 0 | 1 0 10000 0 50 0 | 14 170000 8 3 0 38 | 357d8 35b0c | 200002 10000 3 0 | e6699a81 4e5cc3c1 effbe9a3 20480d7 | 200003 10000 2 ffffffff
  ```
  (`357d8`/`35b0c` = `sihost` pid/tid `219916`, UUID = `e6699a81-c3c1-4e5c-a3e9-fbefd7800402`.)
- `[dbg-160-rx]` and `[dbg-alpc]` in `ss96.log` proved `tid=219268` **immediately re-entered `NtAlpcSendWaitReceivePort(\BaseNamedObjects\CoreMessagingRegistrar, wid=0, Timeout=NULL)`** from the **exact same call site**:
  ```
  CoreMessaging.dll+0x72df0 (inside 0x180072d30: NtAlpcSendWaitReceivePort(port, 0, NULL, NULL, recv, &len, attrs, NULL))
  CoreMessaging.dll+0x5d400 (inside 0x18005d3a0: loop while (!out_done) vtable[0x50](x19, &msg, &out_done))
  CoreMessaging.dll+0x71070
  CoreMessaging.dll+0x491e8 -> 0x49530 -> 0x4b878 -> 0xf988 -> 0x9458 -> 0x11ad4 -> 0x9270 -> 0x1aa5c -> 0x34ad0 -> 0xbde80
  ```

### Confirmed via static RE in `CoreMessaging.dll`
- `0x18005d3a0` loops calling `x19->vtable[0x50]` (`0x180072d30`) until `*out_done != 0`.
- `0x180072d30` calls `NtAlpcSendWaitReceivePort(port, 0, NULL, NULL, recv, &len, attrs, NULL)` (`0x180072dec`), parses (`0x180072718` -> `0x180072a40`), then:
  - If `this->state ([x19+0x4c]) == 1`: calls `vtable[0x08]`, sets `state = 2`.
  - Calls `vtable[0x10]` -> returns `w9` (`out_done`):
    - If `w9 == 0`: sets `state = 1` (if `0` or `3`), sets `*out_done = 0` -> **loops back into blocking `NtAlpcSendWaitReceivePort(CMR, wid=0, NULL)`!**
    - If `w9 == 1`: sets `state = 3`, sets `*out_done = 1` -> exits loop!
- **Two classes implement this vtable:**
  - **Class A** (`0x1801e2020`, ctor `0x18007d0a0`, server/connection port):
    - `vtable[0x08] = 0x18007cf70`: sends 80-byte `0x20` marker (`len=80 | 0 0 0 0 20 0 10000 0 0 0`) to itself. (Observed working on `tid=219916` `k=0` `id=5abc`/`5af8`!)
    - `vtable[0x10] = 0x180123c60`: `return (msg[0x38] & 0x20) != 0;`.
  - **Class B** (`0x1801e2098`, ctor `0x18007ddc8`, client port e.g. `sihost -> CMR`):
    - `vtable[0x08] = 0x18007dcf0`: calls `NtAlpcQueryInformation(port, 0 /*AlpcBasicInformation*/, &info, 0x10, NULL)` and stores `info.SequenceNo` into `[x19 + 0x90]`.
    - `vtable[0x10] = 0x18007e080`: `u32 cur = ++[x19 + 0x94]; return ([x19 + 0x4c] == 2) && ([x19 + 0x90] == cur);`.

### Prime Suspect in `kernel/src/nt/alpc.cpp`
- `alpc.cpp:1668` returns `info.SequenceNo = p->arrivals + p->answers;` (`alpc.cpp:1462` similarly computes `in.sequence = ++taken + answers`).
- On `tid=219268`'s `CMR` client port (`k=2`), `p->answers` is ~20+ (all sync `op=0x0c/0x0a/0x03/0x14/0x17` replies), while `0x18007e080`'s `[x19+0x94]` (`seen_seq`) only increments inside `0x180072d30` (async `arrivals`, NOT sync `answers`)!
- Also check whether `state == 0` -> `1` on `id=1e40` (or `id=1e40` expecting `0x20` marker / Class A vs Class B).

## 3. Current Repo State (uncommitted)
- Prior modified files: `boot.cpp`, `ke.hpp`, `iocp.cpp`, `job.cpp`, `process.cpp`, `sync.cpp`, `token.cpp`, `token.hpp`, `wnf.cpp`, `dxgk.cpp`, `misc.cpp`, `session.cpp`, `alpc.cpp`, `win32k/message.cpp`.
- **Temp diagnostics added this session (remove during final cleanup!):**
  - `alpc.cpp`: `pn::g_dbg_tid`, `pn::dbg_log_tid()`, `[dbg-160-rx]`, `[dbg-alpc]` (now with `wid/k/fl/to/arr/ans/t0/t1/q`), `[dbg-qinfo0]`, full `len=160` CMR payload dump.
  - `sync.cpp`: `dbg_log_tid` in `NtWaitForSingleObject`, `NtWaitForMultipleObjects`, `NtWaitForAlertByThreadId`.
  - `iocp.cpp`: `dbg_log_tid` in `remove_packets`.
  - `win32k/message.cpp`: `dbg_log_tid` in `NtUserMsgWaitForMultipleObjectsEx`.
- Untracked: `scripts/__pycache__/`, `scripts/local/__pycache__/`, `scripts/local/re_dll.sh`.
- **Completed `ss97.log` result (`task-1194` finished!):**
  ```
  <3756> [dbg-160-rx] tid=30244 cmr160 t=3 arr=1 ans=41 seq=42 q=0 stk: 20e2df2df0 690120e2ddd400 ...
  <3756> [cui-rx] r=1 k=2 id=1e38 tid=30244 from=29328 len=160 av=20000000 op=0 vw=0 att=0 p=CMR |0 0 0 0 1 0 10000 0 50 0 14 170000 8 3 0 38 7560 7884 200002 10000 3 0 fc1fe04b 455460b7 72fe5589 a43d803d 200003 10000 2 ffffffff
  <3756> [dbg-alpc] tid=30244 wid=0 k=2 fl=0 to=0 arr=1 ans=41 t0=1 t1=40 q=0 p=\BaseNamedObjects\CoreMessagingRegistrar stk: 20e2df2df0 690120e2ddd400 ...
  ```
  - **Build timing:** `cmake=15.2s pack=1.9s install=1.9s`.
  - **`[dbg-qinfo0]` did NOT fire!** So `vtable[0x08]` (`0x18007dcf0`) was NOT called yet — `this->state` was `0` (not `1`), OR `vtable` is Class A (`0x180123c60` checking `msg[0x38] & 0x20`). `arr=1 ans=41 t0=1 t1=40 q=0 t=3 (LPC_DATAGRAM) fl=0 to=0`.

## 4. Exact Next Steps
1. On resume, focus directly on why `CoreMessaging.dll+0x72d30` on `tid=30244` (`k=2`, `CoreMessagingRegistrar` client port) returned `*out_done = 0` after receiving `id=1e38` (`t=3`, `arr=1`, `ans=41`, `q=0`) without calling `NtAlpcQueryInformation(0)` (check whether `0x180072d30` is Class A or Class B, why `state` was `0`, and whether `CMR` is supposed to send a `0x20` marker or `0x180072d30` is supposed to be called with `t=3` / `arr=1` / `msg[0x38]`).
2. Fix that root cause -> rebuild + test `test_sihost6.exe` (and `test_sihost4.exe` normal boot order). Check if `ShellAppRuntime` `op=0x1c` race also goes away.
3. Verify `SystemSettings.exe` renders (`screen_ss*.bmp` -> PNG).
4. Wire `CoreMessagingRegistrar` + `UMgrLaunchShellInfrastructureHost` + `ShellAppRuntime.exe` into `shell/logon.cpp:84-107`, update `ms-settings:` in `shell/files.cpp:336-360`, replace temp `.lnk` shortcuts.
5. Remove all temp debug logs from kernel files, clean temp files on phone, run `scripts/test_app.sh` + manual Start / File Explorer / Notepad checks before any release.

## 5. Playbook for Next AI (Fastest Way to Tackle This)
1. **Static RE first — do NOT trial-and-error rebuild:**
   - Use **`rizin`** (`rizin -q -e scr.color=0 -c "s 0x<va>; pd 30" <bin>`), **`pefile`** (Python), and **`llvm-objdump`** directly on the pulled ARM64X DLLs.
   - Helper script: `scripts/local/re_dll.sh <dll> [rizin-cmd]` caches pulled binaries in `~/.cache/pocketnt-re/`.
   - **ARM64 `.pdata` gotcha:** entries are **8 bytes** `(BeginRva, UnwindData)` (not 12-byte x64 entries).
   - **PAC/stack-frame gotcha:** logged return addresses like `1173a0e2ddd400` have ARM64 PAC bits in the top 16 bits — mask with `& 0xffffffffffff` before subtracting module base (e.g. `0x20e2d80000` for `CoreMessaging.dll` in `ss96`/`ss97`).
   - **No Python `capstone` module** on Termux Python 3.14 (use `rizin` or `llvm-objdump` for disasm, `pefile` for PE/IAT/exports/sections/bytes).
   - **Do NOT run `dpkg --configure -a`** (unrelated `oci-cli` triggers a heavy `cryptography` source build and risks OOMing Termux). If installing apt packages, use `apt-get download` + `dpkg -i --force-confold`.
2. **Start from the exact unanswered question (1 static RE pass before any rebuild):**
   - Look at `ss97.log`: `tid=30244` (`k=2`, `CoreMessagingRegistrar`) got `id=1e38` (`t=3` `LPC_DATAGRAM`, `arr=1 ans=41 t0=1 t1=40 seq=42 q=0`), did **NOT** call `NtAlpcQueryInformation(0)`, and looped back into `NtAlpcSendWaitReceivePort(CMR, wid=0, fl=0, to=0)` from `CoreMessaging.dll+0x72df0`.
   - Before touching kernel code, answer **in `CoreMessaging.dll`**:
     1. In `0x180072d30` (`0x180072d30..0x1800731c8`), is `CoreMessagingRegistrar` (`k=2`) using Class A (`0x1801e2020`, expects `0x20` marker) or Class B (`0x1801e2098`, calls `NtAlpcQueryInformation(0)`)?
     2. In `CMR` server side (`CoreMessaging.dll` `ServiceMain` `0x18009b750` / `op=0x14` & `0x17` handler), what does **Windows** send when a server joins a pending client? Does `CMR` send a `0x20` marker after `len=160` (`id=1e38`), or does `alpc` need to match a specific flag/attribute/type, or does `0x18005d3a0` expect `0x180072d30` to return `out_done=1`?
     3. Check `CoreMessaging.dll` `0x180072e68..0x180072f20` and `0x180072b30..0x180072cf0` — only rebuild once you have a **binary-confirmed hypothesis**.
3. **Fast build/test loop (when you DO have a confirmed hypothesis):**
   - `build/android` is already **Ninja + `ccache` + `-O2 -g0 -DNDEBUG`**. Always pass **`-j4`** (Termux has ~3.8 GiB free RAM, swap nearly full).
   - Always use `set -euo pipefail` before repacking/installing (so a compile error never silently installs the old APK!).
   - Repack via `build-apk/template.apk` + `llvm-strip --strip-debug` + `zip -q -0 -X -u` + `zipalign` + `apksigner` + `adb install -r` (~15s total incremental rebuild+repack+install).
   - Keep `timeout 25` for fast diagnostic runs (`test_sihost6.exe` reaches `id=1e38` in ~10s).
4. **Avoid wasted cycles:**
   - Do **not** re-investigate confirmed-working pieces: `\RPC Control\umpo`, dynamic WNF delivery, CoreUI/BAMO ALPC transport, `WaitCompletionPacket` syscalls, `NavigationServer_ViewActivator` skip, `c0000023` (`BUFFER_TOO_SMALL`) retries.
   - Ignore `ApplicationFrameHost.exe -Embedding` unless it shows up after `sihost` is fixed.

## 6. Key Local Files
- Current scratch (`/data/data/com.termux/files/home/.gemini/antigravity-cli/brain/08285a67-db4b-46c2-8c41-bd19fd9c1749/scratch/`): `sihost.exe`, `CoreMessaging.dll`, `CoreUIComponents.dll`, `ActivationClient.dll`, `rmclient.dll`, `SystemSettings.exe`, `ss94.log`, `ss95.log`, `ss96.log`, `ss97.log` (pending).
- Constraints: real phone only (no emulator), leave phone settings untouched, no `4` in version numbers, `-j4` builds.

## 7. Latest Static RE Breakthrough (just before pushing branch)
- Confirmed `id=1e38` (`t=3` `LPC_DATAGRAM`, `len=160`) parses as **complete** (`0x180072c9c` sets `[x29+0x10]=1`).
- Confirmed mathematically that `0x180072d30` **cannot** exit the `0x18005d3a0` drain loop on `id=1e38` alone:
  - **Class B** (`0x18007dd58`, callers `0x180058da8`/`0x18005d4c8`, client port `k=2`): exits only when `state == 2 && ++seen_seq == target_seq` (`0x18007e080`).
  - **Class A** (`0x18007d048`, callers `0x1800a6634`/`0x1800c837c`, server port `k=0`): exits only when `(msg[0x38] & 0x20) != 0` (`0x180123c60`). On `tid=219916` (`k=0`), `id=5a80` moved `state 0->1`, then `id=5ab8` sent `0x20` (`id=5abc`) to itself and exited.
- On `tid=30244` (`k=2`, `CMR` client), `id=1e38` was `arr=1, ans=41, q=0`, and `[dbg-qinfo0]` did **not** fire — so `0x180072fc0` moved `state 0->1` and re-entered `NtAlpcSendWaitReceivePort(CMR, wid=0, fl=0, to=0)` waiting for a **second** message from `CoreMessagingRegistrar` (`<3666>`).
- **Single fastest next move:** log `CoreMessagingRegistrar` (`<3666>`) ALPC sends/waits right after `id=1e38` (currently zero ALPC logs for `svchost` hosting `CMR`). Also note: once `state` reaches `1` and `Class B` calls `NtAlpcQueryInformation(0)`, `alpc.cpp:1668` currently returns `arrivals + answers` (`42`), not `arrivals` (`1`).

## 8. Branch Note (WIP — Do Not Merge As-Is)
- This branch (`test-settings-ui`) contains both real fixes and temporary debug logging (`[dbg-*]`, `[cui]`, `[cui-rx]`, `[cmr]`, `[ss-alpc]`, `[ss-wait*]`, `[alpc-drop]`, `[alpc-err]`, `[alpc-slow]`, `[job]`, `remote NtTerminateProcess`, etc.).
- Strip all temporary debug logs before opening any PR to upstream.

## 9. Latest Findings (2027-01-01, `ss102`–`ss104`)
- **Confirmed `CoreMessaging.dll` `0x180072d30` exit paths:** checks `0xC0000023` (`BUFFER_TOO_SMALL`, grow & retry), **`0xC0000001` (`STATUS_UNSUCCESSFUL`, resets `state=0`, returns `*out_done=1`)**, `0xC0000037` (`PORT_DISCONNECTED`), `0xC0000700` (`PORT_CLOSED`), and `0xC0000701` (`STATUS_MESSAGE_LOST`). Also confirmed `CoreMessaging.dll` uses `NtAssociateWaitCompletionPacket` / `NtCancelWaitCompletionPacket` (not `NtAlpcSetInformation`).
- **Two empty-queue hangs observed on `sihost.exe` main CoreUI thread:**
  1. **Hang A (`CoreMessagingRegistrar` `k=2` client port):** `CoreMessagingRegistrar` sends one `LPC_DATAGRAM` (`len=160`, `f=0x10000`, `t=3`) to `sihost`'s main thread (`arr=1 ans=41`) and never sends a second message. Because `state` starts at `0`, `0x180072d30` transitions `0 -> 1` and re-enters `NtAlpcSendWaitReceivePort(CMR, 0, NULL, NULL, ..., NULL)` with `q=0`. (Note: `alpc.cpp` also computes `AlpcBasicInformation.SequenceNo = p->arrivals + p->answers`, which won't match `Class B`'s `seen_seq` counter once `state` reaches `1`.)
  2. **Hang B (`CoreUI` `k=0` server port, e.g. `1a6cbacb...` / `f0af79ee...`):** after a `0x20` marker (`id=576c`/`56f4`) drains the queue to `q=0`, `sihost` pops IOCP packet(s) and re-enters `0x180072d30` with `q=0` (`arr=3`/`7`, unchanged since the marker drain).
- **Diagnostic probe result (`ss103`/`ss104`, NOT committed):** returning `0xC0000001` after a 200ms empty-queue wait on `sihost`'s main thread unblocked both hangs (3 times in `ss104`): `SystemSettings.exe` connected to `sihost`'s CoreUI port and progressed past `NavigationServer_ClientViewCreator`, `id=58f4` sync call, `NavigationServer_WindowManager`, `NavigationServer_ClientSessionManager`, and `RotationManager` (still no rendered frame yet; `screen_ss104.bmp` is 1 color). `ShellAppRuntime.exe` subsequently hit `msctf.serverDefault1 not found` and looped sending `len=200/208` -> `len=148` to `CMR`.
- **Note:** `ss104` ran with temporary probe edits in `kernel/src/nt/alpc.cpp` (and extra WCP logging in `kernel/src/nt/iocp.cpp` for `ss105`), intentionally left uncommitted so this branch stays clean of the experimental probe.

## 10. Latest Progress (2027-01-01, `ss105`–`ss115`)
- **Upstream sync & cherry-picks:**
  - Cherry-picked 3 UniGetUI/DComp/IOCP fixes onto `test-settings-ui`: `2caf50ba` (avoid queuing IOCP/APC/event on synchronous `NT_ERROR` returns), `783e0685` (do not let an empty DComp channel overwrite another channel's overlay), and `fc557a3a` (DWM backdrop color behind `WS_EX_NOREDIRECTIONBITMAP` windows). Skipped `feat-mica-backdrop` (`608ce155`) for now.
  - Merged `origin/main` (`fcddedbc`) into `test-settings-ui` as `036f1bf0`. Resolved conflicts in `host.cpp`, `scripts/build_driver.sh`, `fs.cpp`, and `token.cpp` (adopted upstream's `security_attributes()` while keeping our `logon_of()` fallback).
  - Merged PR #1232 (`1e2bb9a0`, fixing canceled ALPC calls / empty receive on completion-port-backed ports) as `3b2387a9`, and added **`|| po->watched`** in `kernel/src/nt/alpc.cpp` so ports monitored via `NtAssociateWaitCompletionPacket` (like `CoreMessaging.dll`) also return `STATUS_UNSUCCESSFUL` (`0xC0000001`) immediately when empty. This replaces the earlier `cm_drain_empty` / `dbg_probe_cmr` workarounds completely.
- **Verified in `ss114.log` (`3b2387a9`, PR #1232 + `po->watched`):**
  - `UMgrLaunchShellInfrastructureHost: 0x00000000`
  - `ActivateApplication: 0x00000000 pid=108928`
  - `test_aam3.exe exit: 0x00000000`
  - **`Settings` appears on the taskbar as the active item** in `screen_ss114.bmp` (no rendered window pixels yet; previous `[dcomp-ss]` runs reached `commit=1 roots=0`).
  - Zero `0x80270233` (`ConnectToWindowManager`) timeouts and zero hangs/crashes.
- **Major catch for next session:**
  - `test_sihost6.cpp` was calling `TerminateProcess(pi_rt.hProcess, 0)` on `ShellAppRuntime.exe` 5s after `test_aam3.exe` exited, causing `OLECCF25B4C65BC2B2B76CAD4B1E8E5 not found` and triggering PocketNT to restart the desktop while `SystemSettings.exe` was still running!
  - `test_sihost7.cpp` (replaces `Sleep(5000); TerminateProcess(...)` with `WaitForSingleObject(pi_rt.hProcess, 120000);`) was started in `ss115` (cancelled early to wrap up); first run printed `ActivateApplication: 0x80040900 pid=139360` — check if that was a one-off timing issue or needs retrying.
- **Unimplemented syscalls seen in `SystemSettings.exe` (`ss114.log`):**
  - `NtUserGetResizeDCompositionSynchronizationObject` (`0x1484`) — called twice on HWND `1001e`
  - `NtUserGetCurrentDpiInfoForWindow` (`0x1436`) — called 3 times on `10002`/`1001e`
  - `NtUserGetInputLocaleInfo` (`0x1453`), `NtUserLockCursor` (`0x14d0`), `NtUserSetInputServiceState` (`0x1566`), `NtCreateThreadStateChange` (`0xca`)
  - `[win32k] SetWindowLong index -40 is not supported`
- **Desktop shortcut note:** `Desktop\Settings.lnk` -> `run_settings.bat` currently exits `0x1` because the interactive desktop runs as User, not `--system` (`WTSQueryUserToken` fails). Proper launch needs `shell/logon.cpp` wiring (`SYSTEM`) + `ms-settings:` in `shell/files.cpp`.
- **Stash:** `git stash@{0}` (`temp-dbg2`) still holds the old pre-PR-#1232 debug/workaround edits (safe to drop once no longer needed).
- **Exact next steps:**
  1. Re-run `test_sihost7.exe` with `[dcomp-ss]` logging to see what `SystemSettings.exe` commits to DirectComposition when `ShellAppRuntime.exe` stays alive (and verify why `ss115` returned `0x80040900` vs `ss114`'s `0x00000000`).
  2. Investigate `NtUserGetResizeDCompositionSynchronizationObject` (`0x1484`) / `NtUserGetCurrentDpiInfoForWindow` (`0x1436`) / `SetWindowLong(-40)` if `SystemSettings.exe` stays at `roots=0`.
  3. Wire `CoreMessagingRegistrar` + `UMgrLaunchShellInfrastructureHost` + `ShellAppRuntime.exe` into `shell/logon.cpp` and `ms-settings:` into `shell/files.cpp`.
  4. Strip temporary debug logs and run `scripts/test_app.sh` + manual Start / File Explorer / Notepad checks before any release.

## 11. Latest Progress (2027-01-01, `ss116`–`ss119`)
- **Added 2 missing `win32k` syscalls called by `SystemSettings.exe`:**
  - `NtUserGetCurrentDpiInfoForWindow` (`0x1436`) in `kernel/src/win32k/misc.cpp` (mirrors `NtGdiGetCurrentDpiInfo`, returning the 12-byte struct with `system_dpi() * 100 / 96` at offset `+8`).
  - `NtUserGetResizeDCompositionSynchronizationObject` (`0x1484`) in `kernel/src/win32k/dcomp.cpp` (returns a manual-reset signaled `Event` handle in `*arg1` so callers do not get `STATUS_NOT_IMPLEMENTED` / an uninitialized handle).
- **Major breakthrough in `ss118.log` (with both new syscalls + `test_sihost7.exe`):**
  - `ActivateApplication: 0x00000000 pid=28944`, `test_aam3.exe exit: 0x00000000`.
  - Both `0x1436` and `0x1484` warnings disappeared completely.
  - `SystemSettings.exe` connected to `ShellAppRuntime.exe`'s CoreUI server (`e39b687f-a998-466f-809b-24e0d8ecdf56`), called **`CreateHwndTarget hwnd=1001e topmost=0`**, and executed **6,725 DirectComposition batch commands** (up from 24 in `ss117`!).
  - Hit `[dxgk] a frame of format 65 is not supported` (`DXGI_FORMAT_A8_UNORM`) right after building the visual tree, and hit `timeout 55` before `commit=2`.
- **Remaining mystery to solve next (`ss118` vs `ss119` timing race):**
  - In `ss119` (same two syscalls, per-command `op=` log disabled, `timeout 120`), `SystemSettings.exe` stayed at `commit=1 roots=0` without calling `CreateHwndTarget` or connecting to `ShellAppRuntime.exe`'s CoreUI server (`e39b687f...`). It stopped on its UI thread after the `TextInputServerDefault1` (`op=0x18`) CMR replies without receiving `[alpc-err] res=c0000001` on `sihost`'s CoreUI port.
  - Investigate: (1) why `ss118` proceeded past `TextInputServerDefault1` / `CapabilityAccessManagerClient.dll` into `CreateHwndTarget` while `ss119` did not (timing of `op=` logging vs CoreUI drain), and (2) add `DXGI_FORMAT_A8_UNORM` (format `65`) support in `dxgk.cpp` once `CreateHwndTarget` reproduces reliably.
