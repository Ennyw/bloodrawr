<p align="center"><img src="docs/logo.svg" width="112" alt=""></p>

<h1 align="center">BloodRawr</h1>

<p align="center"><b>English</b> · <a href="README.zh-CN.md">简体中文</a> · <a href="README.ru.md">Русский</a></p>

<p align="center"><b>Archives that heal themselves.</b><br>
Opens RAR, 7z, ZIP and the rest. Makes <code>.rawr</code> files, which repair their own damage. Free, and it has teeth.<br>
You can delete WinRAR now.</p>

<p align="center">
<a href="https://github.com/Ennyw/bloodrawr/releases/latest/download/BloodRawr.exe"><img src="https://img.shields.io/badge/Download_for_Windows-C4162A?style=for-the-badge" alt="Download for Windows"></a>
<a href="https://github.com/Ennyw/bloodrawr/releases/latest/download/BloodRawr-linux.tar.xz"><img src="https://img.shields.io/badge/Linux-30363D?style=for-the-badge" alt="Download for Linux"></a>
<a href="https://github.com/Ennyw/bloodrawr/releases/latest/download/BloodRawr-MCP.mcpb"><img src="https://img.shields.io/badge/For_your_AI-30363D?style=for-the-badge" alt="Download for your AI"></a>
</p>

<p align="center">
<img src="https://img.shields.io/badge/size-2.6_MB-30363D?style=flat-square&labelColor=21262D" alt="2.6 MB">
<a href="https://github.com/Ennyw/bloodrawr/actions/workflows/build.yml"><img src="https://img.shields.io/github/actions/workflow/status/Ennyw/bloodrawr/build.yml?branch=main&label=tests&style=flat-square&labelColor=21262D&color=30363D" alt="Tests"></a>
<a href="LICENSE"><img src="https://img.shields.io/badge/licence-MIT-30363D?style=flat-square&labelColor=21262D" alt="MIT licence"></a>
<a href="https://github.com/anomalyco/blood"><img src="https://img.shields.io/badge/written_in-Blood-C4162A?style=flat-square&labelColor=21262D" alt="Written in Blood"></a>
</p>

![A chunk breaks out of an archive, and it puts itself back together](docs/heal.gif)

<p align="center"><a href="https://ennyw.github.io/bloodrawr/"><b>Bite one yourself on the website</b></a></p>

> It's the archive manager you'll never pay for. You get a 40-day free trial, and you're on day eleven thousand and something.
> It reminds you once a week.
> There's a button to buy a licence. Go on. See what happens.

## Meet .rawr

RAR files belong to WinRAR, and nobody else is allowed to make them. So here's another one.

- **It heals.** Every `.rawr` carries 5% extra, or 10% when it's under 4 MB. If part of it gets damaged, BloodRawr spots it, rebuilds what's missing and carries on.
  The damaged one is left alone.
- **It's quicker to make than a RAR, and smaller.** See below.
- **Passwords hide everything,** names included.
- **Nobody's locked in.** It's a 7z underneath. Rename it to `.7z` and 7-Zip opens it.
- **It's open.** [One page](rawr/FORMAT.md) says how it works, so anyone can support it, and no permission is needed.

**Don't believe it? Press Take a bite.** It chews a hole in a copy of your `.rawr`, heals it, and compares the two byte for byte. Your real one is only read.

![Chomp. About 4% of the copy is gone, and crumbs fly out of a wall of little blocks](docs/bite.png)

| The same 400 MB folder, 5,600 files | Time | Size |
| --- | --- | --- |
| **`.rawr`, with 5% for repairs** | **23 s** | **143 MB** |
| RAR, with 5% for repairs | 41 s | 161 MB |
| RAR, without | 37 s | 153 MB |
| 7z, fast setting, which can't be repaired | 31 s | 140 MB |
| 7z, normal setting, which can't be repaired | 90 s | 127 MB |

| Git for Windows, 459 MB, 9,547 files, on Windows | Time | Size |
| --- | --- | --- |
| **`.rawr`, with 5% for repairs** | **18 s** | **122 MB** |
| RAR, with 5% for repairs | 19 s | 160 MB |
| 7z, fast setting, which can't be repaired | 16 s | 119 MB |
| 7z, normal setting, which can't be repaired | 68 s | 96 MB |

The first is programs, documents, code and some photos, on 2 cores. The second is on 4, and it's close on time. If size is all you care about, 7-Zip on its normal setting still wins. Yours will differ:
things that are squeezed already, such as films, don't get smaller in any of them. [Race them on your own files](bench).

**What it's for:** a big download where one bad chunk would mean starting again. Photos on a USB stick you won't look at for ten years. A folder
whose file names say too much.

## What it does

- **Opens** RAR, 7z, ZIP, TAR, ISO, CAB, DEB, LHA and CPIO, split archives, and anything squeezed with
  gz, xz, bz2 or Zstandard.
- **Passwords** work on RAR, 7z and ZIP, old and new, even when the file names are hidden too. It asks once, and forgets it
  when you close the archive.
- **Opens a file without extracting.** Double-click it. That works on an archive inside an archive too.
- **Right-click** in Windows to open, extract here, extract to a folder, make a ZIP or a `.rawr`, or add a password. Press **Add to Windows** in the app
  to switch that on, or off again.
- **Makes `.rawr` files and ZIPs** on every core you have, locked with AES-256 if you like.
- **Extracts** several archives at once. Each goes in a new folder, so it never overwrites anything.
- **Tests** an archive for damage before you blame it, and **updates itself** when you press the arrow.

| It asks nicely | It judges you |
| --- | --- |
| ![What's the password? In a big red window with two bored eyes](docs/lock.png) | ![Day 11,579 of your 40-day free trial. You're bleeding us dry](docs/popup.png) |

| Lights off | Lights on |
| --- | --- |
| ![Picking two photos out of a ZIP](docs/dark.png) | ![Browsing a folder with the lights on](docs/light.png) |

## Get it

| | |
| --- | --- |
| **Windows 10 and 11** | Run [`BloodRawr.exe`](https://github.com/Ennyw/bloodrawr/releases/latest/download/BloodRawr.exe). That's the whole thing. There's nothing to install. |
| **Linux**, 64-bit, from 2022 or later | Extract [`BloodRawr-linux.tar.xz`](https://github.com/Ennyw/bloodrawr/releases/latest/download/BloodRawr-linux.tar.xz) and run `BloodRawr`. It needs a Vulkan driver. |
| **Scripts** | `BloodRawr.exe --rawr "C:\some folder"` makes `some folder.rawr` beside it and closes. `--unzip` with an archive extracts it to a new folder. |
| **Claude and other AI apps** | [`BloodRawr-MCP.mcpb`](https://github.com/Ennyw/bloodrawr/releases/latest/download/BloodRawr-MCP.mcpb). [How to set it up](mcp/README.md). |

It isn't signed yet, though [that's being sorted](SIGNING.md). Windows may say it "protected your PC": choose **More info**, then **Run anyway**,
if you're happy to.

**To remove it,** press **Remove from Windows** in the app if you'd added it to the right-click menu, then delete the file. What's left is one small setting: on
Windows, `HKEY_CURRENT_USER\Software\BloodRawr`. On Linux, `~/.config/bloodrawr` and `~/.config/bloodrawr-popup`.

## Let your AI look inside

There's one with no window at all: an MCP server, so you can ask "which of these backups has my CV in it?" and your AI goes and finds out.
It searches inside archives, and archives inside those, without extracting any of them.

It makes them too. "Pack my game mods folder into a .rawr" is all it takes, and it goes off and does it. It never changes, overwrites or deletes your files, and it
never goes online.

## Next to WinRAR

| | BloodRawr | WinRAR |
| --- | --- | --- |
| Download for Windows | 2.6 MB | [3.7 MB](https://www.rarlab.com/download.htm) |
| Price | Free | 40-day trial, then a licence |
| Open source | Yes | No |
| On Linux | A proper window | Command line only |
| Lets an AI search your archives | Yes | No |
| Opens locked RAR, 7z and ZIP | Yes | Yes |
| Makes ZIPs, with or without a password | Yes | Yes |
| Hides file names behind the password | Yes, in a `.rawr` | Yes, in a RAR |
| Makes RAR files | No. Only they're allowed to | Yes |
| Makes archives that can be repaired | Yes, always | If you tick the box |
| Repairs broken RAR and ZIP files | No | Yes, if it can |
| Opens ARJ and UUE | No | Yes |
| Teeth | 38 | 0 |

## It's careful

- **Nothing climbs out.** Names inside an archive can't leave the folder you extract to. Links are left out, and it says when it does that.
- **Programs stay shut.** Double-clicking one inside an archive won't run it. You have to extract it first.
- **Windows still knows.** Files from a downloaded archive keep the "this came from the internet" mark.
- **Passwords are never written down.**
- **It's offline until you press the update arrow.** After that it asks GitHub once a day whether there's a newer version. Nothing about you
  or your files is sent.

Before 2.0 came out it was fed about 590,000 deliberately broken archives, and the part that reads `.rawr` files has had another 195,000 of its own. No crashes.

Healing was tested by damaging archives in 17,604 random ways, each with up to 4% gone. 17,565 of them, 99.8%, came back exactly the same. The other 39 were small archives
with several separate holes. It said it couldn't heal those, and never once called a bad repair good. It copes with disks that won't give up some of their bytes at all, too.

<details>
<summary><b>How it works</b></summary>

The window and everything in it is [Blood](https://github.com/anomalyco/blood), drawn on your graphics card. There's no Electron. Reading and
making archives is done by [libarchive](https://libarchive.org), a C library, on its own thread, so the window never freezes and Escape stops
any job. `.rawr` files are the exception: [that part](rawr) is Blood from end to end, and runs as a second BloodRawr with no window, so an
archive that's broken in some clever way can't take the window down with it. A little C connects them, takes the locks off RAR and 7z files, and adds what Blood doesn't have yet, such as drag and drop.

</details>

<details>
<summary><b>What it doesn't do</b></summary>

- Make RAR files, which only WinRAR is allowed to, or repair broken ones.
- Heal a `.rawr` that has lost more than about 5%, or has a little damage spread all over it, or has had a piece taken out of the middle so that everything after has moved. It gets out whatever files are still good, and tells you.
- Hide the names in a ZIP. Use a `.rawr` for that. The ZIP's password locks what's in the files, but anyone can see what they're called.
- Open RARs from the 90s that have a password.
- Open ISOs that are only UDF, such as the ones Windows comes on. Windows opens those itself if you double-click them.
- Drag and drop under Wayland on Linux. Use **Add**, or open files with it.
- Open old LHA files with Japanese names, on Linux.

It has been tested on Windows 10 and Windows Server 2025, and on Linux with a virtual screen, under X11 and Wayland. It hasn't met a real
Linux desktop yet. If it works on yours, or doesn't, [tell me](https://github.com/Ennyw/bloodrawr/issues/new).

</details>

<details>
<summary><b>Build it</b></summary>

You need [Blood](https://github.com/anomalyco/blood) 0.0.30. On Windows, get its
[Windows tools](https://github.com/anomalyco/blood/blob/dev/docs/windows-bootstrap.md) too.

```sh
blood test
blood build bloodrawr.main --release --opt s -o BloodRawr
```

On Linux you need Clang 19, [wgpu-native](https://github.com/gfx-rs/wgpu-native) 29 and the packages listed in
[Blood's guide](https://github.com/anomalyco/blood/blob/dev/pkg/ui/README.md). [The workflow](.github/workflows/build.yml) is how the released
ones are made, step by step. On Windows, name it `BloodRawr.exe`.

</details>

## Thanks

[M2AF](https://github.com/M2AF) for the right-click menu and getting it to build on Windows, and
[sephirothteo](https://github.com/sephirothteo) for making similar names extract properly.

There's more like this in [Awesome Blood](https://ngmisl.github.io/awesome-blood/).

If it got rid of a nag screen for you, a star helps other people find it. If WinRAR's nag screen was the best part of your day, this has one too.

## Licence

[MIT](LICENSE). The libraries it includes keep their own licences, listed in [LICENSES.txt](LICENSES.txt).

An independent joke that happens to work. Not made by, connected to or approved by win.rar GmbH.
