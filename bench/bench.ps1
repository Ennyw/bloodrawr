<#
Races BloodRawr against WinRAR and 7-Zip on a folder of yours, on Windows.

    powershell -ExecutionPolicy Bypass -File bench.ps1 "C:\Games\Some Game"

It uses whichever of them you have. Each makes one archive in a new folder inside your temporary folder, or inside -To, and it's deleted once it's been
measured. Your own files are only read. It needs about as much free space as the folder takes up.
#>
param(
  [Parameter(Mandatory)][string]$Folder,
  [string]$BloodRawr = "$PSScriptRoot\BloodRawr.exe",
  [string]$To = $env:TEMP,
  # Leaves out 7-Zip's normal setting, which takes far longer than the rest.
  [switch]$Quick
)
$ErrorActionPreference = 'Stop'
$Folder = (Resolve-Path -LiteralPath $Folder).ProviderPath.TrimEnd('\')
if (-not (Test-Path -LiteralPath $BloodRawr)) { throw "Put BloodRawr.exe beside this script, or say where it is with -BloodRawr" }
$BloodRawr = (Resolve-Path -LiteralPath $BloodRawr).ProviderPath
function Have($paths) { foreach ($p in $paths) { if ($p -and (Test-Path -LiteralPath $p)) { return $p } } }
$rar = Have @("$env:ProgramFiles\WinRAR\Rar.exe", "${env:ProgramFiles(x86)}\WinRAR\Rar.exe")
$seven = Have @("$env:ProgramFiles\7-Zip\7z.exe", "${env:ProgramFiles(x86)}\7-Zip\7z.exe")
$files = Get-ChildItem -LiteralPath $Folder -Recurse -File -Force
$size = ($files | Measure-Object Length -Sum).Sum
if (-not $size) { throw "There's nothing in there" }
$room = (New-Object IO.DriveInfo ([IO.Path]::GetPathRoot((Resolve-Path -LiteralPath $To).ProviderPath))).AvailableFreeSpace
if ($room -lt $size * 1.1) { throw "It needs $([math]::Ceiling($size * 1.1 / 1GB)) GB free where -To is, and there's $([math]::Floor($room / 1GB))" }
$dir = (New-Item -ItemType Directory (Join-Path $To "rawr-bench-$([guid]::NewGuid())")).FullName

function Start-Tool($exe, $arguments, $told) {
  $i = New-Object Diagnostics.ProcessStartInfo
  $i.FileName = $exe; $i.Arguments = $arguments; $i.UseShellExecute = $false; $i.CreateNoWindow = $true
  $i.RedirectStandardInput = $true; $i.RedirectStandardOutput = $true
  $p = [Diagnostics.Process]::Start($i)
  if ($told) { $b = [Text.Encoding]::UTF8.GetBytes($told); $p.StandardInput.BaseStream.Write($b, 0, $b.Length); $p.StandardInput.BaseStream.Flush() }
  $p.StandardInput.Close()
  [void]$p.StandardOutput.ReadToEnd()
  $p.WaitForExit()
  $p.ExitCode
}
$rows = @()
function Race($name, $file, $exe, $arguments, $told) {
  Write-Host "$name..." -NoNewline
  $t = [Diagnostics.Stopwatch]::StartNew()
  $code = Start-Tool $exe $arguments $told
  $t.Stop()
  # RAR and 7-Zip carry on past a file that's in use, and say 1 or 6 at the end.
  if (-not (Test-Path -LiteralPath $file) -or ($code -notin 0, 1, 6) -or ($told -and $code)) { Write-Host " didn't finish, and said $code"; return }
  $n = (Get-Item -LiteralPath $file).Length
  Write-Host " $([math]::Round($t.Elapsed.TotalSeconds, 1)) s"
  $script:rows += [pscustomobject]@{ What = $name; Seconds = [math]::Round($t.Elapsed.TotalSeconds, 1); MB = [math]::Round($n / 1e6, 1); 'Of the original' = "$([math]::Round(100 * $n / $size, 1))%" }
  Remove-Item -LiteralPath $file
}
try {
  Write-Host "$($files.Count) files, $([math]::Round($size / 1e6)) MB, on $env:NUMBER_OF_PROCESSORS threads"
  # Reading it all once first, so whoever goes first isn't the only one waiting for the disk.
  Write-Host 'Warming up...'
  $b = New-Object byte[] 4194304
  foreach ($f in $files) { try { $s = [IO.File]::Open($f.FullName, 'Open', 'Read', 'ReadWrite'); while ($s.Read($b, 0, $b.Length)) {}; $s.Close() } catch {} }
  $n = [char]0
  Race '.rawr, with 5% for repairs' "$dir\a.rawr" $BloodRawr '--engine' "make$n$n$dir\a.rawr$n$n$Folder$n"
  if ($rar) {
    Race 'RAR, with 5% for repairs' "$dir\a.rar" $rar "a -idq -r -ep1 -rr5p `"$dir\a.rar`" `"$Folder`""
    Race 'RAR, without' "$dir\b.rar" $rar "a -idq -r -ep1 `"$dir\b.rar`" `"$Folder`""
  } else { Write-Host "No WinRAR here" }
  if ($seven) {
    Race '7z, fast' "$dir\a.7z" $seven "a -bso0 -bsp0 -mx3 `"$dir\a.7z`" `"$Folder`""
    if (-not $Quick) { Race '7z, normal' "$dir\b.7z" $seven "a -bso0 -bsp0 -mx5 `"$dir\b.7z`" `"$Folder`"" }
  } else { Write-Host "No 7-Zip here" }
  $rows | Format-Table -AutoSize
} finally { Remove-Item -LiteralPath $dir -Recurse -Force }
