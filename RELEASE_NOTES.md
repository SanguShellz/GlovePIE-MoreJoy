# Release notes

## v1.0.0

First public release. MoreJoy replaces GlovePIE 0.46's `PPT.dll` and emulates PPJoy, so existing scripts keep working without PPJoy installed. The PPJoy output is passed on to vJoy or to a virtual Xbox 360 / DualShock 4 pad (through ViGEmBus or the newer VIIPER), or to both at once.

### Downloads

| Package | Contents | Install |
|---|---|---|
| **MoreJoy_GlovePIE-0_46_full_v1_0_0_release.zip** | GlovePIE 0.46 (unmodified `PIEFree.exe`) with MoreJoy already installed: `PPT.dll` (shim), `PPT_orig.dll`, `ViGEmClient.dll`, `morejoy.ini`, `example.morejoy.ini`, `MoreJoyScripts\`, `MoreJoy_LICENSE.txt`, `MoreJoy_ThirdParty.txt` | Extract anywhere, install a driver, run `PIEFree.exe` |
| **MoreJoy_v1_0_0_release.zip** | `PPT.dll`, `PPT_orig.dll`, `ViGEmClient.dll`, `morejoy.ini`, `example.morejoy.ini`, `scripts\*.PIE`, `MoreJoy_LICENSE.txt`, `MoreJoy_ThirdParty.txt` | Copy into an existing GlovePIE 0.46 folder (back up its `PPT.dll` first) |

Both packages contain the same MoreJoy files. The Full package only adds GlovePIE itself. Note: GlovePIE has its own licence conditions (see License below).

### What's in this release

**Outputs**
* vJoy device output: up to 9 axes, 32 buttons and a POV hat per device
* Virtual Xbox 360 and DualShock 4 pads, through either of two backends:
  * ViGEmBus (`[Pad] Backend=vigem`)
  * VIIPER (`[Pad] Backend=viiper`): the newer, more future-proof alternative for the same pads, with no client DLL
* One PPJoy number can drive several outputs (`PPJoy1=1+x360`)
* Each driver is loaded only when a device needs it, so none is required for another

**Scripting**
* `vjoy1.Analog1` works as an alias for `ppjoy1.Analog1` (`ScriptAlias`, applied in memory; `PIEFree.exe` on disk is never changed)
* `Joystick.vjoy1.X` / `Joystick.vjoy.Button1` read values back (`ReadAlias`)
* Remappable axes, buttons, pad mapping and POV hat
* Per-axis invert, dead zone, scale and offset (`[AxisOptions]`)
* Xbox Y flip so vJoy-style scripts (stick up = negative) work unchanged; DualShock 4 is never flipped
* Automatic L2 / R2 click on DualShock 4 once the analog trigger passes halfway

**Diagnostics**
* `morejoy.log` records the build, the selected output, device and driver status, and errors; `LogRaw=1` logs every change

**Example scripts**
* `keyboard_mouse_pad.PIE`: one keyboard + mouse-button script for vJoy, ViGEm and VIIPER. It writes all 9 vJoy axes (adds lean, Z lever and wheel), 32 buttons and the hat. **Mouse movement is deliberately not mapped.** The d-pad uses the `Digital33..36` hat, so it works with the shipped `[ViGEm] Hat=1`; set `var.dpadbtn = 1` in the script if you change that to `Hat=0`.
* `vjoy_readback_diag.PIE`: read-back diagnostic

The other example scripts from earlier previews were removed in favour of the single general script.

### Verification status

Confirmed on Windows 11:
* vJoy 2.1.9.1 ([jshafer817 build](https://github.com/jshafer817/vJoy), x86 interface DLL): buttons, axes, POV hat, the `vjoy1.` name and the `Joystick.vjoy1.X` read alias
* ViGEmBus: virtual Xbox 360 and DualShock 4 pads plug in and respond
* VIIPER with usbip-win2: virtual Xbox 360 and DualShock 4 pads appear and respond in `joy.cpl`, and unplug cleanly on exit

Not yet verified: `1+x360` mirroring, `PPJoy2` and above as a pad, whether DualShock 4 Y needs `DS4InvertY=1`, which games accept VIIPER pads,
a VIIPER server restart while a script runs (the shim re-plugs after about 2 seconds), `keyboard_mouse_pad.PIE` on every output, and antivirus behaviour.
Host-side tests cover the logic. Please report anything that fails; attach `morejoy.log`.

### Requirements

* GlovePIE 0.46 (older versions untested)
* Windows 10 / 11
* vJoy, ViGEmBus, or VIIPER with usbip-win2, whichever output you use (none are bundled)

### Known limitations

* ViGEmBus is a retired project; it still works but receives no updates. VIIPER is the alternative.
* Not supported: rumble / lightbar feedback to scripts, motion sensors, touchpad coordinates, more than one pad per PPJoy number
* VIIPER: localhost only; no automatic fallback between backends
* The build is 32-bit only, because GlovePIE is

### Upgrading

First release, nothing to migrate. To remove it: delete `PPT.dll` and rename `PPT_orig.dll` back to `PPT.dll`.

### License

MoreJoy is released under the **MIT License** (`MoreJoy_LICENSE.txt` in the packages, `LICENSE` in the source). It covers MoreJoy's own files only:
`PPT.dll` (the shim), the ini files, the example scripts and the source.

Third-party files keep their own licences (`MoreJoy_ThirdParty.txt`):
* **GlovePIE** (Full package, unmodified) and `PPT_orig.dll` are Copyright Carl Kenner and subject to the conditions in GlovePIE's `readme.txt`
* `ViGEmClient.dll` is MIT-licensed (Nefarius)
* vJoy, ViGEmBus, VIIPER and usbip-win2 are not bundled
