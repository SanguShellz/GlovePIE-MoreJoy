#!/usr/bin/env python3
"""
Verify the INuiSensor vtable slot numbers hard-coded in msrkinectnui.c (SN_* enum)
against the real Kinect SDK 1.8 header.

    python check_slots.py "C:\\Program Files\\Microsoft SDKs\\Kinect\\v1.8\\inc\\NuiApi.h"

(%KINECTSDK10_DIR%\\inc\\NuiApi.h; the SDK installer sets that variable.)
If it prints MISMATCH, fix the SN_* numbers in msrkinectnui.c before building.
Slots 0-2 are IUnknown, so the first declared method is slot 3.
"""
import re, sys

EXPECTED = {            # method name -> slot used by the shim
    "NuiInitialize": 3,
    "NuiShutdown": 4,
    "NuiImageStreamOpen": 6,
    "NuiCameraElevationSetAngle": 14,
    "NuiCameraElevationGetAngle": 15,
    "NuiSkeletonTrackingEnable": 16,
    "NuiSkeletonTrackingDisable": 17,
    "NuiSkeletonGetNextFrame": 19,
    "NuiTransformSmooth": 20,
    "NuiDeviceConnectionId": 23,
}

def strip_comments(t):
    t = re.sub(r"/\*.*?\*/", " ", t, flags=re.S)
    return re.sub(r"//[^\n]*", " ", t)

def interface_body(text, name):
    m = re.search(r"(?:interface\s+%s\b[^{;]*|DECLARE_INTERFACE_\(\s*%s\s*,[^)]*\)\s*)\{" % (name, name), text)
    if not m:
        return None
    i, depth = m.end(), 1
    while i < len(text) and depth:
        depth += {"{": 1, "}": -1}.get(text[i], 0)
        i += 1
    return text[m.end():i - 1]

def methods(body):
    out = []
    # STDMETHOD(Name)(...) / STDMETHOD_(type, Name)(...)  or  virtual <type> [STDMETHODCALLTYPE] Name(...)
    pat = re.compile(r"STDMETHOD(?:_\s*\([^)]*\))?\s*\(\s*(\w+)\s*\)|virtual\s+[\w\s\*:]*?\b(\w+)\s*\(")
    for m in pat.finditer(body):
        out.append(m.group(1) or m.group(2))
    return out

def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    text = strip_comments(open(sys.argv[1], encoding="latin-1").read())
    body = interface_body(text, "INuiSensor")
    if body is None:
        sys.exit("could not find INuiSensor in that header")
    ms = [m for m in methods(body) if m not in ("QueryInterface", "AddRef", "Release")]
    slots = {name: i + 3 for i, name in enumerate(ms)}   # IUnknown = 0..2
    print("INuiSensor vtable (slot: method)")
    for name, s in slots.items():
        print(f"  {s:2d}: {name}")
    bad = 0
    print()
    for name, want in EXPECTED.items():
        got = slots.get(name)
        ok = got == want
        bad += not ok
        print(f"{'ok      ' if ok else 'MISMATCH'} {name}: shim uses {want}, header says {got}")
    sys.exit(1 if bad else 0)

main()
