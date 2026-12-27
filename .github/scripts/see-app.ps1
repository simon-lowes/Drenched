# Opens an app on Windows as a person would, waits until its window shows the interface, and keeps two
# pictures: the window alone (PICTURE.png), and the whole screen (PICTURE-screen.png).
#
#     powershell -File see-app.ps1 -App EXE -Picture PNG [-Patience SECONDS]
param ([Parameter(Mandatory)] [string] $App, [Parameter(Mandatory)] [string] $Picture, [int] $Patience = 90)
$ErrorActionPreference = 'Stop'

Add-Type -AssemblyName System.Drawing, System.Windows.Forms
Add-Type -Namespace See -Name Window -MemberDefinition @'
[DllImport ("user32.dll")] public static extern bool GetWindowRect (System.IntPtr window, [Out] int[] edges);
[DllImport ("user32.dll")] public static extern bool PrintWindow (System.IntPtr window, System.IntPtr canvas, uint how);
'@

$Picture = [IO.Path]::GetFullPath($Picture)
New-Item -ItemType Directory -Force (Split-Path $Picture) | Out-Null

function New-Canvas ([int] $width, [int] $height)
{
    New-Object System.Drawing.Bitmap $width, $height, ([System.Drawing.Imaging.PixelFormat]::Format24bppRgb)
}

function Save-Window ([IntPtr] $window)
{
    $edges = New-Object int[] 4
    [void] [See.Window]::GetWindowRect($window, $edges)
    $bitmap = New-Canvas ([Math]::Max(1, $edges[2] - $edges[0])) ([Math]::Max(1, $edges[3] - $edges[1]))
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $canvas = $graphics.GetHdc()
    [void] [See.Window]::PrintWindow($window, $canvas, 2) # 2: with what the web view draws in it
    $graphics.ReleaseHdc($canvas)
    $bitmap.Save($Picture, [System.Drawing.Imaging.ImageFormat]::Png)
    $graphics.Dispose()
    $bitmap.Dispose()
}

function Save-Screen
{
    $all = [System.Windows.Forms.SystemInformation]::VirtualScreen
    $bitmap = New-Canvas $all.Width $all.Height
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $graphics.CopyFromScreen($all.Left, $all.Top, 0, 0, $bitmap.Size)
    $bitmap.Save(($Picture -replace '\.png$', '-screen.png'), [System.Drawing.Imaging.ImageFormat]::Png)
    $graphics.Dispose()
    $bitmap.Dispose()
}

$process = Start-Process $App -PassThru
$name = $process.ProcessName
$began = Get-Date
$seen = "It hasn't started."
$found = $false

while (-not $found -and ((Get-Date) - $began).TotalSeconds -lt $Patience)
{
    Start-Sleep -Seconds 2
    $process.Refresh()

    if ($process.HasExited) { $seen = "It closed by itself, with $($process.ExitCode)."; break }
    if ($process.MainWindowHandle -eq [IntPtr]::Zero) { $seen = 'It has no window.'; continue }

    Save-Window $process.MainWindowHandle
    $seen = (& python "$PSScriptRoot\check-window.py" $Picture) -join ' '
    $found = $LASTEXITCODE -eq 0
}

try { Save-Screen } catch { Write-Host "No picture of the screen: $_" }

if (-not $process.HasExited)
{
    [void] $process.CloseMainWindow()
    if (-not $process.WaitForExit(10000)) { $process.Kill() }
}

if ($found) { Write-Host ("{0} after {1:n0} s: {2}" -f $name, ((Get-Date) - $began).TotalSeconds, $seen); exit 0 }

Write-Host "$name didn't show its interface in $Patience s. $seen"
exit 1
