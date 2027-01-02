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
$p.StandardInput.Close()
$right; $wrong
if ($right -notmatch 'secret plans') { throw "it couldn't read the locked RAR" }
if ($wrong -match 'secret plans' -or $wrong -notmatch 'wrong') { throw "it took a wrong password" }
