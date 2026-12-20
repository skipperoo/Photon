#!/usr/bin/env python3
"""Generates the app icon variants from their 1024 px masters.

The masters are the iOS icon sets: ios/Assets.xcassets/AppIcon.appiconset
(the default, dark "p") and AppIcon-<mode>-<design>.appiconset. This writes:

  - Android: res/drawable-nodpi/ic_launcher_<mode>_<design>.png (432 px, the
    master in the middle 2/3 with its edges extended to the full layer) and an
    adaptive icon res/mipmap-anydpi-v26/ic_launcher[_<mode>_<design>].xml for
    each, plus one launcher <activity-alias> per icon in AndroidManifest.xml
    (between the PHOTON-ICON-ALIASES markers; AppIcon.java switches them).
  - Settings thumbnails: assets/app-icons/<mode>-<design>.png (160 px,
    rounded).

Run it again after changing a master: python3 scripts/app-icons.py
Needs Pillow and numpy.
"""
import json
import pathlib
import re

import numpy as np
from PIL import Image, ImageDraw

ROOT = pathlib.Path(__file__).resolve().parent.parent
XCASSETS = ROOT / "ios" / "Assets.xcassets"
RES = ROOT / "android" / "package" / "res"
MANIFEST = ROOT / "android" / "package" / "AndroidManifest.xml"
THUMBS = ROOT / "assets" / "app-icons"
DEFAULT = "dark-p"
ANDROID_LAYER = 432  # 108 dp at xxxhdpi; the visible part is the middle 72 dp
THUMB = 160


def masters():
    found = {DEFAULT: XCASSETS / "AppIcon.appiconset" / "icon-1024.png"}
    for d in sorted(XCASSETS.glob("AppIcon-*.appiconset")):
        found[d.name[len("AppIcon-"):-len(".appiconset")]] = d / "icon-1024.png"
    return found


def res_name(icon_id):
    return "ic_launcher_" + icon_id.replace("-", "_")


def android_layer(master):
    # The adaptive layer is 108 dp, of which launchers show the middle 72 dp:
    # the master fills that, and its edge pixels extend to the rest.
    inner = ANDROID_LAYER * 2 // 3
    pad = (ANDROID_LAYER - inner) // 2
    img = np.asarray(master.convert("RGB").resize((inner, inner), Image.LANCZOS))
    return Image.fromarray(np.pad(img, ((pad, pad), (pad, pad), (0, 0)), mode="edge"))


def thumbnail(master):
    # Rounded like a home-screen icon (drawn 4x, then reduced: smooth edges).
    big = THUMB * 4
    mask = Image.new("L", (big, big), 0)
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, big - 1, big - 1), radius=int(big * 0.2237), fill=255)
    img = master.convert("RGB").resize((big, big), Image.LANCZOS).convert("RGBA")
    img.putalpha(mask)
    return img.resize((THUMB, THUMB), Image.LANCZOS)


def adaptive_xml(drawable):
    return ('<?xml version="1.0" encoding="utf-8"?>\n'
            '<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">\n'
            f'    <background android:drawable="@drawable/{drawable}" />\n'
            '    <foreground android:drawable="@android:color/transparent" />\n'
            '</adaptive-icon>\n')


def main():
    icons = masters()
    nodpi = RES / "drawable-nodpi"
    anydpi = RES / "mipmap-anydpi-v26"
    for d in (nodpi, anydpi, THUMBS):
        d.mkdir(parents=True, exist_ok=True)
    for stale in list(nodpi.glob("ic_launcher_*.png")) + list(anydpi.glob("ic_launcher*.xml")) + list(THUMBS.glob("*.png")):
        stale.unlink()
    legacy = RES / "mipmap-xxxhdpi" / "ic_launcher.png"
    if legacy.exists():
        legacy.unlink()  # minimum API 29: adaptive icons only

    aliases = []
    for icon_id, path in icons.items():
        master = Image.open(path)
        name = res_name(icon_id)
        android_layer(master).save(nodpi / f"{name}.png", optimize=True)
        (anydpi / f"{name}.xml").write_text(adaptive_xml(name))
        thumbnail(master).save(THUMBS / f"{icon_id}.png", optimize=True)
        enabled = "true" if icon_id == DEFAULT else "false"
        aliases.append(
            f'        <activity-alias\n'
            f'            android:name="net.rblabs.photon.Icon_{icon_id.replace("-", "_")}"\n'
            f'            android:targetActivity="net.rblabs.photon.PhotonActivity"\n'
            f'            android:icon="@mipmap/{name}"\n'
            f'            android:enabled="{enabled}"\n'
            f'            android:exported="true">\n'
            f'            <intent-filter>\n'
            f'                <action android:name="android.intent.action.MAIN" />\n'
            f'                <category android:name="android.intent.category.LAUNCHER" />\n'
            f'            </intent-filter>\n'
            # Qt reads its library from the launched component's meta-data.
            f'            <meta-data\n'
            f'                android:name="android.app.lib_name"\n'
            f'                android:value="-- %%INSERT_APP_LIB_NAME%% --" />\n'
            f'            <meta-data\n'
            f'                android:name="android.app.arguments"\n'
            f'                android:value="-- %%INSERT_APP_ARGUMENTS%% --" />\n'
            f'        </activity-alias>\n')
    (anydpi / "ic_launcher.xml").write_text(adaptive_xml(res_name(DEFAULT)))

    text = MANIFEST.read_text()
    block = re.compile(r"(        <!-- PHOTON-ICON-ALIASES[^\n]*\n).*?(        <!-- /PHOTON-ICON-ALIASES -->\n)", re.S)
    if not block.search(text):
        raise SystemExit("AndroidManifest.xml: PHOTON-ICON-ALIASES markers not found")
    MANIFEST.write_text(block.sub(lambda m: m.group(1) + "".join(aliases) + m.group(2), text))

    # The Settings picker reads this list (designs in this order, both modes).
    print(json.dumps(sorted(icons)))


if __name__ == "__main__":
    main()
