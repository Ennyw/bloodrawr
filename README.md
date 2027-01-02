# BloodRawr

[![Awesome Blood](https://img.shields.io/badge/Awesome-Blood-7a1f2b)](https://ngmisl.github.io/awesome-blood/)

The archive manager you'll never pay for. You're on a 40-day free trial. It's day eleven thousand and something.

![The trial popup: your 40-day free trial, day 11,574](docs/popup.png)

**[Download BloodRawr for Windows](https://github.com/Ennyw/bloodrawr/releases/latest/download/BloodRawr.exe)**. It's one file, so there's nothing to install: run it. It isn't signed, so
Windows may say it "protected your PC": choose **More info**, then **Run anyway**.

**[Download BloodRawr for Linux](https://github.com/Ennyw/bloodrawr/releases/latest/download/BloodRawr-linux.tar.xz)**. Extract it and run `BloodRawr`. It needs 64-bit Linux from 2022 or
later, such as Ubuntu 22.04 or Debian 12, and a Vulkan driver.

**[Download BloodRawr for AI](https://github.com/Ennyw/bloodrawr/releases/latest/download/BloodRawr-MCP.mcpb)**. No window at all: it's an MCP
server that lets Claude and other AI apps look inside archives without extracting them. [How to set it up](mcp/README.md).

Written in [Blood](https://github.com/anomalyco/blood) with a native window drawn on your graphics card. No installer, no account,
no Electron.

- **Opens** RAR, 7z, ZIP, TAR, ISO, CAB, DEB, LHA and CPIO, TARs squeezed with gz, xz, bz2 or Zstandard, and split archives.
- **Browse** folders and archives in one window. Double-click to go in, Backspace to go up.
- **Open a file** without extracting the archive. Double-click it. That works on an archive inside an archive too. Programs stay shut until you
  extract them yourself.
- **Extract** everything, just what you've picked, or several archives at once. Each goes in a new folder, so it
  never overwrites anything.
- **Add** files and folders to a new ZIP, or drag them in.
- **Right-click** any file in Explorer to extract it or zip it up. Press **Add to Windows** in the app to switch that on, or off again.
- **Passwords** work on RAR, 7z and ZIP, even when the file names are hidden too. It asks once, and forgets it when you close the archive.
- **Lock your own** ZIPs with a password, using AES-256.
- **Test** an archive for damage before you blame it.
- **Buy a licence.** Go on. See what happens.

## What opens what

| | The app | BloodRawr for AI |
| --- | --- | --- |
| RAR, 7z, ZIP, TAR, split archives | Yes | Yes |
| ISO, CAB, DEB, LHA, CPIO, TAR.ZST | Yes | Yes |
| Single squeezed files, such as `.gz` and `.zst` | No | Yes |
| ZIPs with a password | Yes, it asks | Yes, if you give it the password |
| RARs and 7z files with a password | Yes, it asks | Yes, if you give it the password |
| Search inside archives, and archives inside those | You can open those, not search them | Yes |
| Extract files | Yes | No, it only reads |
| Make ZIPs, with or without a password | Yes | No |

| Dark | Light |
| --- | --- |
| ![Picking two photos out of a ZIP](docs/dark.png) | ![Browsing a folder with the lights on](docs/light.png) |

![It asks for the password, in the middle of a big red window with two bored eyes](docs/lock.png)

## How it works

The window and everything in it is Blood, more than half of the finished file. Reading and making archives is done by
[libarchive](https://libarchive.org), a C library, on its own thread, so the window never freezes and Escape stops any job. A little
C connects them and adds what Blood doesn't have yet, such as drag and drop, local time and a file picker on Linux.

Names inside an archive can't climb out of the folder you extract to. Links are left out, and it tells you when it
does that. Files from a downloaded archive keep Windows' "this came from the internet" mark.

## What the app doesn't do

- Make RAR files, which only WinRAR is allowed to, or repair broken ones.
- Hide the names in a ZIP. The password locks what's in the files, but anyone can see what they're called.
- Open RARs from the 90s that have a password.
- Go online, until you press the update arrow. After that it also asks GitHub once a day whether there's a newer version. Nothing about you or your files is sent.
- Drag and drop under Wayland on Linux. Use **Add**, or open files with it.
- Open ISOs that are only UDF, such as the ones Windows comes on. Windows opens those itself if you double-click them.
- On Linux, open old LHA files with Japanese names.

## Thanks

[M2AF](https://github.com/M2AF) for the right-click menu and getting it to build on Windows, and [sephirothteo](https://github.com/sephirothteo) for
making similar names extract properly.

## Build it

You need [Blood](https://github.com/anomalyco/blood) 0.0.30. On Windows, get its
[Windows tools](https://github.com/anomalyco/blood/blob/dev/docs/windows-bootstrap.md) too.

```powershell
blood test
blood build bloodrawr.main --release --opt z -o BloodRawr.exe
```

On Linux you need Clang 19, [wgpu-native](https://github.com/gfx-rs/wgpu-native) 29 and the packages listed in
[Blood's guide](https://github.com/anomalyco/blood/blob/dev/pkg/ui/README.md). [The workflow](.github/workflows/build.yml) is how the released
ones are made, step by step.

It has been tested on Windows 10 and Windows Server 2025, and on Linux with a virtual screen, under X11 and Wayland. It hasn't met a real Linux
desktop yet. If it works on yours, or on Windows 11, or doesn't, open an issue.

## Licence

[MIT](LICENSE). The libraries it includes keep their own licences, listed in [LICENSES.txt](LICENSES.txt).

An independent joke that happens to work. Not made by, connected to or approved by win.rar GmbH.
