#!/usr/bin/env python3
"""Finds what the built app uses of Android that its oldest supported version does not have.

    scripts/check_api.py DEXDUMP API_VERSIONS_XML CLASSES_DEX

build_apk.sh runs it. Such a call compiles, and ends the app on the older phone only.
"""
import re
import subprocess
import sys
import xml.etree.ElementTree as ET

OLDEST = 29  # Android 10

# Used only after a look at Build.VERSION.SDK_INT.
GUARDED = {
    "android/os/CombinedVibration.startParallel()Landroid/os/CombinedVibration$ParallelCombination;",
    "android/os/CombinedVibration$ParallelCombination.addVibrator(ILandroid/os/VibrationEffect;)Landroid/os/CombinedVibration$ParallelCombination;",
    "android/os/CombinedVibration$ParallelCombination.combine()Landroid/os/CombinedVibration;",
    "android/os/VibratorManager.cancel()V",
    "android/os/VibratorManager.getVibratorIds()[I",
    "android/os/VibratorManager.vibrate(Landroid/os/CombinedVibration;)V",
    "android/view/InputDevice.getVibratorManager()Landroid/os/VibratorManager;",
    "android/view/Window.setDecorFitsSystemWindows(Z)V",
    "android/view/Window.getInsetsController()Landroid/view/WindowInsetsController;",
    "android/view/WindowInsetsController.hide(I)V",
    "android/view/WindowInsetsController.setSystemBarsAppearance(II)V",
    "android/view/WindowInsetsController.setSystemBarsBehavior(I)V",
    "android/view/WindowInsets.CONSUMED",
    "android/view/WindowInsets.getInsets(I)Landroid/graphics/Insets;",
    "android/view/WindowInsets.getInsetsIgnoringVisibility(I)Landroid/graphics/Insets;",
    "android/view/WindowInsets.getRoundedCorner(I)Landroid/view/RoundedCorner;",
    "android/view/RoundedCorner.getRadius()I",
    "android/view/WindowInsets$Type.displayCutout()I",
    "android/view/WindowInsets$Type.ime()I",
    "android/view/WindowInsets$Type.navigationBars()I",
    "android/view/WindowInsets$Type.systemBars()I",
    "android/app/UiModeManager.setApplicationNightMode(I)V",
    "android/os/Environment.isExternalStorageManager()Z",
    "android/os/Build.SOC_MANUFACTURER",
    "android/os/Build.SOC_MODEL",
    "android/app/ActivityManager.getHistoricalProcessExitReasons(Ljava/lang/String;II)Ljava/util/List;",
    "android/app/ApplicationExitInfo.getImportance()I",
    "android/app/ApplicationExitInfo.getProcessName()Ljava/lang/String;",
    "android/app/ApplicationExitInfo.getRss()J",
    "android/app/ApplicationExitInfo.getDescription()Ljava/lang/String;",
    "android/app/ApplicationExitInfo.getReason()I",
    "android/app/ApplicationExitInfo.getStatus()I",
    "android/app/ApplicationExitInfo.getTimestamp()J",
    "android/view/WindowManager$LayoutParams.setKeyboardCaptureEnabled(Z)V",
    "android/app/LocaleConfig.<init>(Landroid/content/Context;)V",
    "android/app/LocaleConfig.getSupportedLocales()Landroid/os/LocaleList;",
    "android/app/LocaleManager.getApplicationLocales()Landroid/os/LocaleList;",
    "android/app/LocaleManager.setApplicationLocales(Landroid/os/LocaleList;)V",
    "android/app/Activity.getOnBackInvokedDispatcher()Landroid/window/OnBackInvokedDispatcher;",
    "android/window/OnBackInvokedDispatcher.registerOnBackInvokedCallback(ILandroid/window/OnBackInvokedCallback;)V",
    "android/content/Context.createWindowContext(ILandroid/os/Bundle;)Landroid/content/Context;",
}


def main():
    dexdump, versions, dex = sys.argv[1:]
    classes = {}
    for c in ET.parse(versions).getroot().iter("class"):
        since = int(c.get("since", "1").split(".")[0])
        members = {m.get("name"): int(m.get("since", str(since)).split(".")[0]) for m in c if m.tag in ("method", "field")}
        parents = [p.get("name") for p in c if p.tag in ("extends", "implements")]
        classes[c.get("name")] = (since, members, parents)

    def since(cls, member):
        """The first version where the class or one above it has the member; None if none has."""
        if cls not in classes:
            return None
        own, members, parents = classes[cls]
        found = [max(own, members[member])] if member in members else []
        found += [max(own, s) for s in (since(p, member) for p in parents) if s]
        return min(found, default=None)

    text = subprocess.run([dexdump, "-d", dex], capture_output=True, text=True, check=True).stdout
    used = set(re.findall(r"L([\w/$]+);\.([\w$<>]+):(\S+)", text))
    bad = []
    for cls, name, kind in sorted(used):
        if cls not in classes:
            continue
        s = since(cls, name + kind if kind.startswith("(") else name)
        what = f"{cls}.{name}{kind if kind.startswith('(') else ''}"
        if (s is None or s > OLDEST) and what not in GUARDED:
            bad.append(f"{what}: {'unknown' if s is None else f'only from API {s}'}")
    print("\n".join(bad))
    print(f"[api] {len(used)} uses, {len(bad)} not in API {OLDEST}")
    return bool(bad)


if __name__ == "__main__":
    sys.exit(main())
