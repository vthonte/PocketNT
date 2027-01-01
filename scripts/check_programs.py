#!/usr/bin/env python3
"""Asks the makers' servers whether they still have the programs the app offers ("Get programs"), and compares their SHA-256.

They are read from Programs.java and SevenZip.java, so there is one list only. The same is asked of the newest versions, which the app
takes from the lists of Scoop (Newest.java). What has no SHA-256 there, because it is always the
newest, only has to be there, in about the size the app names.
"""
import hashlib
import json
import pathlib
import re
import sys
import time
import urllib.request

APP = pathlib.Path(__file__).resolve().parent.parent / "app/src/com/pocketnt/app"


def programs():
    seven = dict(re.findall(r'String (\w+) = "([^"]+)"', (APP / "SevenZip.java").read_text(encoding="utf-8")))
    text = (APP / "Programs.java").read_text(encoding="utf-8")
    found = re.findall(r'new Program\("\w+", "([^"]+)",[^;]*?(\d+), \d+, (null|"\w+"|SevenZip\.SHA256),\s*("[^"]+"|SevenZip\.ADDRESS)\)', text)
    if not found or len(found) != text.count("new Program("):
        sys.exit("Programs.java is not as this script expects it")
    value = {"null": None, "SevenZip.SHA256": seven["SHA256"], "SevenZip.ADDRESS": seven["ADDRESS"]}
    return [(name, int(mb), value.get(sha, sha.strip('"')), value.get(url, url.strip('"'))) for name, mb, sha, url in found]


def newest():
    """The versions in Scoop's lists. An entry that the app would not take has an address that is not there."""
    text = (APP / "Newest.java").read_text(encoding="utf-8")
    server = re.search(r'"(https://raw[^"]+)"', text)[1]
    found = re.findall(r'\{"\w+", "(\w+)", "(\w+)", "(https://[^"]+)"\}', text)
    if not found:
        sys.exit("Newest.java is not as this script expects it")
    for bucket, name, maker in found:
        with urllib.request.urlopen(server % (bucket, name), timeout=60) as answer:
            entry = json.load(answer)
        file = entry["architecture"].get("arm64", {})
        ok = file.get("url", "").startswith(maker) and re.fullmatch("[0-9a-f]{64}", file.get("hash", ""))
        yield f"{name} {entry['version']}", 0, file.get("hash") or "none", file["url"] if ok else maker + "not-as-expected"


def wrong(mb, sha256, url):
    """What is wrong with it, None if nothing is."""
    request = urllib.request.Request(url, method="GET" if sha256 else "HEAD", headers={"User-Agent": "PocketNT"})
    for turn in range(3):
        time.sleep(turn * 5)
        try:
            with urllib.request.urlopen(request, timeout=60) as answer:
                if not sha256:
                    got = int(answer.headers.get("Content-Length", 0)) >> 20
                    return None if mb / 2 < got < mb * 2 else f"{got} MB instead of about {mb}"
                got = hashlib.file_digest(answer, "sha256").hexdigest()
                return None if got == sha256 else f"SHA-256 is {got}"
        except OSError as e:  # HTTPError is one
            problem = str(e)
    return problem


bad = 0
for name, mb, sha256, url in dict.fromkeys(programs() + list(newest())):
    problem = wrong(mb, sha256, url)
    print(f"{name}: {problem or 'ok'}  {url}")
    bad += problem is not None
sys.exit(1 if bad else 0)
