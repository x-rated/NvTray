# NvTray

A small portable tray utility for NVIDIA graphics cards on Windows 11. No installer: one exe and an ini file.

- NVIDIA Smooth Motion and RTX Dynamic Vibrance per application
- Maximum power, temperature and voltage limits (on by default, can be turned off in Settings)
- Automatic GPU and memory overclocking with the OC Scanner built into the NVIDIA driver
- AV1 recording (NVENC) and instant replay kept in RAM
- AVIF screenshots and a PrtScr capture bar with text recognition
- Window screenshots with transparent rounded corners, including open menus
- FPS, GPU and CPU overlay
- Notifications about new NVIDIA drivers, NvTray and ffmpeg
- Czech, English, German, Polish and Slovak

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
