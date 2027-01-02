# BloodRawr

[![Awesome Blood](https://img.shields.io/badge/Awesome-Blood-7a1f2b)](https://ngmisl.github.io/awesome-blood/)

The archive manager you'll never pay for. You're on a 40-day free trial. It's day eleven thousand and something.

![The trial popup: your 40-day free trial, day 11,574](docs/popup.png)

**[Download BloodRawr for Windows](https://github.com/Ennyw/bloodrawr/raw/main/download/BloodRawr.zip)** (811 KB zipped). Unzip it and run
it. It isn't signed, so Windows may say it "protected your PC": choose **More info**, then **Run anyway**.

**[Download BloodRawr for Linux](https://github.com/Ennyw/bloodrawr/raw/main/download/BloodRawr-linux.tar.xz)** (1.5 MB zipped).
Extract it and run `BloodRawr`. It needs 64-bit Linux from 2022 or later, such as Ubuntu 22.04 or Debian 12, and a Vulkan driver.

**[Download BloodRawr for AI](https://github.com/Ennyw/bloodrawr/raw/main/download/BloodRawr-MCP.mcpb)** (0.9 MB, new). No window at
all: it's an MCP server that lets Claude and other AI apps look inside archives without extracting them. [How to set it up](mcp/README.md).

One 1.6 MB `.exe` for 64-bit Windows, written in [Blood](https://github.com/anomalyco/blood) with a native window
drawn on your graphics card. No installer, no account, no Electron. The Linux one is 3.7 MB, because it brings its own
graphics library. The Windows one used to fit on a floppy disk. Then people wanted ISOs.

- **Opens** RAR, 7z, ZIP, TAR, ISO, CAB, DEB, LHA and CPIO, TARs squeezed with gz, xz, bz2 or Zstandard, and split archives.
- **Explorer right-click menu** on Windows: adds a clean **BloodRawr** submenu with just the essentials — **Unzip here**, **Unzip to folder**, and **Add to archive** (no admin required; multi-select files pack into one ZIP).
- **Runs quietly in the background**: closing the window hides BloodRawr to the Windows system tray. Right-click actions run in the background with a compact dark progress popup only for longer jobs.
- **Archive-focused window**: no file browser clutter — drop an archive to inspect/test/extract it, or drop files and folders to zip them.
- **Safe extraction**: files never overwrite existing files on "Unzip here", archive paths can't climb out of the destination folder, and downloaded archives keep Windows' Mark of the Web.
- **Buy a licence.** Click the trial day pill. Go on. See what happens.

## What opens what

| | The app | BloodRawr for AI |
| --- | --- | --- |
| RAR, 7z, ZIP, TAR, split archives | Yes | Yes |
| ISO, CAB, DEB, LHA, CPIO, TAR.ZST | Yes | Yes |
| Single squeezed files, such as `.gz` and `.zst` | No | Yes |
| ZIPs with a password | No | Yes, if you give it the password |
| RARs and 7z files with a password | No | No |
| Search inside archives, and archives inside those | No | Yes |
| Extract files | Yes | No, it only reads |
| Make ZIPs | Yes | No |

| Dark | Light | Explorer context menu |
| --- | --- | --- |
| ![Picking two photos out of a RAR](docs/dark.png) | ![Browsing a folder in light mode](docs/light.png) | ![BloodRawr Windows Explorer right-click menu](docs/context-menu.png) |

## How it works

The window and everything in it is Blood, more than half of the finished file. Reading and making archives is done by
[libarchive](https://libarchive.org), a C library, on its own thread, so the window never freezes and Escape stops any job. A little
C connects them and adds what Blood doesn't have yet, such as drag and drop, local time and a file picker on Linux.

Names inside an archive can't climb out of the folder you extract to. Links are left out, and it tells you when it
does that. Files from a downloaded archive keep Windows' "this came from the internet" mark.

## What the app doesn't do

- Open archives with passwords, make RAR files, or repair broken ones.
- Drag and drop under Wayland on Linux. Use **Add**, or open files with it.
- Open ISOs that are only UDF, such as the ones Windows comes on. Windows opens those itself if you double-click them.
- On Linux, open old LHA files with Japanese names.

## CLI & Windows Integration

- `BloodRawr.exe --background` — start hidden in the system tray (registers the Explorer right-click menu automatically unless disabled).
- `BloodRawr.exe --install-menu` / `--uninstall-menu` — register or remove the HKCU Explorer context menu manually.
- `BloodRawr.exe --extract-here <archive>` — unzip directly beside the archive in the background.
- `BloodRawr.exe --extract-folder <archive>` — unzip into `<archive-name>\` in the background.
- `BloodRawr.exe --pack <path>` — zip file(s)/folder(s) in the background (rapid Explorer multi-select calls coalesce into one ZIP).
- `BloodRawr.exe --quit` — cleanly stop the background tray instance.

## Build it

On Windows (with Blood and Visual Studio 2022 Build Tools):

```powershell
.\build.ps1 -RunTests -LaunchBackground
```

Or manually from a VS x64 Developer Command Prompt:

```powershell
blood test
blood build bloodrawr.main --opt z -o BloodRawr.exe
```

That makes a bigger file. The released ones were built from Linux with Blood 0.0.25, with `--lto full` and every C file compiled
with `-Oz -ffunction-sections -fdata-sections`. Full LTO also needs the two half-float helpers in `small/half.c`, and
the linker had `/mllvm:-inline-threshold=-20`. Building it on Windows hasn't been tried yet.

On Linux you need Clang 19, [wgpu-native](https://github.com/gfx-rs/wgpu-native) 29 and the packages listed in
[Blood's guide](https://github.com/anomalyco/blood/blob/dev/pkg/ui/README.md). The released one has wgpu-native built in, as a static
library made with only its `wgsl` and `vulkan` features and `opt-level = "z"`.

It has been tested on Windows 10, and on Linux with a virtual screen, under X11 and Wayland. It hasn't met a real Linux
desktop yet. If it works on yours, or on Windows 11, or doesn't, open an issue.

## Licence

[MIT](LICENSE). The libraries it includes keep their own licences, listed in [LICENSES.txt](LICENSES.txt).

An independent joke that happens to work. Not made by, connected to or approved by win.rar GmbH.
