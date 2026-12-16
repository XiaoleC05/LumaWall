Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System; using System.Runtime.InteropServices; public class FullscreenTestNative { [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h); }
'@
$duration = if ($args.Count -gt 0) { [int]$args[0] } else { 4200 }
$form = New-Object System.Windows.Forms.Form
$form.FormBorderStyle = 'None'
$form.StartPosition = 'Manual'
$form.Bounds = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
$form.TopMost = $true
$form.ShowInTaskbar = $false
$form.BackColor = [System.Drawing.Color]::FromArgb(6, 10, 9)
$label = New-Object System.Windows.Forms.Label
$label.Text = 'LumaWall fullscreen pause test'
$label.ForeColor = [System.Drawing.Color]::FromArgb(90, 120, 110)
$label.Dock = 'Fill'
$label.TextAlign = 'MiddleCenter'
$label.Font = New-Object System.Drawing.Font('Segoe UI', 22)
$form.Controls.Add($label)
$timer = New-Object System.Windows.Forms.Timer
$timer.Interval = $duration
$timer.Add_Tick({ $timer.Stop(); $form.Close() })
$form.Add_Shown({ [FullscreenTestNative]::SetForegroundWindow($form.Handle) | Out-Null; $form.Activate(); $timer.Start() })
[System.Windows.Forms.Application]::Run($form)
