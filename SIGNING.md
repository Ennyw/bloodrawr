# Code signing policy

BloodRawr isn't signed yet. It's applying to the [SignPath Foundation](https://signpath.org), which signs open source programs for free. Until then,
Windows may warn you about it. If it's accepted, releases will say: *Free code signing provided by SignPath.io, certificate by SignPath Foundation.*

## Who does what

| | |
| --- | --- |
| Author, reviewer and approver | [Ennyw](https://github.com/Ennyw) |

Changes from anyone else come as pull requests, and are reviewed before they go in. Every release is approved by hand.

## Where the programs come from

GitHub builds every release from the source in this repository, with [this workflow](.github/workflows/build.yml), which also runs the tests. Nothing that's released is
built on somebody's own computer. The product name is always `BloodRawr` and the version is the release's.

## Privacy

BloodRawr doesn't send anything about you or your files to anyone. It goes online only to ask GitHub for its newest version, and to fetch it: when you press the
update arrow, and once a day after the first time you've pressed it. GitHub sees what it would if you opened the page yourself, under
[its own privacy statement](https://docs.github.com/site-policy/privacy-policies/github-privacy-statement). Never press the arrow and it never goes online.

## What it changes on your PC

It adds itself to the right-click menu and `Open with` only when you press **Add to Windows**, and the same button takes it out again. There's no installer.
[How to remove it](README.md#get-it).
