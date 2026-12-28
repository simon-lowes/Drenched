# Opens an app on Windows as a person would, waits until its window shows the interface, checks that the
# whole of it is on the screen, and keeps two pictures: the window alone (PICTURE.png), and the screen
# (PICTURE-screen.png). With -Keys it then presses those, as SendKeys writes them, which must open one of
# the interface's own windows, and if they don't, clicks into the interface and presses them again. It says
# which of the two worked and what had the keyboard, and keeps a third picture (PICTURE-keys.png); nothing
# checks that yet.
#
#     powershell -File see-app.ps1 -App EXE -Picture PNG [-Keys KEYS] [-Patience SECONDS]
param ([Parameter(Mandatory)] [string] $App, [Parameter(Mandatory)] [string] $Picture, [string] $Keys, [int] $Patience = 90)
$ErrorActionPreference = 'Stop'

Add-Type -AssemblyName System.Drawing, System.Windows.Forms
Add-Type -Namespace See -Name Window -MemberDefinition @'
[DllImport ("user32.dll")] public static extern bool GetWindowRect (System.IntPtr window, [Out] int[] edges);
[DllImport ("user32.dll")] public static extern bool PrintWindow (System.IntPtr window, System.IntPtr canvas, uint how);
[DllImport ("user32.dll")] public static extern bool GetGUIThreadInfo (uint thread, [In, Out] long[] info);
[DllImport ("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetClassName (System.IntPtr window, System.Text.StringBuilder name, int most);
[DllImport ("user32.dll")] public static extern uint GetWindowThreadProcessId (System.IntPtr window, out uint process);
[DllImport ("user32.dll")] public static extern void mouse_event (uint what, uint x, uint y, uint data, System.UIntPtr extra);
'@

$Picture = [IO.Path]::GetFullPath($Picture)
New-Item -ItemType Directory -Force (Split-Path $Picture) | Out-Null

function New-Canvas ([int] $width, [int] $height)
{
    New-Object System.Drawing.Bitmap $width, $height, ([System.Drawing.Imaging.PixelFormat]::Format24bppRgb)
}

function Get-Place ([IntPtr] $window)
{
    $edges = New-Object int[] 4
    [void] [See.Window]::GetWindowRect($window, $edges)
    [System.Drawing.Rectangle]::FromLTRB($edges[0], $edges[1], $edges[2], $edges[3])
}

function Save-Window ([IntPtr] $window, [string] $file = $Picture)
{
    $place = Get-Place $window
    $bitmap = New-Canvas ([Math]::Max(1, $place.Width)) ([Math]::Max(1, $place.Height))
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $canvas = $graphics.GetHdc()
    [void] [See.Window]::PrintWindow($window, $canvas, 2) # 2: with what the web view draws in it
    $graphics.ReleaseHdc($canvas)
    $bitmap.Save($file, [System.Drawing.Imaging.ImageFormat]::Png)
    $graphics.Dispose()
    $bitmap.Dispose()
}

# What is typed goes to this window: its kind, and the program it belongs to.
function Get-KeyboardOwner
{
    $info = New-Object long[] 9
    $info[0] = 72 # its size on a 64-bit system; the third of its numbers is the window with the keyboard
    if (-not [See.Window]::GetGUIThreadInfo(0, $info)) { return 'nothing' }

    $window = [IntPtr] $info[2]
    $kind = New-Object System.Text.StringBuilder 256
    $owner = [uint32] 0
    [void] [See.Window]::GetClassName($window, $kind, $kind.Capacity)
    [void] [See.Window]::GetWindowThreadProcessId($window, [ref] $owner)
    '{0} of {1}' -f $kind, (Get-Process -Id $owner).ProcessName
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
$found = $whole = $false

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

if ($found)
{
    $place = Get-Place $process.MainWindowHandle
    $room = [System.Windows.Forms.Screen]::FromHandle($process.MainWindowHandle).WorkingArea
    $whole = $room.Contains($place)
}

try { Save-Screen } catch { Write-Host "No picture of the screen: $_" }

if ($found -and $Keys)
{
    try
    {
        $after = $Picture -replace '\.png$', '-keys.png'
        $before = "$env:TEMP\before-keys.png"
        Write-Host "At first the keyboard is with $(Get-KeyboardOwner)."

        foreach ($first in 'its window put in front', 'a click into it')
        {
            if ($first -like '*click*')
            {
                [System.Windows.Forms.Cursor]::Position = New-Object System.Drawing.Point ($place.Left + $place.Width / 2), ($place.Top + $place.Height / 2)
                foreach ($press in 2, 4) { [See.Window]::mouse_event($press, 0, 0, 0, [UIntPtr]::Zero) }
            }
            elseif (-not (New-Object -ComObject WScript.Shell).AppActivate($process.Id)) { Write-Host "Windows doesn't put its window in front." }

            Start-Sleep -Seconds 1
            Save-Window $process.MainWindowHandle $before
            $has = Get-KeyboardOwner
            [System.Windows.Forms.SendKeys]::SendWait($Keys)

            for ($i = 0; $i -lt 8; $i++)
            {
                Start-Sleep -Seconds 2
                Save-Window $process.MainWindowHandle $after
                $came = (& python "$PSScriptRoot\check-window.py" $after $before) -join ' '
                if ($LASTEXITCODE -eq 0) { break }
            }

            Write-Host "$Keys after ${first}, the keyboard with ${has}: $came."
            if ($LASTEXITCODE -eq 0) { break }
        }
    }
    catch { Write-Host "No picture of what $Keys does: $_" }
}

if (-not $process.HasExited)
{
    [void] $process.CloseMainWindow()
    if (-not $process.WaitForExit(10000)) { $process.Kill() }
}

if (-not $found) { Write-Host "$name didn't show its interface in $Patience s. $seen"; exit 1 }

Write-Host ("{0} after {1:n0} s: {2}" -f $name, ((Get-Date) - $began).TotalSeconds, $seen)
if ($whole) { exit 0 }

Write-Host "Its window reaches beyond the screen: it is at $place, and windows have $room."
exit 1
