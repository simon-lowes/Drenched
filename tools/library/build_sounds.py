#!/usr/bin/env python3
"""Builds the dry sounds Listen plays through a space (library/sounds/*.flac).

They are short passages of recordings made without a room, each under a licence that
lets them ship (see library/README.md and NOTICE.md):

  - snare, drums: single hits of a kit recorded in an anechoic chamber, put into a beat of
    our own. The recording is of someone else's song, so nothing of it is used but
    single hits: no bar of it, and none of its other instruments;
  - guitar: one phrase of an improvised solo over the chords of Pachelbel's canon;
  - voice, orchestra: a soprano's phrase and four bars of the introduction to Verdi's
    "Di tale amor, che dirsi", each player recorded alone in an anechoic chamber;
  - speech: one sentence, recorded in an anechoic chamber.

Each is mono at 48 kHz and 16 bits, faded at both ends, and brought to the same loudness:
its loudest 0.4 seconds, weighted as ITU-R BS.1770 has it, unless its peak would pass
-3 dBFS first (a snare hit's does).

Usage: build_sounds.py [--download] [--only NAME]... SOURCE_DIR

SOURCE_DIR holds the recordings; with --download they are fetched there first, but for the
two of the opera, which sit in a 4 GB 7z archive that can't be read in parts here: take
them out of it by hand and give them the names below. Every file is checked against its MD5.
Needs numpy and ffmpeg (with soxr).
"""

import argparse
import hashlib
import pathlib
import subprocess
import sys

import numpy as np

import build_library as library

OUT = pathlib.Path (__file__).resolve().parents[2] / "library" / "sounds"
RATE = 48000
LOUDNESS = -20.0 # LUFS, of the loudest 0.4 s
PEAK = -3.0      # dBFS

ZENODO = "https://zenodo.org/api/records/"
KIT = ZENODO + "24696828/files/SlowDancingDrums.wav/content#f7e19af20bc524b1fadf89ea4eb96a5a"
SOLO = ZENODO + "3371780/files/audio_mono-mic.zip/content#02_BN3-119-G_solo_mic.wav#1dddd4918f0be0289fc8229e05979f08"
SENTENCE = "https://www.mmsp.ece.mcgill.ca/Documents/Data/TSP-Speech-Database/48k.zip#48k/FF/FF31_08.wav#2b47bd9bc632d8a74f58203e407a6504"
# From https://zenodo.org/records/3628247, Verdi.7z: Verdi/Verdi_Soprano_Lirico/Verdi_soprano_lirico-006.wav and Verdi/Verdi_downmix.wav.
SOPRANO = ("verdi-soprano-006.wav", "3e0e3ffdee42ca1dd55e5396da1d6a12")
OPERA = ("verdi-downmix.wav", "f8b5d21f70431be66deeeee8b5139a1a")

# Hits of the kit: where each starts, and how much of it to take before the next one sounds (seconds).
KICKS = [(2.8985, 0.19), (6.9335, 0.19), (14.0825, 0.19)]
SNARES = [(2.0065, 0.42), (5.5805, 0.42)]
HATS = [(2.4545, 0.17), (4.2445, 0.17), (6.0340, 0.17), (13.1935, 0.17)]
EIGHTH = 0.29 # about 103 beats a minute
# One bar of a plain beat, ending on the snare so that its room can be heard: eighth, hit, gain (dB).
BEAT = [(0, KICKS[0], 0), (0, HATS[0], 5),
        (1, HATS[1], 1),
        (2, SNARES[0], 0), (2, HATS[2], 3),
        (3, HATS[3], 1),
        (4, KICKS[1], 0), (4, HATS[0], 4),
        (5, KICKS[2], -2), (5, HATS[1], 0),
        (6, SNARES[1], 1), (6, HATS[2], 4)]

# name: source, start and end (seconds), fade in and out (milliseconds)
PASSAGES = {
    "guitar": (SOLO, 8.545, 12.80, 4, 90),
    "voice": (SOPRANO, 43.300, 45.735, 12, 20),
    "speech": (SENTENCE, 0.010, 3.125, 8, 15),
    "orchestra": (OPERA, 15.580, 18.94, 8, 140),
}


def source (source_dir, where):
    """A source file in the folder, checked; `where` is an address with its MD5, or a name and an MD5."""
    path, md5 = (source_dir / where[0], where[1]) if isinstance (where, tuple) else (library.local (source_dir, where), where.rsplit ("#", 1)[1])
    if not path.exists():
        sys.exit (f"{path} is missing: see the top of this script")
    if hashlib.md5 (path.read_bytes()).hexdigest() != md5:
        sys.exit (f"{path.name}: checksum does not match the one recorded")
    return path


def read (path):
    """The file's first channel at 48 kHz."""
    raw = subprocess.run (["ffmpeg", "-v", "error", "-i", str (path), "-af", f"pan=mono|c0=c0,aresample=resampler=soxr:precision=28:out_sample_rate={RATE}",
                           "-f", "f32le", "-"], check=True, capture_output=True).stdout
    return np.frombuffer (raw, "<f4").astype (np.float64)


def cut (audio, start, end, fade_in, fade_out):
    """From start to end (seconds), with raised-cosine fades (milliseconds)."""
    part = audio[round (start * RATE):round (end * RATE)].copy()
    a, b = round (fade_in * RATE / 1000), round (fade_out * RATE / 1000)
    part[:a] *= 0.5 - 0.5 * np.cos (np.pi * np.arange (a) / a)
    part[len (part) - b:] *= 0.5 + 0.5 * np.cos (np.pi * (np.arange (b) + 1) / b)
    return part


def without_rumble (audio, corner=35.0):
    """A second-order high-pass, without phase shift, so nothing below hearing takes up room."""
    size = 2 * len (audio) + RATE
    f = np.fft.rfftfreq (size, 1 / RATE)
    return np.fft.irfft (np.fft.rfft (audio, size) * (f ** 4 / (f ** 4 + corner ** 4)), size)[:len (audio)]


def loudness (audio):
    """The loudest 0.4 s in LUFS: ITU-R BS.1770's two filters at 48 kHz, then the mean square."""
    size = 2 * len (audio) + 2 * RATE
    z = np.exp (-2j * np.pi * np.fft.rfftfreq (size))
    shelf = (1.53512485958697 - 2.69169618940638 * z + 1.19839281085285 * z ** 2) / (1 - 1.69065929318241 * z + 0.73248077421585 * z ** 2)
    high_pass = (1 - 2 * z + z ** 2) / (1 - 1.99004745483398 * z + 0.99007225036621 * z ** 2)
    weighted = np.fft.irfft (np.fft.rfft (audio, size) * shelf * high_pass, size)
    window = round (0.4 * RATE)
    energy = np.concatenate ([[0.0], np.cumsum (weighted ** 2)])
    return -0.691 + 10 * np.log10 (np.max (energy[window:] - energy[:-window]) / window)


def hit (kit, where, gain=0.0):
    start, seconds = where
    return cut (kit, start, start + seconds, 1, 30) * 10 ** (gain / 20)


def beat (kit):
    length = max (round (eighth * EIGHTH * RATE) + round (where[1] * RATE) for eighth, where, _ in BEAT)
    audio = np.zeros (length + 1)
    for eighth, where, gain in BEAT:
        at, sound = round (eighth * EIGHTH * RATE), hit (kit, where, gain)
        audio[at:at + len (sound)] += sound
    return audio


def build (name, source_dir):
    if name in PASSAGES:
        where, *rest = PASSAGES[name]
        audio = cut (without_rumble (read (source (source_dir, where))), *rest)
    else:
        kit = read (source (source_dir, KIT))
        audio = beat (kit) if name == "drums" else hit (kit, SNARES[0])

    before = loudness (audio)
    peak = 20 * np.log10 (np.max (np.abs (audio)))
    gain = min (LOUDNESS - before, PEAK - peak)
    audio *= 10 ** (gain / 20)
    whole = np.round (audio * 32768).clip (-32768, 32767).astype ("<i2")
    OUT.mkdir (exist_ok=True)
    subprocess.run (["ffmpeg", "-v", "error", "-y", "-f", "s16le", "-ar", str (RATE), "-ac", "1", "-i", "-", "-map_metadata", "-1",
                     "-c:a", "flac", "-compression_level", "12", "-fflags", "+bitexact", "-flags:a", "+bitexact", str (OUT / f"{name}.flac")],
                    input=whole.tobytes(), check=True)
    print (f"{name:10} {len (audio) / RATE:5.2f} s  {before + gain:6.1f} LUFS  peak {peak + gain:5.1f} dBFS  gain {gain:+5.1f} dB  {(OUT / f'{name}.flac').stat().st_size // 1024:4} KB")


def main():
    names = ["snare", "drums", *PASSAGES]
    parser = argparse.ArgumentParser (description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument ("--download", action="store_true")
    parser.add_argument ("--only", action="append", choices=names)
    parser.add_argument ("source_dir", type=pathlib.Path)
    options = parser.parse_args()
    if options.download:
        options.source_dir.mkdir (parents=True, exist_ok=True)
        for url in (KIT, SOLO, SENTENCE):
            if not library.local (options.source_dir, url).exists():
                library.download (url, library.local (options.source_dir, url))
    for name in options.only or names:
        build (name, options.source_dir)


if __name__ == "__main__":
    main()
