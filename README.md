# BloodRawr

The archive manager you'll never pay for. You're on a 40-day free trial. It's day eleven thousand and something.

![The trial popup: your 40-day free trial, day 11,574](docs/popup.png)

**[Download BloodRawr for Windows](https://github.com/Ennyw/bloodrawr/raw/main/download/BloodRawr.zip)** (752 KB zipped). Unzip it and run
it. It isn't signed, so Windows may say it "protected your PC": choose **More info**, then **Run anyway**.

One 1.4 MB `.exe` for 64-bit Windows, written in [Blood](https://github.com/anomalyco/blood) with a native window
drawn on your graphics card. No installer, no account, no Electron. It fits on a floppy disk, with 12 KB to spare.

- **Opens** RAR, 7z, ZIP, TAR, TAR.GZ, TAR.XZ and TAR.BZ2, split ones included.
- **Browse** folders and archives in one window. Double-click to go in, Backspace to go up.
- **Extract** everything, just what you've picked, or several archives at once. Each goes in a new folder, so it
  never overwrites anything.
- **Add** files and folders to a new ZIP, or drag them in.
- **Test** an archive for damage before you blame it.
- **Buy a licence.** Go on. See what happens.

| Dark | Light |
| --- | --- |
| ![Picking two photos out of a RAR](docs/dark.png) | ![Browsing a folder in light mode](docs/light.png) |

## How it works

The window and everything in it is Blood, about 60% of the finished file. Reading and making archives is done by
[libarchive](https://libarchive.org), a C library, on its own thread, so the window never freezes and Escape stops any job. Two small
C files connect them and add what Blood doesn't have yet: drag and drop, drive letters and local time.

Names inside an archive can't climb out of the folder you extract to. Links are left out, and it tells you when it
does that. Files from a downloaded archive keep Windows' "this came from the internet" mark.

## What it doesn't do

- Open archives with passwords, make RAR files, or repair broken ones.
- Add itself to the right-click menu in Explorer.
- Open Zstandard archives, or CAB and ISO files. They wouldn't have fitted on the floppy.

## Build it

You need Blood 0.0.25 and its [Windows tools](https://github.com/anomalyco/blood/blob/dev/docs/windows-bootstrap.md).

```powershell
blood test
blood build bloodrawr.main --opt z -o BloodRawr.exe
```

That makes a slightly bigger file. The released one was built from Linux, with `--lto full` and every C file compiled
with `-Oz -ffunction-sections -fdata-sections`. Full LTO also needs the two half-float helpers in `small/half.c`, and
the linker had `/mllvm:-inline-threshold=-20`. Building it on Windows hasn't been tried yet.

It has been tested on Windows 10. If it works on 11, or doesn't, open an issue.

## Licence

[MIT](LICENSE). The libraries it includes keep their own licences, listed in [LICENSES.txt](LICENSES.txt).

An independent joke that happens to work. Not made by, connected to or approved by win.rar GmbH.
