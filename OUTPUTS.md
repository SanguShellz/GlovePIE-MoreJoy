# Outputs, aliases and internals

Details for the three outputs (vJoy, ViGEm, VIIPER), script aliases and read-back, and how the shim works.

## Virtual Xbox 360 / DualShock 4 (ViGEmBus)

For games that only understand XInput (or want a PlayStation pad), set the PPJoy number to `x360` or `ds4`:

    [Devices]
    PPJoy1=x360

(or `ds4`, or `1+x360` to feed vJoy device 1 and the pad from the same script)

**Needs**

1. The **ViGEmBus** driver, installed once (<https://github.com/nefarius/ViGEmBus>). The project is retired (no further
   updates, see its end-of-life statement) but is what the rest of the ecosystem still builds on.
2. The **32-bit `ViGEmClient.dll`** next to `PPT.dll`. The copy in `redist\` is ready to use (built from the official
   MIT-licensed source, see `ThirdParty.txt`). Only if you do not want to use it: get your own from
   <https://github.com/nefarius/ViGEmClient>. It **must be the 32-bit build** (GlovePIE is 32-bit; in the official Visual
   Studio solution that is "Release_DLL | x86"), or use `build_vigemclient.sh`. `Dll=` in `[ViGEm]` points to it if it
   is not next to `PPT.dll`.

**Choose it in the ini.** The shipped default is `PPJoy1=1` (vJoy), so nothing touches ViGEm until you change
`[Devices]` and restart GlovePIE (the ini is read when the first device is opened). If no pad appears, check
`morejoy.log`: a working start shows `ViGEmClient.dll loaded`, `ViGEmBus connected` and
`virtual Xbox 360 pad plugged in` (or `DualShock 4`). A log ending in `PPJoy1 -> vJoy 1 acquired` / `pad no` means the
ini still says `PPJoy1=1`.

A pad is plugged in the moment the script first writes to `ppjoyN` and unplugged when GlovePIE stops it.
If the bus or the DLL is missing, the PPJoy number is simply unavailable (as if PPJoy were not installed) and the reason
is written to `morejoy.log`. With `1+x360` the vJoy half keeps working if the pad half fails.
vJoy and ViGEmClient are only loaded when a device that needs them is opened, so neither is required for the other.

**Default mapping** (the layout of `keyboard_mouse_pad.PIE`; edit `[PadAxes]` / `[PadButtons]` to change it):

| GlovePIE | Pad |
|---|---|
| `Analog1/2` | left stick X / Y |
| `Analog3/4` | right stick X / Y |
| `Analog5` | right trigger |
| `Analog6` | left trigger |
| `Digital1..10` | A B X Y LB RB Back Start L3 R3 (DualShock 4: Cross Circle Square Triangle L1 R1 Share Options L3 R3) |
| `Digital11..14` | D-pad Up Right Down Left |
| `Digital33..36` | D-pad again (the `PovBase` hat; `Hat=0` in `[ViGEm]` turns that off) |
| `Analog7..9`, other digitals | not used by the pad |

Details worth knowing:

* **Axis values** are the same ones you write for vJoy: sticks −1…1 with **Y up = −1**; triggers −1 (released) … +1 (fully
  pulled). For an Xbox pad the shim flips Y, because XInput reports stick-up as positive (`InvertY=1`, on by default). A
  DualShock 4 already reports up as 0, so it is never flipped. Axis options (`[AxisOptions]` invert / deadzone / scale /
  offset) apply to the pad as well.
* **Write both trigger axes.** An axis a script never writes sits at PPJoy's centre, i.e. a trigger pulled halfway.
* **Guide / PS button, touchpad:** not mapped by default; e.g. `Digital25=GUIDE` (Home key in `keyboard_mouse_pad.PIE`), `Digital26=TOUCHPAD` (Insert).
  `TOUCHPAD` exists on the DS4 only. Xbox and DS4 button names are interchangeable in the ini (`CROSS` = `A`, …).
* **Triggers on a DualShock 4 are reported twice, by design.** A real DS4 sends L2 / R2 as an analog value *and* a
  button click, so the shim sets the L2 / R2 button bit automatically once the analog trigger passes halfway. In `joy.cpl`
  you will see the trigger move the X / Y Rotation axes and press a button at the same time. A script that only writes
  the trigger axes (e.g. mouse buttons on `Analog5` / `Analog6` in `keyboard_mouse_pad.PIE`) is not double-mapped. An
  Xbox 360 pad has no such click: the trigger is the axis only.
* Opposite d-pad directions pressed together cancel, like on a real pad.
* Reports are only sent when something changed. `LogRaw=1` logs each pad report sent.
* Not supported: rumble / lightbar feedback back to GlovePIE, motion sensors, touchpad coordinates, more than one pad
  per PPJoy number.

## VIIPER backend (alternative to ViGEmBus)

ViGEmBus is retired. [VIIPER](https://github.com/Alia5/VIIPER) creates the same kinds of virtual pads as real USB devices
through the USBIP driver instead, which may be accepted by games that reject ViGEm. The shim can send the same Xbox 360 /
DualShock 4 reports to it; nothing else changes (`[Devices]`, `[PadAxes]`, `[PadButtons]`, your scripts).

    [Pad]
    Backend=viiper
    [VIIPER]
    Host=127.0.0.1
    Port=3242
    Bus=0
    DS4InvertY=0

**Needs:** [VIIPER](https://github.com/Alia5/VIIPER), installed with the instructions (winget) on its releases page,
which also cover its USBIP driver (usbip-win2), and a **running VIIPER server** before GlovePIE starts the script. No client DLL: the shim
talks to the server over a TCP socket (`ws2_32`), so no GPL code is linked in. `[ViGEm] InvertY` / `Hat` apply to both backends.
With `Backend=viiper` the shim never loads ViGEmClient.dll. The log shows `PPJoy1 -> virtual Xbox 360 pad plugged in (VIIPER
bus 1, device 1)`; if the server is not running it says `cannot connect to VIIPER server at 127.0.0.1:3242`. If the stream is
lost (server restarted) the shim re-plugs a new device about 2 seconds later.
VIIPER reports rumble / LED feedback; the shim reads and discards it (GlovePIE has nothing to receive it).

## Script names and reading values back

* **Writing:** `vjoy1.Analog1 = 0.5` and `ppjoy1.Analog1 = 0.5` both work (`ScriptAlias=vJoy`, in-memory rename;
  `PIEFree.exe` is never modified).
* **Reading:** GlovePIE never allowed reading `ppjoyN.*` back; the PPJoy object is write-only. Reads go through the
  Joystick object, e.g. `Joystick.PPJoy1.X`. With `ReadAlias=1` the shim makes `Joystick.vJoy.X` /
  `Joystick.vjoy1.X` read the vJoy device (the Nth DirectInput device named "vJoy Device"). Plain `Joystick1.X` / `Joystick2.X`
  (by DirectInput order) needs no patch and also works. See `examples\vjoy_readback_diag.PIE`.
  `vJoy1` is the first DirectInput device named "vJoy Device", `vJoy2` the second, and so on (DirectInput order,
  not the vJoy device ID). The value shown is what Windows sees, so it lags a written value by one poll.
  The log (`Log=1`) says whether the alias was applied and lists the device names it found.

## How it works

GlovePIE loads `PPT.dll` at startup. The proxy forwards the `PPT_*` exports to `PPT_orig.dll`, then patches
the host's import table so `CreateFileW("\\.\PPJoyIOCTL<n>")`, `DeviceIoControl(0x220000, …)` and
`CloseHandle` for those fake handles go to vJoy (`AcquireVJD`, `SetAxis`, `SetBtn`, `SetContPov`,
`RelinquishVJD`). Everything else passes through untouched. The PPJoy buffer is 110 bytes:
`'CATS'` signature, 16 × int32 analog (1..32767, center 16384), 40 digital bytes.
For `x360` / `ds4` the same state is converted (`PPT\padmap.h`) into a ViGEm Xbox 360 / DualShock 4 report and sent
with `vigem_target_x360_update` / `vigem_target_ds4_update` through `ViGEmClient.dll` (loaded dynamically).
