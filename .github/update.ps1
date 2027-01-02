# Takes the release before the newest, presses its update arrow like a person would, and checks it turns into the newest.
param([string]$From, [string]$To)
$root = "https://github.com/Ennyw/bloodrawr/releases/download"
New-Item -ItemType Directory up | Out-Null; Set-Location up
curl.exe -fsSL -o BloodRawr.exe "$root/$From/BloodRawr.exe"; curl.exe -fsSL -o ../want.exe "$root/$To/BloodRawr.exe"
$want = (Get-FileHash ../want.exe).Hash
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes, System.Windows.Forms, System.Drawing
Add-Type @'
using System; using System.Runtime.InteropServices;
public class Mouse {
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void mouse_event(uint f, uint x, uint y, uint d, IntPtr e);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr w);
  public static void Click(int x, int y) { SetCursorPos(x, y); System.Threading.Thread.Sleep(150); mouse_event(2,0,0,0,IntPtr.Zero); System.Threading.Thread.Sleep(60); mouse_event(4,0,0,0,IntPtr.Zero); }
}
'@
function Names {
  $all = @()
  foreach ($q in Get-Process BloodRawr -ErrorAction SilentlyContinue) {
    $w = [Windows.Automation.AutomationElement]::RootElement.FindFirst('Children', (New-Object Windows.Automation.PropertyCondition ([Windows.Automation.AutomationElement]::ProcessIdProperty), $q.Id))
    if ($w) { $all += $w.FindAll('Descendants', [Windows.Automation.Condition]::TrueCondition) | ForEach-Object { $_ } }
  }
  $all
}
function Press($name, $beside) {
  $b = Names | Where-Object { $_.Current.Name -like $name } | Select-Object -First 1
  if (-not $b) { return $false }
  $r = $b.Current.BoundingRectangle; "pressing by $($b.Current.Name) at $r" | Out-Host
  if ($beside) { [Mouse]::Click([int]($r.Right + $beside), [int]($r.Y + $r.Height / 2)) } else { [Mouse]::Click([int]($r.X + $r.Width / 2), [int]($r.Y + $r.Height / 2)) }
  $true
}
function Say($what) { "${what}: " + ((Names | ForEach-Object { $_.Current.Name } | Where-Object { $_ } | Select-Object -Unique) -join ' | ') | Out-Host }
$p = Start-Process ./BloodRawr.exe -PassThru
Start-Sleep 6; $p.Refresh(); [void][Mouse]::SetForegroundWindow($p.MainWindowHandle)
[void](Press 'Keep not paying'); Start-Sleep 2; Say 'start'
if (-not (Press 'Lights o*' 26)) { throw 'no top row' }
Start-Sleep 8; Say 'asked'
if (-not (Press 'Update')) { throw 'it did not offer an update' }
for ($i = 0; $i -lt 40 -and (Get-FileHash BloodRawr.exe -ErrorAction SilentlyContinue).Hash -ne $want; $i++) { Start-Sleep 2 }
Start-Sleep 2; Say 'fetched'; Get-ChildItem
if ((Get-FileHash BloodRawr.exe).Hash -ne $want) { throw 'it is still the old one' }
if (-not (Press 'Restart')) { throw 'no restart' }
Start-Sleep 8; Say 'restarted'
$now = Get-Process BloodRawr; "was $($p.Id), now $($now.Id)"
if ($now.Id -eq $p.Id -or -not $now) { throw 'it did not start again' }
$now | Stop-Process
