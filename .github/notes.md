**3.0.1 heals files off dying disks.** When a USB stick or drive refused to read part of a `.rawr`, 3.0.0 gave up. Now it treats that part as missing and rebuilds it, like any other damage. Small archives also get twice the repair data. In 17,604 random tests with up to 4% gone, 99.8% healed perfectly, and it owned up to the rest. If you have 3.0.0, press the arrow.

New in 3.0:

**Meet `.rawr`: an archive that heals itself.**

Pick some files and press **Rawr this**, or right-click them in Windows.

- **It heals.** Every one carries 5% extra. If part of it gets damaged, BloodRawr rebuilds what's missing when you open it. The damaged one is left alone.
- **See for yourself.** Press **Take a bite**. It chews a hole in a copy, then heals it in front of you. Yours is never touched.
- **Quicker to make than a RAR, and smaller.** The same 400 MB folder took 23 seconds and came to 143 MB. RAR took 41 seconds and came to 161 MB. Both had 5% for repairs.
- **With a password, even the file names are hidden.**
- **Nobody's locked in.** It's a 7z underneath, so rename it to `.7z` and 7-Zip opens it.
- **It's open.** [One page](https://github.com/Ennyw/bloodrawr/blob/main/rawr/FORMAT.md) says how the format works, and you can [race it yourself](https://github.com/Ennyw/bloodrawr/tree/main/bench).

**Your AI can make them too.** Tell it to pack a folder into a `.rawr` and it does. It never changes, overwrites or deletes your files.

The trial popup has calmed down too. It's once a week now.

It still opens RAR, 7z, ZIP and the rest, and makes ZIPs. [Here's everything it does](https://github.com/Ennyw/bloodrawr#readme).

| | |
| --- | --- |
| **Windows 10 and 11** | `BloodRawr.exe`. Nothing to install, just run it. If you have 2.0 or later, press the arrow in it instead. |
| **Linux**, 64-bit, from 2022 or later | `BloodRawr-linux.tar.xz` |
| **Claude and other AI apps** | `BloodRawr-MCP.mcpb` |

It isn't signed, so Windows may say it "protected your PC": choose **More info**, then **Run anyway**.
