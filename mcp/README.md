# BloodRawr for AI

Someone said nobody needs an archive manager now that AI can extract everything. Fair. So this is BloodRawr for the AI.
No window, no trial popup, about 1 MB.

It's an [MCP](https://modelcontextprotocol.io) server with four tools. Three look inside archives without extracting
them, and save nothing to disk. The fourth makes one.

- **`peek`** says what's in an archive. Small ones are listed. Big ones are summed up, with warnings about passwords,
  damage, zip bombs and names that try to escape the folder.
- **`read`** gets one file out: text a page at a time, pictures as pictures.
- **`find`** searches an archive, or every archive in a folder, and the archives inside those.
- **`make`** packs files and folders into a new [`.rawr`](../rawr/FORMAT.md), which can repair itself, with a password if you like. Ask for it in plain words: "pack
  my game mods folder into a .rawr". It never changes, overwrites or deletes anything. Big folders take minutes, and it says how far it's got.

It opens RAR, 7z, ZIP, `.rawr`, TAR, CAB, ISO, DEB, LHA and CPIO, files squeezed with gz, xz, bz2 or zst, split archives,
self-extracting ones, and RAR, 7z and ZIP files with a password you give it.

## Does an AI need it?

For a small ZIP, no. These were measured against ordinary commands on the same PC:

| Job | Ordinary commands | BloodRawr |
| --- | --- | --- |
| See what's in a ZIP of 7,957 files and folders | 563,197 characters to read | 1,058 |
| Find one line, three archives deep | 6 commands, 19 MB unpacked to disk | 1 call, nothing on disk |
| Search a 1.1 GB file in a 7z | 3.4 seconds | 4.8 seconds |

So it's not always faster. It's less for the AI to read, fewer steps, and it says so when part of an archive couldn't
be searched.

## Set it up

**Claude's desktop app on Windows:** download
[BloodRawr-MCP.mcpb](https://github.com/Ennyw/bloodrawr/raw/main/download/BloodRawr-MCP.mcpb) (0.9 MB) and open it with Claude.

**Anything else that speaks MCP:** an `.mcpb` is a ZIP, so unzip it and point your app at the program in `server`.

```sh
claude mcp add bloodrawr -- /path/to/bloodrawr-mcp
```

```json
{ "mcpServers": { "bloodrawr": { "command": "C:\\path\\to\\bloodrawr-mcp.exe" } } }
```

It needs 64-bit Windows, or 64-bit Linux from 2022 or later. There's no Mac version. It isn't signed.

It works without an AI too:

```sh
bloodrawr-mcp peek backup.rar
bloodrawr-mcp find ~/Downloads "order 9917" "*.log"
bloodrawr-mcp make ~/games/mods
```

## Worth knowing

- It opens any archive your account can read, and your AI app sees whatever it reads out of one.
- ISOs that are only UDF, such as the ones Windows comes on, look nearly empty to it.
- It can't open a locked RAR or 7z that's inside another archive, installers made with NSIS or Inno Setup, or ARJ.
- An archive inside another one has to be under 256 MB.
- Searching a Word or Excel file looks through its raw XML, so it can miss words that Office has split up.

## Build it

```sh
blood test
blood build rawrmcp.main --opt z --lto full -o bloodrawr-mcp
```

Reading archives is [libarchive](https://libarchive.org) and [Zstandard](https://github.com/facebook/zstd), in C. The
tools and the server are Blood, with Blood's own MCP package.
