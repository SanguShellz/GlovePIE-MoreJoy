# GlovePIE MoreJoy

**PPJoy emulation for GlovePIE: scripts keep writing to PPJoy, and the output goes to vJoy or a virtual Xbox 360 / DualShock 4 pad (via ViGEmBus or VIIPER).**

## About

GlovePIE can only send virtual joystick output through PPJoy, a driver that no longer installs on modern Windows.
MoreJoy emulates PPJoy for GlovePIE. It is a drop-in replacement for GlovePIE's `PPT.dll` that catches the PPJoy
commands a script issues (`ppjoy1.Analog1`, `ppjoy1.Digital3`, ...) and passes them on to a driver that still works.
Your scripts are not changed and are not sent anywhere; they keep writing to PPJoy as before, and MoreJoy handles the rest.

The output can be either of:

* **vJoy**: a generic DirectInput joystick (9 axes, 32 buttons, POV hat)
* **A virtual Xbox 360 or DualShock 4 pad**, which games see as a real XInput / DS4 controller. The pad can be provided by either of two backends:
  * [ViGEmBus](https://github.com/nefarius/ViGEmBus), the established option, now a retired project
  * [VIIPER](https://github.com/Alia5/VIIPER), a newer and more future-proof alternative that creates the same pads as virtual USB devices (USBIP). This may help with games that reject ViGEm pads.

The output is picked per PPJoy number in `morejoy.ini`, and one number can feed two outputs at once (`PPJoy1=1+x360`).
`PIEFree.exe` is never modified.

MoreJoy also lets GlovePIE use a **Kinect** (Xbox 360 sensor) with the one SDK that other Kinect programs need, **Kinect for Windows SDK 1.8**:
GlovePIE 0.46 only knows the long-gone beta SDK, so a small replacement `MSRKinectNui.dll` translates its calls to SDK 1.8. See [docs/KINECT.md](docs/KINECT.md).

**Highlights**

* One script, any output: the bundled `keyboard_mouse_pad.PIE` runs unchanged on vJoy, ViGEm and VIIPER
* `vjoy1.Analog1` works as an alias for `ppjoy1.Analog1`, and `Joystick.vjoy1.X` reads values back
* Per-axis invert, dead zone, scale and offset; remappable axes and buttons
* Kinect support through Kinect for Windows SDK 1.8 (`MSRKinectNui.dll`), with no change to your Kinect scripts
* A log (`morejoy.log`) that says exactly which output was chosen and why something failed
* Plain C, static CRT, no runtime dependencies; each driver is loaded only when a device needs it

## Download

Two packages are published on the [Releases](../../releases) page:

| Package | What is in it | Choose it if |
|---|---|---|
| **Full** | GlovePIE 0.46 with MoreJoy already installed, plus the example scripts | you want a ready-to-run folder |
| **Partial** | `PPT.dll`, `MSRKinectNui.dll`, `PPT_orig.dll`, `ViGEmClient.dll`, the `.ini` files, the `.PIE` scripts and the licence files only | you already have GlovePIE 0.46 |

## Quick start

1. **Get the files.** Full: extract the archive anywhere. Partial: copy its contents into your GlovePIE folder, next to `PIEFree.exe` (keep a backup of GlovePIE's own `PPT.dll` first).
2. **Install the driver for the output you want:**

   | Output | Needs |
   |---|---|
   | vJoy (default, `PPJoy1=1`) | [vJoy](https://sourceforge.net/projects/vjoystick/) with a device enabled in *Configure vJoy*: 9 axes, 32 buttons, 1 POV hat |
   | Xbox 360 / DS4 via ViGEm | the [ViGEmBus](https://github.com/nefarius/ViGEmBus) driver (`ViGEmClient.dll` is included) |
   | Xbox 360 / DS4 via VIIPER | [VIIPER](https://github.com/Alia5/VIIPER) and its USBIP driver, with the VIIPER server running first. No DLL needed. |

3. **Choose the output** in `morejoy.ini` and restart GlovePIE:

   | You want | `morejoy.ini` |
   |---|---|
   | vJoy | `[Devices]` `PPJoy1=1` (shipped default) |
   | Xbox 360 (ViGEm) | `[Devices]` `PPJoy1=x360`, `[Pad]` `Backend=vigem` |
   | DualShock 4 (ViGEm) | `[Devices]` `PPJoy1=ds4`, `[Pad]` `Backend=vigem` |
   | Xbox 360 / DS4 (VIIPER) | `PPJoy1=x360` or `ds4`, `[Pad]` `Backend=viiper` |
   | vJoy and a pad together | `[Devices]` `PPJoy1=1+x360` |

4. **Run `keyboard_mouse_pad.PIE`** (in `MoreJoyScripts\` in the Full package, `scripts\` in the Partial) in GlovePIE and watch the result in `joy.cpl`. If nothing moves, read `morejoy.log`.

Your GlovePIE folder should end up with:

    PIEFree.exe        <- GlovePIE (unchanged)
    PPT.dll            <- the MoreJoy shim
    PPT_orig.dll       <- GlovePIE's original PPT.dll
    morejoy.ini        <- settings
    ViGEmClient.dll    <- only needed for ViGEm output
    MSRKinectNui.dll   <- only needed for the Kinect (needs Kinect for Windows SDK 1.8)

**Kinect (optional):** install Kinect for Windows SDK 1.8, keep `MSRKinectNui.dll` next to `PIEFree.exe`, run `KinectScripts\TestKinect.PIE`. Details and troubleshooting in [docs/KINECT.md](docs/KINECT.md).

**Uninstall:** delete `PPT.dll` and rename `PPT_orig.dll` back to `PPT.dll`; delete `MSRKinectNui.dll`.

## Requirements

**GlovePIE 0.46** (tested with this version only; the Full package already contains it, otherwise see the
[GlovePIE Preservation project](https://github.com/GlovePIEPreservation/GlovePIE)), Windows 10/11, and the driver for your chosen output.
GlovePIE is a 32-bit program, so everything MoreJoy loads is 32-bit. For the Kinect: a Kinect for Xbox 360 sensor and Kinect for Windows SDK 1.8 (older SDKs are not supported).

## Example scripts

| Script | Purpose |
|---|---|
| `keyboard_mouse_pad.PIE` | Keyboard + mouse **buttons** to a full gamepad. Works unchanged on vJoy, ViGEm and VIIPER. Mouse movement is not mapped. |
| `vjoy_readback_diag.PIE` | Diagnostic: reads values back through the `Joystick.vjoy` alias |

Controls in `keyboard_mouse_pad.PIE`:

| Input | Output |
|---|---|
| W A S D (Left Alt = walk) | left stick |
| I J K L | right stick |
| Left / right mouse button | right / left trigger |
| Space, C, R, F | A, B, X, Y (Cross, Circle, Square, Triangle) |
| Q, E | LB, RB (L1, R1) |
| Tab, Escape | Back, Start (Share, Options) |
| Left Shift, middle mouse | L3, R3 |
| Arrow keys | d-pad / POV hat |
| Z / X | lean axis (`Analog7`, vJoy only) |
| Page Up / Page Down | lever axis that holds its position (`Analog8`, vJoy only) |
| Mouse wheel (Delete centres) | wheel axis (`Analog9`, vJoy only) |
| Home, Insert | buttons 25 / 26; set `Digital25=GUIDE` / `Digital26=TOUCHPAD` in `[PadButtons]` to use them as Guide / touchpad |
| Mouse X1/X2, wheel notches, Ctrl, Enter, V G H T, F1-F4 | extra vJoy buttons (15-32) |

The script header documents every mapping. It assumes the shipped `morejoy.ini` layout: `Analog1..9` = X, Y, RX, RY, RZ, Slider 1, Slider 2, Z, Wheel;
`Digital1..32` = buttons 1-32; `Digital33..36` = POV hat.

## Documentation

* [**Configuration reference**](docs/CONFIGURATION.md): every `morejoy.ini` setting, plus ready-made presets
* [**Outputs and internals**](docs/OUTPUTS.md): ViGEm and VIIPER details, script aliases and read-back, how the shim works
* [**Kinect support**](docs/KINECT.md): Kinect for Windows SDK 1.8 with GlovePIE, install, troubleshooting, how it works
* [**Release notes**](RELEASE_NOTES.md)
* [**Third-party components and licences**](ThirdParty.txt)

## Troubleshooting

* **Nothing moves / no pad appears:** read `morejoy.log` in the GlovePIE folder. Check the header (`GlovePIE MoreJoy v1.1.0` and the `build:` line),
  the `PPJoy1 -> ...` line (which output the ini selected) and any `not found` / `error` line.
* **Pad does not appear, log says `PPJoy1 -> vJoy`:** `[Devices]` still has `PPJoy1=1`. Set `x360` or `ds4` and restart GlovePIE.
* **`ViGEmClient.dll (32-bit) not found`:** put it next to `PPT.dll`, or set `Dll=` in `[ViGEm]`.
* **`cannot connect to VIIPER server`:** start the VIIPER server first and make sure its USBIP driver is installed.
* **Stick up/down inverted:** Xbox pad: toggle `InvertY` in `[ViGEm]`. DualShock 4 is never flipped (VIIPER DS4: `DS4InvertY` in `[VIIPER]`).
* **Trigger stuck half pulled:** the script never writes that trigger axis. Write both `Analog5` and `Analog6` (`-1` at rest).
* **vJoy axes missing:** enable all 9 axes, 32 buttons and a POV hat in *Configure vJoy*.
* **GlovePIE says the Kinect SDK is not installed:** `MSRKinectNui.dll` is missing from the GlovePIE folder. **Kinect not detected / no skeleton:** see [docs/KINECT.md](docs/KINECT.md); the `Kinect:` lines in `morejoy.log` say what failed.

## Build from source

Two DLLs are built: `PPT.dll` and `MSRKinectNui.dll`; the other files are in `redist\`.

* **Visual Studio 2026:** open `GlovePIE_MoreJoy.sln`, choose **Release | x86**, press **Ctrl+Shift+B**. Needs the *Desktop development with C++* workload (MSVC v145 + a Windows 10/11 SDK).
* **No IDE:** double-click `build.cmd`. It finds MSBuild itself; the free *Build Tools for Visual Studio 2026* is enough.
* **MinGW-w64:** `build_mingw.sh` (`i686-w64-mingw32-gcc`; builds both DLLs into `bin/Release/`).
* **Tests:** `test/run_tests.sh` (Linux/macOS with gcc) runs the real `morejoy.c` against fake vJoy, ViGEm and VIIPER modules, and (with a mingw-w64 i686 toolchain) a static ABI check of the Kinect shim.

Output: `bin\Release\PPT.dll` and `bin\Release\MSRKinectNui.dll`. The build must be **x86 / Win32**; there is no x64 configuration.
Source is plain C17 in `PPT\morejoy.c`, with `padmap.h` (pad report conversion) and `viiper.h` (VIIPER client); the Kinect shim is `Kinect\msrkinectnui.c`.

## License

MoreJoy is released under the [MIT License](LICENSE). That covers MoreJoy's own files: the source in `PPT\` and `Kinect\`, the built `PPT.dll` and `MSRKinectNui.dll`, the ini files, the example scripts and the docs.

It does **not** cover third-party components, which keep their own licences (details in [ThirdParty.txt](ThirdParty.txt)):

* **GlovePIE** is Copyright Carl Kenner and has its own conditions (see the *Copyright* section of its `readme.txt`), including restrictions on military use and on cheating at online games. The Full package includes it unmodified, and `PPT_orig.dll` is GlovePIE's original `PPT.dll`.
* **`ViGEmClient.dll`** is MIT-licensed (Nefarius); its notice is in `ThirdParty.txt` and must stay with any copy of the DLL.
* **vJoy, ViGEmBus, VIIPER, usbip-win2 and the Kinect for Windows SDK 1.8 (`Kinect10.dll`)** are not included and are separate projects.

The shim contains no VIIPER code (`viiper.h` is an independent implementation of its documented TCP API), so it is not a GPL derivative.

## Credits

* [GlovePIE](https://github.com/GlovePIEPreservation/GlovePIE) by Carl Kenner, preserved by the GlovePIE Preservation project
* [vJoy](https://sourceforge.net/projects/vjoystick/), [ViGEmBus / ViGEmClient](https://github.com/nefarius/ViGEmBus) (Nefarius), [VIIPER](https://github.com/Alia5/VIIPER) (Alia5), [usbip-win2](https://github.com/vadimgrn/usbip-win2)

Not affiliated with any of the projects above.
