#!/usr/bin/env bash
# Opens an app on a Mac as a person would, waits until its window shows the interface, checks that the
# whole of it is on the screen and that macOS asks nothing about the app yet, and keeps two pictures: the
# window alone (PICTURE.png), and the screen (PICTURE-screen.png). Where the Mac lets a program press keys,
# there is a third, which nothing checks: the window once Command and comma were pressed, which opens its
# audio settings (PICTURE-keys.png). The icon is compared with its drawings too (PICTURE-icon.png).
#
#     see-app.sh APP PICTURE.png [SECONDS]
set -euo pipefail

app=$1 picture=$2 patience=${3:-90}
here=$(cd "$(dirname "$0")" && pwd)
name=$(basename "$app" .app)
tools=$(mktemp -d)
mkdir -p "$(dirname "$picture")"
for tool in check-icon find-window press-comma; do swiftc -O -o "$tools/$tool" "$here/$tool.swift"; done

icon=right
"$tools/check-icon" "$app" "${picture%.png}-icon.png" "$here"/../../packaging/icon/mac{,-small}.png || icon=wrong

open -n "$app"
began=$SECONDS
seen="It hasn't started."

while (( SECONDS - began < patience )); do
    sleep 2
    process=$(pgrep -nx "$name" || true)
    [ -n "$process" ] || { seen="It isn't running."; continue; }
    window=$("$tools/find-window" "$process" | head -1)
    [ -n "$window" ] || { seen="It has no window."; continue; }
    screencapture -x -o -l"${window%% *}" "$picture" || { seen="Its window can't be photographed."; continue; }

    if seen=$(python3 "$here/check-window.py" "$picture"); then
        echo "$name after $(( SECONDS - began )) s: $seen"
        screencapture -x "${picture%.png}-screen.png" || true
        around=$("$tools/find-window" | sort -u)

        if "$tools/press-comma" "$process"; then
            sleep 3
            screencapture -x -o -l"${window%% *}" "${picture%.png}-keys.png" || true
        fi

        kill "$process"
        echo "On the screen: ${around//$'\n'/, }"

        if [ "${window##* }" != whole ]; then
            echo "Its window reaches beyond the screen, or lies under the menu bar or the Dock."
            exit 1
        fi

        # Such as the microphone question, which is for when the input is switched on.
        if grep -qx UserNotificationCenter <<< "$around"; then
            echo "macOS asks something as the app starts: see the picture of the screen."
            exit 1
        fi

        [ "$icon" = right ] || exit 1
        exit 0
    fi
done

echo "$name didn't show its interface in $patience s. $seen"
screencapture -x "${picture%.png}-screen.png" || true
around=$("$tools/find-window" | sort -u)
echo "On the screen: ${around//$'\n'/, }"
find ~/Library/Logs/DiagnosticReports -name "$name*" -exec head -c 6000 {} \; 2>/dev/null || true
exit 1
