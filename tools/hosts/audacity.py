"""Opens Audacity with a short sound, as a person would, and tries Drenched in it.
Run by .github/workflows/hosts.yml on a Mac and on Windows, where both are installed.

Each step leaves a picture of the screen in the folder given. Audacity is driven by its own
scripting pipe, which has to be switched on in its settings after it has once been started."""

import json
import os
import pathlib
import re
import struct
import subprocess
import sys
import threading
import time
import traceback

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
        end = time.time() + seconds
        self.to, self.back = self.opened (to, "w", end), self.opened (back, "r", end)

    @staticmethod
    def opened (path, mode, end):
        # Tried until it opens: only looking whether it's there uses up a turn on Windows.
        while True:
            try:
                return open (path, mode, encoding="utf-8")
            except OSError:
                if time.time() > end:
                    raise
                time.sleep (1)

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


# What Audacity asks or shows when it is new, the ones in front first, and the button that
# says no or puts it away.
QUESTIONS = {"Audacity Project Files": "No", "App updates & usage info": "Disable UUID", "Install Audacity 4": "No thanks",
             "Automatic Crash Recovery": "Skip", "Music Import": "No", "Welcome to Audacity!": "OK"}


def tell (script):
    """AppleScript, to Audacity through System Events."""
    ran = subprocess.run (["osascript", "-e", f'tell application "System Events" to tell process "Audacity"\n{script}\nend tell'],
                          capture_output=True, text=True, timeout=60)
    return ran.returncode == 0, (ran.stdout + ran.stderr).strip()


def decline():
    """Answers what is open; the titles of what it answered."""
    answered = []
    for title, button in QUESTIONS.items():
        if MAC:
            done = tell (f'click button "{button}" of window "{title}"')[0] or tell (f'click (first button of window "{title}" whose subrole is "AXCloseButton")')[0]
        else:
            from pywinauto import Desktop
            done = False
            for window in Desktop (backend="win32").windows (title=title, visible_only=True):
                buttons = [c for c in window.descendants() if c.window_text().replace ("&", "") == button]
                buttons[0].click() if buttons else window.close()
                done = True
        if done:
            answered.append (title)
            time.sleep (1)
    return answered


def settle (seconds, name):
    """Gives Audacity time to start, saying no to what it asks."""
    end = time.time() + seconds
    while time.time() < end:
        time.sleep (3)
        if answered := decline():
            print ("answered", answered, flush=True)
    shot (name)


def menu_path (menus, word):
    """The labels from the menu bar down to the first command with that word in it."""
    path = []
    for item in menus:
        label = item.get ("label", "").replace ("&", "").split ("\t")[0]
        path = path[:item["depth"]] + [label]
        if word in label and "id" in item:
            return path
    return None


def choose (path):
    """Picks a command from the menu bar, as the mouse would."""
    print ("choosing", path, flush=True)
    if MAC:
        where = f'menu bar item "{path[0]}" of menu bar 1'
        for label in path[1:]:
            where = f'menu item "{label}" of menu 1 of {where}'
        print (tell ("set frontmost to true"), tell ("click " + where), flush=True)
    else:
        from pywinauto import Desktop
        window = next (w for w in Desktop (backend="win32").windows (visible_only=True) if w.menu_items())
        window.set_focus()
        window.menu_select ("->".join (path))


def listed (answer):
    """The JSON in one of the pipe's answers, where Audacity leaves a path's backslashes bare."""
    text = answer[answer.index ("["):answer.rindex ("]") + 1]
    return json.loads (re.sub (r'\\(?!")', r"\\\\", text))


def apply():
    """Presses Apply in Drenched's window and waits for the window to go."""
    if MAC:
        print ("Apply:", tell ('click button "Apply" of window "Drenched"'), flush=True)
    else:
        from pywinauto import Desktop
        for window in Desktop (backend="win32").windows (title="Drenched", visible_only=True):
            for button in [c for c in window.descendants() if c.window_text().replace ("&", "") == "Apply"]:
                button.click()

    for _ in range (30):
        time.sleep (1)
        if "Drenched" not in windows():
            return
    raise RuntimeError ("Drenched's window stayed open after Apply")


def escape():
    if MAC:
        print ("Escape:", tell ("key code 53"), flush=True)
    else:
        from pywinauto.keyboard import send_keys
        send_keys ("{ESC}")


def levels (path):
    """How loud the note is, and what comes after it, in dB. Reads 16-bit WAV, and AIFF, which
    is what Audacity writes on a Mac whatever the file is called."""
    data = path.read_bytes()
    order = {b"RIFF": "<", b"FORM": ">"}[data[:4]]
    parts, at = {}, 12
    while at + 8 <= len (data):
        size, = struct.unpack_from (order + "I", data, at + 4)
        parts[data[at:at + 4]] = data[at + 8:at + 8 + size]
        at += 8 + size + size % 2

    if order == "<":
        _, channels, rate, _, _, bits = struct.unpack_from ("<HHIIHH", parts[b"fmt "])
        sound = parts[b"data"]
    else:
        channels, _, bits, exponent, mantissa = struct.unpack_from (">hIhHQ", parts[b"COMM"])
        rate = round (mantissa * 2.0 ** (exponent - 16383 - 63))
        sound = parts[b"SSND"][8:]

    assert bits == 16, f"{bits} bits a sample"
    sound = np.frombuffer (sound, order + "i2").reshape (-1, channels) / 32768

    def level (start, end):
        return round (float (20 * np.log10 (1e-9 + np.sqrt (np.mean (sound[int (start * rate):int (end * rate)] ** 2)))), 1)

    return level (0.1, 0.4), level (0.6, 1.1)


def give_up():
    print ("Took too long", flush=True)
    shot ("too-long")
    os._exit (1)


OUT.mkdir (parents=True, exist_ok=True)
sound = OUT / "note.wav"
tone (sound)
watchdog = threading.Timer (480, give_up)
watchdog.daemon = True
watchdog.start()

# The first start writes the settings, with the scripting pipe known but off.
first = start()
settle (45, "first-start")
stop (first)
text = SETTINGS.read_text (encoding="utf-8")
SETTINGS.write_text (re.sub (r"(?m)^mod-script-pipe=\d$", "mod-script-pipe=1", text), encoding="utf-8")

second = start()
try:
    settle (30, "second-start")
    pipe = Pipe()
    commands = pipe ("GetInfo: Type=Commands Format=JSON")
    (OUT / "commands.json").write_text (commands, encoding="utf-8")
    ours = [c for c in listed (commands) if "renched" in json.dumps (c)]
    print ("Drenched's commands:", json.dumps (ours, indent=1)[:2000], flush=True)

    # With slashes: Audacity takes the \n of a Windows path for a new line.
    pipe (f'Import2: Filename="{sound.as_posix()}"')
    settle (8, "imported")
    pipe ("SelectAll:")
    shot ("with-the-sound")
    menus = pipe ("GetInfo: Type=Menus Format=JSON")
    (OUT / "menus.json").write_text (menus, encoding="utf-8")
    path = menu_path (listed (menus), "renched")
    assert path is not None, "Drenched is not in Audacity's menus"

    threading.Thread (target=choose, args=(path,), daemon=True).start()
    for seconds in (3, 5, 12):
        time.sleep (seconds)
        shot ("drenched")

    apply()
    shot ("applied")
    after = OUT / "after.wav"
    pipe (f'Export2: Filename="{after.as_posix()}" NumChannels=2')
    note, rings = levels (after)
    print ("The note is", note, "dB and what follows it", rings, "dB; before,", levels (sound), flush=True)
    assert note > -40 and rings > -70, "no reverb after the note"

    # Escape puts away Drenched's welcome where the page hears keys, and the whole window where not.
    threading.Thread (target=choose, args=(path,), daemon=True).start()
    time.sleep (10)
    escape()
    time.sleep (2)
    shot ("after-escape")
except Exception:
    traceback.print_exc()
    shot ("stopped-here")
    sys.exit (1)
finally:
    stop (second)
    (OUT / "audacity.cfg").write_text (SETTINGS.read_text (encoding="utf-8"), encoding="utf-8")
    for log in SETTINGS.parent.glob ("*.log"):
        print (log.name, log.read_text (encoding="utf-8", errors="replace")[-3000:])
