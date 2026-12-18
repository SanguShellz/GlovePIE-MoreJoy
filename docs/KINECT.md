# Kinect support (Kinect for Windows SDK 1.8)

GlovePIE 0.46 reads a Kinect through the **beta** Kinect SDK (`MSRKinectNui.dll`), which is no longer available and cannot
coexist with the SDK that every other Kinect for Xbox 360 program needs: **Kinect for Windows SDK 1.8**. MoreJoy ships a
replacement `MSRKinectNui.dll` that GlovePIE loads instead. It forwards what GlovePIE asks for to the SDK 1.8 runtime
(`Kinect10.dll`). `PIEFree.exe` is not modified, and the GlovePIE script syntax (`Kinect.*`, `player1.*`) is unchanged.

Only SDK 1.8 is supported. There is no code for older SDKs.

## Install

1. Install **Kinect for Windows SDK 1.8** (the runtime is enough if you do not develop with it) and check that the sensor
   shows up in Device Manager. A Kinect for Xbox 360 needs its power adapter/USB adapter. If another Kinect program
   works on the PC, this step is done.
2. Copy `MSRKinectNui.dll` into the GlovePIE folder, next to `PIEFree.exe`. (Windows searches the program's own folder
   first, so nothing else has to change.)
3. Run `KinectScripts\TestKinect.PIE` from the GlovePIE folder. GlovePIE's own message that the Kinect SDK is
   not installed should be gone, and the Kinect values should move.

`MSRKinectNui.dll` is independent of `PPT.dll`: use either one or both. It must be the **32-bit** build (GlovePIE is a
32-bit program). The 32-bit SDK 1.8 runtime is installed on 64-bit Windows as well.

**Uninstall:** delete `MSRKinectNui.dll` from the GlovePIE folder.

## Settings and log

`morejoy.ini` has one Kinect key (`[Kinect]` `DepthStream`, see [CONFIGURATION.md](CONFIGURATION.md)). Logging uses
`[General]` `Log` and `LogRaw` and goes to `morejoy.log`, the same file as `PPT.dll`; the Kinect lines start with `Kinect:`.

A healthy start looks like this:

    Kinect: ---- GlovePIE MoreJoy v1.1.0 (MSRKinectNui.dll shim for Kinect SDK 1.8) loaded ----
    Kinect: C:\Windows\SysWOW64\Kinect10.dll, file version ...
    Kinect: MSR_NUIGetDeviceCount -> 1 (0x00000000)
    Kinect: MSR_NuiCreateInstanceByIndex(0) -> 0x00000000, sensor ...
    Kinect: NuiInitialize(0x9) -> 0x00000000
    Kinect: NuiSkeletonTrackingEnable(00000000, 0x0) -> 0x00000000

## Troubleshooting

* **GlovePIE says the SDK is not installed:** `MSRKinectNui.dll` is not in the GlovePIE folder, is the wrong bitness,
  or failed to load. With `Log=1` a `morejoy.log` that has no `Kinect:` lines means GlovePIE never loaded it.
* **`Kinect10.dll not found` in the log:** install the SDK 1.8 runtime.
* **Device count 0:** the sensor is not detected by Windows. Check power, USB and that another Kinect program sees it.
* **`NuiInitialize` fails:** another program is using the Kinect (only one program can use a sensor at a time), or the
  runtime is not healthy. Close the other program.
* **Everything starts but no skeleton data:** set `DepthStream=1` in `[Kinect]` and restart GlovePIE. GlovePIE
  initialises the Kinect with the depth option but never opens a depth stream, and some setups only track a body when one is open.
  Stand 1.2 to 3.5 m from the sensor in full view.

## What is and is not supported

GlovePIE 0.46 only uses these parts of the Kinect API, and they are all that is implemented: initialise / shut down, skeleton
tracking, the tilt motor (get / set angle) and the sensor name. GlovePIE has no depth, colour, audio or speech support, so the
shim has none either. The first Kinect (index 0) is the one tested; several sensors should work through their index but are
unverified.

## How it works

Found by disassembling `PIEFree.exe`:

* GlovePIE calls `LoadLibraryW("MSRKinectNui.dll")` with no path and resolves 18 exports by name. Eight are required, or it
  reports the SDK as not installed: `NuiInitialize`, `NuiShutdown`, `MSR_NUIGetDeviceCount`, `MSR_NuiSetDeviceStatusCallback`,
  `MSR_NuiGetPropsBlob`, `MSR_NuiGetPropsType`, `MSR_NuiCreateInstanceByIndex` and `MSR_NuiDestroyInstance`. Only the
  count, create and destroy calls are made; the rest just have to exist. All are `cdecl`.
* `MSR_NuiCreateInstanceByIndex` returns an `INuiInstance`: a plain C++ object (not COM) whose methods GlovePIE calls with
  `__thiscall` through vtable slots (byte offset = slot x 4). The shim returns an object with the same 18-slot vtable, whose
  used slots call the matching `INuiSensor` COM methods that `NuiCreateSensorByIndex` provides in `Kinect10.dll`.
* GlovePIE's skeleton frame layout (floor plane at +0x10, six skeletons from +0x30, 0x1b4 bytes each) is the SDK 1.x layout, so
  frames are copied through unchanged. The beta SDK's HRESULT for "no frame yet" (`0x83010001`) is the same value SDK 1.8 uses.

## Building and testing

`MSRKinectNui.dll` is built by the same scripts as `PPT.dll` (`build.cmd`, the solution, or `build_mingw.sh`); source is
`Kinect\msrkinectnui.c`, plain C, with the Visual Studio project `Kinect\MSRKinectNui.vcxproj`. The build must be x86.

* `test/kinect_abi_check.sh` (part of `test/run_tests.sh`; needs a mingw-w64 i686 toolchain, otherwise it is skipped) builds the
  DLL and checks the export names and that every method pops the right number of stack bytes. A wrong count would corrupt
  GlovePIE's stack, so this is worth running after any change to the method signatures. It does not talk to a Kinect.
* `Kinect\check_slots.py` is for developers: it reads the SDK's `NuiApi.h` (`%KINECTSDK10_DIR%\inc\NuiApi.h`) and
  compares the `INuiSensor` vtable slot numbers used in `msrkinectnui.c` (the `SN_*` constants) with the header.
  You do not need it to use the DLL.
