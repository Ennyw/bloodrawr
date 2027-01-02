# Asks the AI one to read a file out of a locked RAR, the way an AI app would.
param([string]$Server)
$info = New-Object Diagnostics.ProcessStartInfo $Server
$info.RedirectStandardInput = $true; $info.RedirectStandardOutput = $true; $info.UseShellExecute = $false
$p = [Diagnostics.Process]::Start($info)
function Ask($id, $method, $params) {
  $p.StandardInput.WriteLine((@{ jsonrpc = '2.0'; id = $id; method = $method; params = $params } | ConvertTo-Json -Compress -Depth 9)); $p.StandardInput.Flush()
  $p.StandardOutput.ReadLine()
}
$null = Ask 0 'initialize' @{ protocolVersion = '2025-06-18'; capabilities = @{}; clientInfo = @{ name = 'ci'; version = '1' } }
$p.StandardInput.WriteLine('{"jsonrpc":"2.0","method":"notifications/initialized"}')
$rar = (Resolve-Path mcp/pack/locked.rar).Path
$right = Ask 1 'tools/call' @{ name = 'read'; arguments = @{ archive = $rar; file = 'day/a.txt'; password = 'rawr' } }
$wrong = Ask 2 'tools/call' @{ name = 'read'; arguments = @{ archive = $rar; file = 'day/a.txt'; password = 'roar' } }
# And it makes one, with a name that isn't plain English in it, beside what went in.
$mods = "$env:RUNNER_TEMP\ai\m$([char]0xf6)ds"; New-Item -ItemType Directory "$mods\in" -Force | Out-Null; 'hello from a mod' > "$mods\in\readme.txt"
$made = Ask 3 'tools/call' @{ name = 'make'; arguments = @{ paths = @("$env:RUNNER_TEMP\ai\m$([char]0xf6)ds"); password = 'shh' } }
$back = Ask 4 'tools/call' @{ name = 'find'; arguments = @{ path = "$env:RUNNER_TEMP\ai"; text = 'from a mod'; password = 'shh' } }
$p.StandardInput.Close()
$made; $back
if ($made -notmatch 'Made ' -or -not (Get-ChildItem "$env:RUNNER_TEMP\ai" -Filter *.rawr)) { throw "it didn't make one" }
if ($back -notmatch 'readme.txt') { throw "it couldn't look in the one it made" }
$right; $wrong
if ($right -notmatch 'secret plans') { throw "it couldn't read the locked RAR" }
if ($wrong -match 'secret plans' -or $wrong -notmatch 'wrong') { throw "it took a wrong password" }
