#!/usr/bin/env python3
"""Builds a PocketNT root filesystem from a Windows 11 ARM64 install image.

The image (an .esd or .wim from Microsoft) is not part of this repository; no Windows file
is. This script extracts what PocketNT uses into a staging directory once, then makes the
root from it: System32 and the few directories beside it that the shell, the services and
themes read, the registry hives, a user profile and our own Direct3D driver.

With --small the root has only the console programs listed below plus every DLL they need:
their imports and delay imports, followed through the API set schema of the same image.
That is a few hundred MB instead of four GB; services, Explorer, .NET and Direct3D are not in it.

With --edge the root also has the image's Microsoft Edge, another 750 MB.

usage: make_rootfs.py --image win11_arm64.esd [--index 6] [--stage DIR] [--out rootfs] [--small] [--edge]
Needs wimlib-imagex (brew install wimlib / apt install wimtools).
"""
import argparse
import glob
import os
import re
import shutil
import struct
import subprocess
import sys

# Programs of a --small root, by file name in System32.
PROGRAMS = """
cmd.exe notepad.exe regedt32.exe winver.exe conhost.exe
attrib.exe chcp.com choice.exe clip.exe comp.exe fc.exe find.exe findstr.exe fsutil.exe
hostname.exe label.exe mode.com more.com reg.exe sort.exe systeminfo.exe tasklist.exe
timeout.exe tree.com where.exe whoami.exe xcopy.exe certutil.exe expand.exe ipconfig.exe
ping.exe robocopy.exe taskkill.exe icacls.exe cscript.exe forfiles.exe doskey.exe help.exe
""".split()

# Loaded by name at run time (LoadLibrary), so no import table mentions them.
DYNAMIC = """
kernel.appcore.dll winbrand.dll cmdext.dll uxtheme.dll propsys.dll windows.storage.dll
ntmarta.dll cryptbase.dll bcryptprimitives.dll sechost.dll msctf.dll textinputframework.dll
coremessaging.dll coreuicomponents.dll wintypes.dll profapi.dll userenv.dll imm32.dll
msimg32.dll dwmapi.dll comctl32.dll ulib.dll ifsutil.dll fsutilext.dll version.dll
sspicli.dll netutils.dll wkscli.dll ws2_32.dll mswsock.dll iphlpapi.dll dnsapi.dll
winnsi.dll nsi.dll rsaenh.dll cryptsp.dll clbcatq.dll apphelp.dll riched20.dll msftedit.dll
msxml6.dll urlmon.dll iertutil.dll srvcli.dll dbghelp.dll dbgcore.dll
""".split()

FONTS = "simsun.ttc msyh.ttc msyhbd.ttc consola.ttf segoeui.ttf arial.ttf cour.ttf tahoma.ttf marlett.ttf".split()

HIVES = ["SYSTEM", "SOFTWARE", "DEFAULT", "SAM", "SECURITY"]

# What a whole root is made of: files of System32 by type (no drivers, no installers' data), and
# other parts of the Windows directory.
TYPES = "dll exe com drv nls ocx cpl tlb acm ax msc tsp scr rs uce mof json xsl xslt vbs js cmd bat dat gif png ico rll ime tbl wsf ini rsp inf xml bin iec".split()
PARTS = """Cursors Fonts Globalization Registration Branding ShellComponents ShellExperiences SystemResources Web resources en-US {lang}
explorer.exe notepad.exe regedit.exe WindowsShell.Manifest System32/en-US System32/{lang} System32/drivers/etc System32/WinMetadata""".split()

# .NET Framework as ARM64 code, its assemblies, PowerShell, the snap-ins, the management classes and
# the sounds, the colour profiles; the same .NET Framework for x64 programs, the lists that sign Windows' files, and what
# Windows Update's agent needs.
# Extracted on their own, so that a stage made before they were wanted gets them too.
LATER = """Microsoft.NET/FrameworkArm64 Microsoft.NET/assembly/GAC_MSIL Microsoft.NET/assembly/GAC_Arm64
assembly/GAC_MSIL assembly/GAC_Arm64 assembly/GAC_64 System32/WindowsPowerShell System32/wbem System32/Dism Media System32/spool/drivers/color
Microsoft.NET/Framework64 Microsoft.NET/assembly/GAC_64 System32/CatRoot System32/catroot2
System32/Speech SysWOW64/Speech System32/Speech_OneCore SysWOW64/Speech_OneCore
Speech/Common Speech/Engines/TTS Speech/Engines/Lexicon Speech_OneCore/Engines/TTS
UUS/uusp.json UUS/arm64/UusBrain.dll UUS/arm64/wuapicore.dll UUS/arm64/wupscore.dll UUS/arm64/wutrust.dll
UUS/arm64/en-US/wuapicore.dll.mui UUS/arm64/{lang}/wuapicore.dll.mui""".split()

EDGE = "Program Files (x86)/Microsoft/Edge"
MENU = "ProgramData/Microsoft/Windows/Start Menu"
COMMON = "Program Files/Common Files"  # OLE DB and ADO, above all

AUDIO = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "build", "guest", "pntaudio.dll")
DRIVER = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "build", "guest", "pntd3d.dll")
SHELL = os.path.join(os.path.dirname(DRIVER), "pntshell.exe")

# Files that replace their System32 namesakes. Windows picks common controls 6 out of WinSxS
# through the activation context a program's manifest asks for; we have no activation
# contexts yet, so every program gets version 6, which also does what version 5 did.
# Their strings and dialogs are in files by language that belong to the version, and to no other.
OVERRIDES = {
    "comctl32.dll": "/Windows/WinSxS/arm64_microsoft.windows.common-controls_6595b64144ccf1df_6.0.*/comctl32.dll",
}
MUI_OVERRIDES = {
    "comctl32.dll.mui": "/Windows/WinSxS/arm64_microsoft.windows.c..-controls.resources_6595b64144ccf1df_6.0.*_{lang}_*/comctl32.dll.mui",
}


def run(cmd):
    print("+", " ".join(cmd), flush=True)
    subprocess.run(cmd, check=True)


# ---- PE files -------------------------------------------------------------------------------

class PE:
    def __init__(self, path):
        with open(path, "rb") as f:
            self.data = f.read()
        d = self.data
        if d[:2] != b"MZ":
            raise ValueError("not MZ")
        pe = struct.unpack_from("<I", d, 0x3C)[0]
        if d[pe:pe + 4] != b"PE\0\0":
            raise ValueError("not PE")
        nsec, = struct.unpack_from("<H", d, pe + 6)
        opt_size, = struct.unpack_from("<H", d, pe + 20)
        opt = pe + 24
        magic, = struct.unpack_from("<H", d, opt)
        dirs = opt + (112 if magic == 0x20B else 96)
        ndirs, = struct.unpack_from("<I", d, dirs - 4)
        self.dirs = [struct.unpack_from("<II", d, dirs + 8 * i) for i in range(ndirs)]
        self.sections = []
        sh = opt + opt_size
        for i in range(nsec):
            name = d[sh:sh + 8].rstrip(b"\0").decode("latin-1")
            vsize, va, rsize, raw = struct.unpack_from("<IIII", d, sh + 8)
            self.sections.append((name, va, max(vsize, rsize), raw, rsize))
            sh += 40

    def off(self, rva):
        for _, va, size, raw, rsize in self.sections:
            if va <= rva < va + size and rva - va < rsize:
                return raw + rva - va
        return None

    def cstr(self, rva):
        o = self.off(rva)
        if o is None:
            return ""
        e = self.data.index(b"\0", o)
        return self.data[o:e].decode("latin-1")

    def imports(self):
        names = []
        if len(self.dirs) > 1 and self.dirs[1][0]:  # import directory: 20-byte descriptors
            o = self.off(self.dirs[1][0])
            while o is not None:
                desc = struct.unpack_from("<IIIII", self.data, o)
                if not any(desc):
                    break
                names.append(self.cstr(desc[3]))
                o += 20
        if len(self.dirs) > 13 and self.dirs[13][0]:  # delay imports: 32-byte descriptors
            o = self.off(self.dirs[13][0])
            while o is not None:
                desc = struct.unpack_from("<IIIIIIII", self.data, o)
                if not any(desc):
                    break
                names.append(self.cstr(desc[1]))
                o += 32
        return [n for n in names if n]

    def section(self, name):
        for n, va, size, raw, rsize in self.sections:
            if n == name:
                return self.data[raw:raw + rsize]
        return None


# ---- API sets -------------------------------------------------------------------------------

def load_apisets(path):
    """Schema version 6: maps a contract name, minus its last '-N', to its host DLL."""
    s = PE(path).section(".apiset")
    version, size, flags, count, entries, hashes, factor = struct.unpack_from("<7I", s, 0)
    if version != 6:
        raise ValueError("API set schema version %d" % version)

    def name(off, length):
        return s[off:off + length].decode("utf-16-le")

    table = {}
    for i in range(count):
        eflags, noff, nlen, hlen, voff, vcount = struct.unpack_from("<6I", s, entries + 24 * i)
        contract = name(noff, hlen).lower()
        host = ""
        for k in range(vcount):
            vflags, vnoff, vnlen, vvoff, vvlen = struct.unpack_from("<5I", s, voff + 20 * k)
            if vvlen and (not host or not vnlen):  # the default host has no importing name
                host = name(vvoff, vvlen)
        table[contract] = host.lower()
    return table


def resolve(name, apisets):
    n = name.lower()
    if n.startswith(("api-ms-", "ext-ms-")):
        base = n[:-4] if n.endswith(".dll") else n
        base = base[:base.rfind("-")]
        return apisets.get(base, "")
    return n


def copy_tree(src, dst):
    """Copies a directory into one that may exist, whose names may differ in case."""
    os.makedirs(dst, exist_ok=True)
    there = {n.lower(): n for n in os.listdir(dst)}
    for e in os.scandir(src):
        to = os.path.join(dst, there.get(e.name.lower(), e.name))
        if e.is_dir(follow_symlinks=False):
            copy_tree(e.path, to)
        elif e.is_file(follow_symlinks=False):
            shutil.copy2(e.path, to)


# ---- the root -------------------------------------------------------------------------------

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--image", required=True, help="Windows 11 ARM64 install.esd or install.wim")
    ap.add_argument("--index", default="6", help="image index (6: Windows 11 Pro in consumer ESDs)")
    ap.add_argument("--stage", default=None, help="where System32 is extracted (reused)")
    ap.add_argument("--out", default="rootfs")
    ap.add_argument("--lang", default="zh-CN", help="UI language of the image")
    ap.add_argument("--small", action="store_true", help="console programs and what they import only")
    ap.add_argument("--edge", action="store_true", help="also Microsoft Edge")
    a = ap.parse_args()
    stage = a.stage or os.path.join(os.path.dirname(os.path.abspath(a.image)), "stage")
    sys32_stage = os.path.join(stage, "Windows", "System32")

    if not os.path.isdir(sys32_stage):
        os.makedirs(stage, exist_ok=True)
        # The image's names are matched with their case.
        types = sorted({v for t in TYPES for v in (t, t.upper(), t.capitalize())})
        run(["wimlib-imagex", "extract", a.image, a.index] + ["/Windows/System32/*." + t for t in types] +
            ["/Windows/" + part.format(lang=a.lang) for part in PARTS] +
            ["--dest-dir=" + stage, "--no-acls", "--nullglob", "--preserve-dir-structure"])
    missing_parts = [p for p in (q.format(lang=a.lang) for q in LATER) if not os.path.exists(os.path.join(stage, "Windows", p))]
    if missing_parts and not a.small:
        run(["wimlib-imagex", "extract", a.image, a.index] + ["/Windows/" + p for p in missing_parts] +
            ["--dest-dir=" + stage, "--no-acls", "--nullglob", "--preserve-dir-structure"])
    extra = os.path.join(stage, "extra")
    if not os.path.isdir(extra):
        os.makedirs(extra)
        run(["wimlib-imagex", "extract", a.image, a.index] +
            ["/Windows/System32/config/" + h for h in HIVES] + ["/Users/Default/NTUSER.DAT",
             "--dest-dir=" + extra, "--no-acls", "--nullglob", "--preserve-dir-structure"])

    if not a.small:
        if not os.path.isdir(os.path.join(stage, COMMON)):
            run(["wimlib-imagex", "extract", a.image, a.index, "/" + COMMON, "--dest-dir=" + stage, "--no-acls",
                 "--nullglob", "--preserve-dir-structure"])
        copy_tree(os.path.join(stage, COMMON), os.path.join(a.out, COMMON))
    if a.edge:
        if not os.path.isdir(os.path.join(stage, EDGE)):
            run(["wimlib-imagex", "extract", a.image, a.index, "/" + EDGE, "--dest-dir=" + stage, "--no-acls",
                 "--nullglob", "--preserve-dir-structure"])
        copy_tree(os.path.join(stage, EDGE), os.path.join(a.out, EDGE))

    menus = os.path.join(stage, "menus")  # the Start menu's shortcuts: everyone's, and those of a new user
    if not os.path.isdir(menus):
        os.makedirs(menus)
        run(["wimlib-imagex", "extract", a.image, a.index, "/" + MENU, "/Users/Default/AppData/Roaming/Microsoft",
             "--dest-dir=" + menus, "--no-acls", "--nullglob", "--preserve-dir-structure"])

    over_dir = os.path.join(stage, "overrides")
    languages = [a.lang, "en-US"] if a.lang.lower() != "en-us" else ["en-US"]
    wanted = [(name, name, pattern) for name, pattern in OVERRIDES.items()]
    wanted += [(name, os.path.join(lang, name), pattern.format(lang=lang.lower()))
               for lang in languages for name, pattern in MUI_OVERRIDES.items()]
    for name, target, pattern in wanted:
        target = os.path.join(over_dir, target)
        if os.path.exists(target):
            continue
        os.makedirs(os.path.dirname(target), exist_ok=True)
        tmp = os.path.join(over_dir, "tmp")
        run(["wimlib-imagex", "extract", a.image, a.index, pattern, "--dest-dir=" + tmp, "--no-acls",
             "--nullglob", "--preserve-dir-structure"])
        found = [os.path.join(r, f) for r, _, fs in os.walk(tmp) for f in fs if f.lower() == name]
        if found:  # the newest version, by the numbers in its directory's name
            shutil.move(max(found, key=lambda f: [int(n) for n in re.search(r"_(6\.0[.0-9]+)_", f)[1].split(".")]), target)
        shutil.rmtree(tmp, ignore_errors=True)
    overrides = {f.lower(): os.path.join(over_dir, f) for f in os.listdir(over_dir)
                 if os.path.isfile(os.path.join(over_dir, f))}

    by_lower = {f.lower(): f for f in os.listdir(sys32_stage)}
    def source(n):
        return overrides.get(n) or os.path.join(sys32_stage, by_lower[n])
    apisets = load_apisets(os.path.join(sys32_stage, by_lower["apisetschema.dll"]))

    # Everything, or the closure of what the programs import.
    have, missing = set(), set()
    want = ["ntdll.dll", "apisetschema.dll", "kernel32.dll", "kernelbase.dll"] + PROGRAMS + DYNAMIC if a.small else []
    if not a.small:
        copy_tree(os.path.join(stage, "Windows"), os.path.join(a.out, "Windows"))
        # WPF looks for the lists of fonts that make up its own in this directory on every 64-bit Windows.
        net = os.path.join(a.out, "Windows", "Microsoft.NET")
        lists = os.path.join(net, "Framework64", "v4.0.30319", "WPF")
        os.makedirs(lists, exist_ok=True)
        for f in glob.glob(os.path.join(net, "FrameworkArm64", "v4.0.30319", "WPF", "*.CompositeFont")):
            shutil.copy2(f, lists)
        have = {n for n in by_lower if n in overrides}
    while want:
        n = resolve(want.pop(), apisets)
        if not n or n in have:
            continue
        if n not in by_lower:
            missing.add(n)
            continue
        have.add(n)
        try:
            want.extend(PE(source(n)).imports())
        except (ValueError, struct.error) as e:
            print("warning: %s: %s" % (n, e))
    sys32 = os.path.join(a.out, "Windows", "System32")
    os.makedirs(sys32, exist_ok=True)
    total = 0
    for n in sorted(have):
        src = source(n)
        shutil.copy2(src, os.path.join(sys32, by_lower[n]))
        total += os.path.getsize(src)
        for lang in languages:  # message resources
            mui = os.path.join(over_dir, lang, n + ".mui")
            if not os.path.exists(mui):
                mui = os.path.join(sys32_stage, lang, by_lower[n] + ".mui")
            if os.path.exists(mui):
                os.makedirs(os.path.join(sys32, lang), exist_ok=True)
                shutil.copy2(mui, os.path.join(sys32, lang, by_lower[n] + ".mui"))
                total += os.path.getsize(mui)
    for f in os.listdir(sys32_stage):  # code page and locale tables
        if f.lower().endswith(".nls"):
            shutil.copy2(os.path.join(sys32_stage, f), sys32)

    if os.path.exists(DRIVER):
        for f in ("pntd3d.dll", "pntd3d64.dll", "pntcamera.dll", "pntcamera64.dll", "pntmf.dll", "pntmf64.dll", "pntdevenum.dll", "pntdevenum64.dll", "pntui.dll", "pntui64.dll", "pntgl.dll", "pntgl64.dll", "pntvk.dll", "pntvk64.dll"):  # for ARM64 programs, and for x64 ones
            src = os.path.join(os.path.dirname(DRIVER), f)
            if os.path.exists(src):
                shutil.copy2(src, sys32)
        vk_json = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "driver", "vulkan", "pntvk.json")
        if os.path.exists(vk_json):
            shutil.copy2(vk_json, sys32)
    elif not a.small:
        print("warning: no %s (scripts/build_driver.sh): Direct3D will be drawn by WARP" % os.path.relpath(DRIVER))
    if os.path.exists(AUDIO):
        for f in (AUDIO, AUDIO.replace(".dll", "64.dll")):
            shutil.copy2(f, sys32)
    elif not a.small:
        print("warning: no %s (scripts/build_driver.sh): there will be no sound" % os.path.relpath(AUDIO))
    if os.path.exists(SHELL):
        shutil.copy2(SHELL, sys32)
    else:
        print("warning: no %s (scripts/build_shell.sh): there will be no desktop" % os.path.relpath(SHELL))

    # Registry, profile, fonts, the usual directories.
    cfg = os.path.join(sys32, "config")
    os.makedirs(cfg, exist_ok=True)
    for h in HIVES:
        src = os.path.join(extra, "Windows", "System32", "config", h)
        if os.path.exists(src) and not os.path.exists(os.path.join(cfg, h)):
            shutil.copy2(src, cfg)
    ntuser = os.path.join(extra, "Users", "Default", "NTUSER.DAT")
    for prof in ("Default", "user"):
        d = os.path.join(a.out, "Users", prof)
        os.makedirs(d, exist_ok=True)
        if os.path.exists(ntuser) and not os.path.exists(os.path.join(d, "NTUSER.DAT")):
            shutil.copy2(ntuser, d)
    for sub in ("AppData/Local/Temp", "AppData/Roaming", "Desktop", "Documents", "Downloads"):
        os.makedirs(os.path.join(a.out, "Users", "user", sub), exist_ok=True)
    for d in ("ProgramData/Microsoft/Windows/AppRepository", "ProgramData/Microsoft/Windows/Start Menu/Programs",
              "Program Files", "Windows/Temp", "Windows/INF", "Windows/System32/LogFiles", "Windows/Installer", "Windows/SystemTemp", "Windows/System32/winevt/Logs", "Users/Public/Desktop"):
        os.makedirs(os.path.join(a.out, d), exist_ok=True)
    if not a.small:
        copy_tree(os.path.join(menus, MENU), os.path.join(a.out, MENU))
        for prof in ("Default", "user"):
            copy_tree(os.path.join(menus, "Users", "Default"), os.path.join(a.out, "Users", prof))
    fonts_src = os.path.join(stage, "Windows", "Fonts")
    fonts = os.path.join(a.out, "Windows", "Fonts")
    os.makedirs(fonts, exist_ok=True)
    if a.small:  # comparing strings needs the sorting tables
        sorting = os.path.join(stage, "Windows", "Globalization")
        if not os.path.isdir(sorting):  # a stage from before they were extracted
            run(["wimlib-imagex", "extract", a.image, a.index, "/Windows/Globalization", "--dest-dir=" + stage,
                 "--no-acls", "--nullglob", "--preserve-dir-structure"])
        copy_tree(sorting, os.path.join(a.out, "Windows", "Globalization"))
    if a.small and os.path.isdir(fonts_src):
        lower = {f.lower(): f for f in os.listdir(fonts_src)}
        for f in FONTS:
            if f in lower:
                shutil.copy2(os.path.join(fonts_src, lower[f]), fonts)

    if a.small:
        print("%d modules, %.1f MB in %s" % (len(have), total / 1e6, sys32))
    else:
        print("%d files in %s" % (len(os.listdir(sys32)), sys32))
    if missing:
        print("not in the image (fine if optional): " + " ".join(sorted(missing)))


if __name__ == "__main__":
    main()
