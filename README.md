# NvTray

A small portable tray utility for NVIDIA graphics cards on Windows 11. No installer: one exe and an ini file.

- NVIDIA Smooth Motion and RTX Dynamic Vibrance per application
- Output color depth per monitor (RGB 8 or 10 bit)
- Maximum power, temperature and voltage limits (on by default, can be turned off in Settings)
- Automatic GPU and memory overclocking with the OC Scanner built into the NVIDIA driver
- AV1 recording (NVENC) and instant replay kept in RAM
- Recording of all system sound or the game only, with an optional microphone (mixed in or as a separate track)
- AVIF screenshots and a PrtScr capture bar with text recognition, including delayed capture
- Window screenshots with transparent rounded corners, including open menus
- FPS, GPU and CPU overlay
- Notifications about new NVIDIA drivers, NvTray and ffmpeg
- Czech, English, German, Polish and Slovak

## Automatic OC

Settings → Automatic OC runs the driver's own OC Scanner (about 10 minutes). The result stays applied after a restart,
unchecking the item restores the original settings. It uses undocumented NVAPI functions and has only been tested on
an RTX 4090. The driver or computer may freeze during the test, so close games and save your work first. After
reinstalling the NVIDIA driver the item may stay checked although the overclock is gone; uncheck it and run the test again.

## Requirements

- Windows 11 26H2 or newer
- NVIDIA graphics card (recording needs AV1 NVENC, RTX 40 series or newer)
- [ffmpeg](https://www.gyan.dev/ffmpeg/builds/) for recording and screenshots. NvTray offers to download it.
- Optional: [PawnIO](https://pawnio.eu) for CPU temperature and power (Intel, AMD Ryzen)

## ARM64

The ARM64 build is **experimental and untested** (no hardware available). CPU temperature comes from Windows thermal zones
if the machine reports them, CPU power is not available, and the downloaded ffmpeg is an x64 build running under emulation.

## Building

Releases are built by [GitHub Actions](.github/workflows/build.yml) with MSVC from the sources in this repository.

Locally you need the [NVAPI](https://github.com/NVIDIA/nvapi) headers in `nvapi/` (or set `NVAPI`):

- MSVC: `build.cmd` from a Visual Studio developer command prompt
- MinGW-w64: `sh build.sh`

See [README.txt](README.txt) (Czech) for usage and ini options, and [THIRD-PARTY.md](THIRD-PARTY.md) for third-party components.

## License

[MIT](LICENSE). Third-party components keep their own licenses, see [THIRD-PARTY.md](THIRD-PARTY.md).
