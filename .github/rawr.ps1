# Makes a `.rawr` the way the right-click menu does, and opens it with other people's programs.
$ErrorActionPreference = 'Stop'
$dir = "$env:RUNNER_TEMP\rawr"
New-Item -ItemType Directory "$dir\Trip\day one" -Force | Out-Null
1..200 | ForEach-Object { "line $_ of plans" } > "$dir\Trip\plans.txt"
"odd" > "$dir\Trip\day one\n$([char]0xe4)me $([char]0x661f).txt"
Copy-Item "$env:WINDIR\System32\notepad.exe", "$env:WINDIR\explorer.exe" "$dir\Trip"
# A name too long for most of Windows.
$deep = "$dir\Trip"; 1..6 | ForEach-Object { $deep = "$deep\a folder with quite a long name, number $_, to get past the old limit" }
[void][IO.Directory]::CreateDirectory("\\?\$deep"); [IO.File]::WriteAllText("\\?\$deep\deep.txt", 'down here')
function Same($to) {
  foreach ($f in [IO.Directory]::GetFiles("\\?\$dir\Trip", '*', 'AllDirectories')) {
    $g = $f.Replace("$dir\Trip", "$to\Trip")
    if (-not [IO.File]::Exists($g)) { throw "$g is missing" }
    if ([Convert]::ToBase64String([IO.File]::ReadAllBytes($f)) -ne [Convert]::ToBase64String([IO.File]::ReadAllBytes($g))) { throw "$g is different" }
  }
}
function Job($flag, $file) { $p = Start-Process ./BloodRawr.exe -PassThru -ArgumentList $flag, "`"$file`""; if (-not $p.WaitForExit(60000)) { Stop-Process $p; throw "$flag didn't finish" } }
Job '--rawr' "$dir\Trip"
Get-Item "$dir\Trip.rawr" | Format-Table Name, Length
Job '--unzip' "$dir\Trip.rawr"; Same "$dir\Trip (2)"; "BloodRawr opens it"
Copy-Item "$dir\Trip.rawr" "$dir\Trip.7z"
& "C:\Program Files\7-Zip\7z.exe" t "$dir\Trip.7z"; if ($LASTEXITCODE) { throw "7-Zip doesn't like it" }
& "C:\Program Files\7-Zip\7z.exe" x "$dir\Trip.7z" "-o$dir\seven" | Out-Null; Same "$dir\seven"; "7-Zip opens it"
# The part of Windows 11 that opens 7z files in Explorer is the same one behind tar.
New-Item -ItemType Directory "$dir\win" | Out-Null
& "$env:WINDIR\System32\tar.exe" --version; & "$env:WINDIR\System32\tar.exe" -xf "$dir\Trip.7z" -C "$dir\win" 2>&1 | ForEach-Object { "$_".Substring([Math]::Max(0, "$_".Length - 150)) }; "Windows' own: exit $LASTEXITCODE, $(@(Get-ChildItem "$dir\win" -Recurse -File).Count) files"
# WinRAR too, when it can be had. It's only to look, so nothing depends on it.
try {
  curl.exe -fsSL -o "$dir\winrar.exe" https://www.rarlab.com/rar/winrar-x64-713.exe; if ($LASTEXITCODE) { throw "can't fetch it" }
  Start-Process "$dir\winrar.exe" /S -Wait
  New-Item -ItemType Directory "$dir\rar" | Out-Null
  $p = Start-Process "C:\Program Files\WinRAR\WinRAR.exe" -PassThru -ArgumentList 'x', '-ibck', '-y', "`"$dir\Trip.7z`"", "`"$dir\rar\\`""
  if (-not $p.WaitForExit(60000)) { Stop-Process $p; throw 'it got stuck' }
  Same "$dir\rar"; "WinRAR opens it, exit $($p.ExitCode)"
} catch { "WinRAR: $_" }
$global:LASTEXITCODE = 0
