# Configuration reference (`morejoy.ini`)

All settings live in `morejoy.ini` next to `PPT.dll`. Restart GlovePIE after editing it.

## Overview

* `Log=1` writes `morejoy.log` beside the DLL (first thing to check if nothing moves). `MSRKinectNui.dll` (Kinect support) writes to the same log, its lines start with `Kinect:`. If that folder is not
  writable it falls back to `%TEMP%\morejoy.log`. The first lines name the build of `PPT.dll` that loaded.
* `[Devices]` PPJoyN → what it drives: a vJoy device ID, `x360`, `ds4`, `none`, or a combination with `+`.
* `[Axes]` `AnalogN` → `X Y Z RX RY RZ SL0 SL1 WHEEL none`.
* `[Buttons]` `DigitalN` → vJoy button N+1; optional 4-digital POV hat via `PovBase` / `PovMode`.
* `[ViGEm]`, `[PadAxes]`, `[PadButtons]` → the virtual Xbox 360 / DualShock 4 pad (next section).
* `[Kinect]` → the Kinect SDK 1.8 shim, `MSRKinectNui.dll` (see [KINECT.md](KINECT.md)).

## ini reference and presets

`redist\morejoy.ini` ships with no comments; `redist\example.morejoy.ini` is the same layout with every key commented. Everything it can contain is explained here. Any key you leave out uses
its default. Lines starting with `;` are comments if you want to add your own (only at the start of a line: a `;` after a value becomes part of the value).

### `[General]`

| Key | Default | Meaning |
|---|---|---|
| `Log` | `1` | `1` writes `morejoy.log` next to the ini (startup, device and error info). |
| `LogRaw` | `0` | `1` (with `Log=1`) also logs every axis / button / hat change, and every Kinect skeleton poll. Noisy; for troubleshooting. |
| `vJoyDll` | empty | Full path to the 32-bit `vJoyInterface.dll`, only if it is not found automatically. |
| `ScriptAlias` | `vJoy` | Alias for `ppjoyN` in scripts, so `vjoy1.Analog0 = ...` works as well as `ppjoy1.Analog0 = ...`. GlovePIE's parser has an unused built-in alias ("FakeJoystick"); the shim renames it **in memory** at startup (`PIEFree.exe` on disk is never modified). Letters / digits only, max 12 characters; empty disables it. If `PIEFree.exe` is not the expected build the shim skips this (see the log) and `ppjoy1.` keeps working. Covers assigning to `joyN.*` only; GlovePIE never allowed reading `ppjoyN.*` back (see `ReadAlias`). |
| `ReadAlias` | `1` | GlovePIE reads a virtual pad through the Joystick object, picked by DirectInput name (`Joystick.PPJoy1.X` matches "PPJoy Virtual joystick 1"). With `1` the shim rewrites those match strings in memory so `Joystick.vJoy.X` / `Joystick.vjoy1.Button1` read the DirectInput devices named `ReadDeviceName`, in Windows' order (`vJoy` / `vJoy1` = first such device, `vJoy2` = second, ...). This is DirectInput order, not the vJoy device ID. A value you just wrote appears one poll later. The selector is `ScriptAlias` (max 5 characters). `0` disables. |
| `ReadDeviceName` | `vJoy Device` | DirectInput device name that `ReadAlias` looks for. With `Log=1` the log lists the names it saw. |

### `[Kinect]`

Only read by `MSRKinectNui.dll`, the shim that lets GlovePIE use a Kinect through Kinect for Windows SDK 1.8. Logging uses `[General]` `Log` / `LogRaw`.

| Key | Default | Meaning |
|---|---|---|
| `DepthStream` | `0` | `1` also opens a 320x240 depth + player-index stream when GlovePIE initialises the Kinect. GlovePIE asks the SDK for depth but never opens a depth stream itself. If skeleton tracking works, leave this at `0`. Try `1` only if the log shows `NuiSkeletonGetNextFrame` returning no data for good. |

### `[Devices]`

What each GlovePIE `PPJoyN` drives. One or more of these, joined with `+`:

| Value | Output |
|---|---|
| `1`..`16` | a vJoy device with that ID (axes / buttons / hat as set in `[Axes]` and `[Buttons]`) |
| `x360` | a virtual Xbox 360 pad (mapping in `[PadAxes]` / `[PadButtons]`) |
| `ds4` | a virtual DualShock 4 (same mapping) |
| `none` (or `0`) | nothing; that PPJoy number is unavailable |

Examples: `PPJoy1=1`, `PPJoy1=x360`, `PPJoy1=ds4`, `PPJoy1=1+x360` (both at once). Pads need the driver for the chosen
`[Pad] Backend` (ViGEmBus + `ViGEmClient.dll`, or VIIPER). A pad is plugged in when the script first uses `ppjoyN` and
unplugged when GlovePIE stops it.

### `[Axes]` (vJoy)

GlovePIE `ppjoy.AnalogN` -> vJoy axis. Choices: `X Y Z RX RY RZ SL0 SL1 WHEEL none`. Unmapped axes are never touched, so
other programs can use them. The shipped layout is the one used by `keyboard_mouse_pad.PIE`:

| Analog | Axis | `keyboard_mouse_pad.PIE` |
|---|---|---|
| 1, 2 | `X`, `Y` | left stick (WASD) |
| 3, 4 | `RX`, `RY` | right stick (IJKL) |
| 5 | `RZ` | right trigger (left mouse) |
| 6 | `SL0` | left trigger (right mouse) |
| 7 | `SL1` | lean (Z / X), vJoy only |
| 8 | `Z` | Page Up / Page Down lever, vJoy only |
| 9 | `WHEEL` | mouse wheel, vJoy only |

### `[AxisOptions]` (optional, absent by default)

Per-axis tweaks keyed by the GlovePIE analog number; all default to off. Applied in this order: invert, deadzone, scale, offset.

| Key | Effect |
|---|---|
| `Analog<N>Invert=1` | flip the axis |
| `Analog<N>Scale=1.5` | gain around centre (1 = unchanged); result is clamped |
| `Analog<N>Deadzone=0.1` | ignore +/-10% around centre; the rest is rescaled to full range |
| `Analog<N>Offset=0.05` | shift the centre (-1..1 of full range) |

Example (invert and dead-zone a stick on Analog2):

    [AxisOptions]
    Analog2Invert=1
    Analog2Deadzone=0.08

### `[Buttons]` (vJoy)

* `FirstDigital=1` (default): `ppjoy.Digital1` = vJoy button 1. `0` makes `Digital0` = button 1 (`DigitalN` = button N+1).
  With `1`, `Digital1..32` = buttons 1..32 (set 32 buttons in vJoyConf); `Digital33..36` are the hat, so the buttons and
  the hat never overlap.
* `PovBase=33`: four digitals read as a POV hat, Up, Right, Down, Left (`33` -> `Digital33`=Up, `34`=Right, `35`=Down,
  `36`=Left). They are then **not** sent as buttons. `-1` disables. The vJoy device needs a POV hat enabled in vJoyConf.
* `PovMode=cont`: `cont` = continuous POV (8 directions), `disc` = discrete 4-way. If the device only has the other kind,
  the shim switches automatically.

### `[Pad]`

| Key | Values | Meaning |
|---|---|---|
| `Backend` | `vigem` (default), `viiper` | Which driver carries `x360` / `ds4` output. `vigem` = ViGEmBus + `ViGEmClient.dll` (the confirmed-working path). `viiper` = a running VIIPER server over TCP, needs usbip-win2, no client DLL, for games that refuse ViGEm pads. Exactly one is used; there is no automatic fallback. |

### `[VIIPER]` (only used when `Backend=viiper`)

| Key | Default | Meaning |
|---|---|---|
| `Host` | `127.0.0.1` | Localhost only (remote servers need a password handshake: not implemented). |
| `Port` | `3242` | VIIPER API port. |
| `Bus` | `0` | `0` = create one bus per pad (removed again afterwards). `N` = use bus N and leave it in place. |
| `DS4InvertY` | `0` | DualShock 4 only: set `1` if the sticks' Y reads reversed in a test (VIIPER documents -128 = min; a real DS4 has up = min). |

### `[ViGEm]`

| Key | Default | Meaning |
|---|---|---|
| `Dll` | empty | Full path to the 32-bit `ViGEmClient.dll` if it is not next to `PPT.dll`. (`redist\ViGEmClient.dll` is built from the official ViGEmClient source, MIT licence; see `ThirdParty.txt`.) ViGEmBus itself must be installed: <https://github.com/nefarius/ViGEmBus> (retired project). |
| `InvertY` | `1` | Xbox 360 Y axes point up when positive; DirectInput / vJoy / GlovePIE Y points down when positive. `1` flips both sticks so a script written for vJoy (stick up = Analog negative) works unchanged. DualShock 4 reports use the DirectInput direction, so they are never flipped. Applies to both backends. |
| `Hat` | `1` | The `PovBase` digitals (`Digital33..36` = Up Right Down Left) also press the pad's d-pad. Applies to both backends. |

### `[PadAxes]`

GlovePIE `AnalogN` -> pad axis: `LX LY RX RY LT RT none` (`L2` / `R2` are accepted for `LT` / `RT`). Sticks are -1..1.
Triggers are -1..1 with -1 = released, +1 = fully pulled (write -1 at rest, like the vJoy profiles). Defaults match
`keyboard_mouse_pad.PIE` (`Analog5` = right trigger): `Analog1=LX`, `Analog2=LY`, `Analog3=RX`,
`Analog4=RY`, `Analog5=RT`, `Analog6=LT`. Analog7..9 (lean, Z, wheel) have no pad equivalent and are ignored here.
Make sure your script writes **both** trigger axes: an axis a script never writes sits at PPJoy's centre, i.e. half pulled.

### `[PadButtons]`

GlovePIE `DigitalN` -> pad button (`N` is the number in `ppjoyN.DigitalN`; `FirstDigital` is not applied here). Several
Digitals may map to the same button. Names (Xbox and DualShock 4 names are interchangeable):

* `A B X Y` = Cross Circle Square Triangle; `LB RB` = L1 R1; `LS RS` = L3 R3
* `BACK START` = Share Options; `GUIDE` = PS button; `TOUCHPAD` (DS4 only)
* `UP RIGHT DOWN LEFT` = d-pad; `none`

L2 / R2 clicks on a DualShock 4 are set automatically once the analog trigger passes halfway. Shipped defaults
(= `keyboard_mouse_pad.PIE`): `Digital1..10` = A B X Y LB RB BACK START LS RS, `Digital11..14` = UP RIGHT DOWN LEFT. Extra, off
until you add it: Guide on the Home key (`keyboard_mouse_pad.PIE` sends it as `Digital25`): `Digital25=GUIDE`.

### Presets

Each preset lists only the lines that differ from the shipped ini. Everything else stays as shipped.

**vJoy only (shipped default)**

    [Devices]
    PPJoy1=1
    PPJoy2=2

**Xbox 360 pad through ViGEmBus**

    [Devices]
    PPJoy1=x360
    [Pad]
    Backend=vigem

**DualShock 4 through ViGEmBus**

    [Devices]
    PPJoy1=ds4
    [Pad]
    Backend=vigem

**Xbox 360 pad through VIIPER** (usbip-win2 installed, VIIPER server already running)

    [Devices]
    PPJoy1=x360
    [Pad]
    Backend=viiper

**DualShock 4 through VIIPER**

    [Devices]
    PPJoy1=ds4
    [Pad]
    Backend=viiper
    [VIIPER]
    DS4InvertY=0

**vJoy and a pad from the same script** (use `Backend=viiper` instead for VIIPER)

    [Devices]
    PPJoy1=1+x360

**Guide button on the Home key**

    [PadButtons]
    Digital25=GUIDE

**Stick dead zone and invert on Analog2**

    [AxisOptions]
    Analog2Invert=1
    Analog2Deadzone=0.08
