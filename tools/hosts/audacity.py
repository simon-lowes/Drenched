"""Opens Audacity with a short sound, as a person would, and tries Drenched in it.
Run by .github/workflows/hosts.yml on a Mac and on Windows, where both are installed.

Each step leaves a picture of the screen in the folder given. Audacity is driven by its own
scripting pipe, which has to be switched on in its settings after it has once been started."""

import json
import os
import pathlib
import re
import subprocess
import sys
import time

import numpy as np

MAC = sys.platform == "darwin"
OUT = pathlib.Path (sys.argv[1]).resolve()
SETTINGS = (pathlib.Path.home() / "Library/Application Support" if MAC else pathlib.Path (os.environ["APPDATA"])) / "audacity" / "audacity.cfg"
EDITOR = "/Applications/Audacity.app/Contents/MacOS/Audacity" if MAC else os.environ["EDITOR"]


def shot (name):
    path = OUT / f"{time.strftime ('%H%M%S')}-{name}.png"
    if MAC:
        subprocess.run (["screencapture", "-x", str (path)], check=False)
    else:
        from PIL import ImageGrab
        ImageGrab.grab (all_screens=True).save (path)
    print (path.name, "windows:", windows(), flush=True)


def windows():
    """The titles of the windows on the screen."""
    if MAC:
        script = 'tell application "System Events" to get {name of (processes whose visible is true), name of windows of (processes whose visible is true)}'
        ran = subprocess.run (["osascript", "-e", script], capture_output=True, text=True, timeout=60)
        return (ran.stdout or ran.stderr).strip()
    from pywinauto import Desktop
    return [w.window_text() for w in Desktop (backend="win32").windows() if w.is_visible() and w.window_text()]


class Pipe:
    """Audacity's scripting pipe."""

    def __init__ (self, seconds=60):
        to, back = ((f"/tmp/audacity_script_pipe.to.{os.getuid()}", f"/tmp/audacity_script_pipe.from.{os.getuid()}") if MAC
                    else (r"\\.\pipe\ToSrvPipe", r"\\.\pipe\FromSrvPipe"))
        for _ in range (seconds):
            if os.path.exists (to):
                break
            time.sleep (1)
        self.to, self.back = open (to, "w", encoding="utf-8"), open (back, encoding="utf-8")

    def __call__ (self, command):
        self.to.write (command + ("\n" if MAC else "\r\n\0"))
        self.to.flush()
        lines = []
        while True:
            line = self.back.readline()
            if line in ("\n", "") and lines:
                break
            lines.append (line)
        answer = "".join (lines)
        print (">", command, "<", answer[:300].strip(), flush=True)
        return answer


def start (*files):
    return subprocess.Popen ([EDITOR, *map (str, files)])


def stop (process):
    process.terminate()
    try:
        process.wait (20)
    except subprocess.TimeoutExpired:
        process.kill()


def tone (path, rate=48000):
    """A second of clicks and a note, then silence for the reverb to ring in."""
    import wave
    t = np.arange (4 * rate) / rate
    sound = 0.4 * np.sin (2 * np.pi * 440 * t) * (t < 0.5) * np.minimum (1, np.minimum (t, np.abs (0.5 - t)) * 100)
    with wave.open (str (path), "wb") as file:
        file.setnchannels (2)
        file.setsampwidth (2)
        file.setframerate (rate)
        file.writeframes ((np.repeat (sound[:, None], 2, axis=1) * 32767).astype ("<i2").tobytes())


OUT.mkdir (parents=True, exist_ok=True)
sound = OUT / "note.wav"
tone (sound)

# The first start writes the settings, with the scripting pipe known but off.
SETTINGS.parent.mkdir (parents=True, exist_ok=True)
SETTINGS.write_text ("[GUI]\nShowSplashScreen=0\n[Update]\nDefaultUpdatesChecking=0\nUpdateNoticeShown=1\n", encoding="utf-8")
first = start()
for i in range (6):
    time.sleep (15)
    shot (f"first-start-{i}")
stop (first)
text = SETTINGS.read_text (encoding="utf-8")
print (text)
SETTINGS.write_text (re.sub (r"(?m)^mod-script-pipe=0$", "mod-script-pipe=1", text), encoding="utf-8")

second = start (sound)
try:
    time.sleep (20)
    shot ("with-the-sound")
    pipe = Pipe()
    commands = pipe ("GetInfo: Type=Commands Format=JSON")
    (OUT / "commands.json").write_text (commands, encoding="utf-8")
    ours = [c for c in json.loads (commands[:commands.rindex ("]") + 1]) if "renched" in json.dumps (c)]
    print ("Drenched's commands:", json.dumps (ours, indent=1)[:4000])
    shot ("after-the-list")
finally:
    stop (second)
    (OUT / "audacity.cfg").write_text (SETTINGS.read_text (encoding="utf-8"), encoding="utf-8")
