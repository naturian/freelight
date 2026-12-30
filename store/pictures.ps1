# Takes the pictures of the effects for the page in the Store, on a screen of its own (GitHub Actions).
param([string]$Exe = 'Freelight.exe', [string]$Out = 'store-pictures')
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force $Out | Out-Null
$Out = (Resolve-Path $Out).Path
$Exe = (Resolve-Path $Exe).Path
Add-Type -AssemblyName System.Drawing, System.Windows.Forms
Add-Type -Namespace Win -Name Api -MemberDefinition @'
[DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
[DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
[DllImport("user32.dll")] public static extern void mouse_event(uint f, int x, int y, uint d, UIntPtr e);
'@
[void][Win.Api]::SetProcessDPIAware()
if (Get-Command Set-DisplayResolution -ErrorAction SilentlyContinue) { Set-DisplayResolution -Width 1920 -Height 1080 -Force }
Start-Sleep -Seconds 1
$screen = [Windows.Forms.Screen]::PrimaryScreen.Bounds
Write-Host "screen: $($screen.Width) x $($screen.Height)"

$edge = "${env:ProgramFiles(x86)}\Microsoft\Edge\Application\msedge.exe"
$slide = ([uri](Resolve-Path "$PSScriptRoot\slide.html").Path).AbsoluteUri
# The first start shows the settings window. Not in the pictures, so that is done before.
Start-Process $Exe -ArgumentList '--background'
Start-Sleep -Seconds 3
Start-Process $Exe -ArgumentList '--quit' -Wait

# Where the pointer is, as a part of the screen.
$at = @{ spotlight = 0.43, 0.42; squarelight = 0.43, 0.42; magnifier = 0.695, 0.345; laser = 0.35, 0.545 }
foreach ($lang in 'en', 'de') {
  $user = Join-Path ([IO.Path]::GetTempPath()) "slide-$lang"
  $browser = Start-Process $edge -PassThru -ArgumentList "--user-data-dir=`"$user`"", '--no-first-run', '--kiosk', "$slide#$lang", '--edge-kiosk-type=fullscreen'
  Start-Sleep -Seconds 6
  foreach ($effect in 'spotlight', 'squarelight', 'magnifier', 'laser') {
    [void][Win.Api]::SetCursorPos($screen.Width * $at[$effect][0], $screen.Height * $at[$effect][1])
    $app = Start-Process $Exe -PassThru -ArgumentList '--background', "--demo=$effect"
    Start-Sleep -Milliseconds 2500
    [Win.Api]::mouse_event(1, 1, 0, 0, [UIntPtr]::Zero)  # a small motion
    Start-Sleep -Milliseconds 700
    $picture = New-Object Drawing.Bitmap $screen.Width, $screen.Height
    $g = [Drawing.Graphics]::FromImage($picture)
    $g.CopyFromScreen(0, 0, 0, 0, $picture.Size)
    $picture.Save("$Out\$effect.$lang.png")
    $g.Dispose(); $picture.Dispose()
    Start-Process $Exe -ArgumentList '--quit' -Wait
    if (!$app.WaitForExit(5000)) { Stop-Process -Id $app.Id -Force }
  }
  Get-Process msedge -ErrorAction SilentlyContinue | Where-Object { $_.StartTime -ge $browser.StartTime } | Stop-Process -Force -ErrorAction SilentlyContinue
}
