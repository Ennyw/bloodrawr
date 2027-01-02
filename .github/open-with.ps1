# Opens an archive the way Explorer's "Open with" does, gets past the trial popup like a person would, and reads the window.
param([string]$Archive, [string]$Expect)
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes, System.Windows.Forms
Add-Type @'
using System; using System.Runtime.InteropServices;
public class Mouse {
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void mouse_event(uint f, uint x, uint y, uint d, IntPtr e);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr w);
  public static void Click(int x, int y) { SetCursorPos(x, y); System.Threading.Thread.Sleep(150); mouse_event(2,0,0,0,IntPtr.Zero); System.Threading.Thread.Sleep(60); mouse_event(4,0,0,0,IntPtr.Zero); }
}
'@
$p = Start-Process ./BloodRawr.exe -PassThru -ArgumentList "`"$Archive`""
function Names { 
  $w = [Windows.Automation.AutomationElement]::RootElement.FindFirst('Children', (New-Object Windows.Automation.PropertyCondition ([Windows.Automation.AutomationElement]::ProcessIdProperty), $p.Id))
  if (-not $w) { return @() }
  $w.FindAll('Descendants', [Windows.Automation.Condition]::TrueCondition)
}
Start-Sleep 5
$p.Refresh(); [void][Mouse]::SetForegroundWindow($p.MainWindowHandle)
"behind the popup: " + ((Names | ForEach-Object { $_.Current.Name } | Where-Object { $_ }) -join ' | ')
$b = Names | Where-Object { $_.Current.Name -eq 'Keep not paying' } | Select-Object -First 1
if ($b) { $r = $b.Current.BoundingRectangle; [Mouse]::Click([int]($r.X + $r.Width / 2), [int]($r.Y + $r.Height / 2)) } else { "no popup to close" }
Start-Sleep 3
$all = (Names | ForEach-Object { $_.Current.Name } | Where-Object { $_ }) -join ' | '
"after it: $all"
Stop-Process $p -ErrorAction SilentlyContinue
if ($all -notlike "*$Expect*") { throw "opening $Archive didn't show $Expect" }
