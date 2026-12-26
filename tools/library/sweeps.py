"""Impulse responses from recordings of a rising sine sweep, for collections that publish
what the microphones heard and not the responses worked out of it.

The sweep itself isn't published with them, so it is rebuilt from two numbers, the octaves
its pitch rises in a second and the phase it starts at, which a recipe gives. They are
found from the recordings: the first makes the direct sound sharpest, and the second leaves
the response silent before the direct sound arrives.

Where a recording is clipped, the response is worked out from the samples that aren't. A
clipped one is known only to be at least full scale, so it is filled in with what the
response, played by the sweep, gives there, and the response worked out again, until the
two agree. On a channel clipped on purpose as hard as a seat's own, the response comes back
within -34 dB of the true one (-16 dB as clipped)."""

import numpy as np

FULL = 0.9999               # as loud as this is clipped
FIRST, LAST = 16.0, 23900.0 # Hz the rebuilt sweep runs between
BEFORE = 0.05               # seconds kept before the direct sound


class Sweep:
    """The rebuilt sweep and the way back from what it played to a response."""

    def __init__ (self, octaves_a_second, phase, rate, size):
        length = 1 / (octaves_a_second * np.log (2))
        t = np.arange (int (np.log2 (LAST / FIRST) / octaves_a_second * rate)) / rate
        level = np.ones (len (t))
        start, end = int (0.12 * rate), int (0.004 * rate)
        level[:start] = 0.5 - 0.5 * np.cos (np.pi * np.arange (start) / start)
        level[-end:] *= 0.5 + 0.5 * np.cos (np.pi * np.arange (end) / end)
        self.octaves, self.phase = octaves_a_second, phase
        self.size, self.seconds, self.f = size, len (t) / rate, np.fft.rfftfreq (size, 1 / rate)
        angle = 2 * np.pi * FIRST * length * (np.exp (t / length) - 1) + np.radians (phase)
        self.spectrum = np.fft.rfft (np.sin (angle) * level, size)
        power = np.abs (self.spectrum) ** 2
        inside = (self.f > 30) & (self.f < 18000)
        edges = 1 / (1 + (18 / np.maximum (self.f, 0.01)) ** 8) / (1 + (self.f / 21500) ** 40)
        self.back = edges * np.conj (self.spectrum) / (power + 1e-4 * np.median (power[inside]))

    def response (self, heard):
        return np.fft.irfft (np.fft.rfft (heard, self.size) * self.back, self.size)

    def played (self, response):
        return np.fft.irfft (np.fft.rfft (response, self.size) * self.spectrum, self.size)


def begins (heard, sweep, rate):
    """Where the sweep starts, as the microphone hears it, in samples."""
    size = 1 << int (np.ceil (np.log2 (len (heard) + sweep.seconds * rate)))
    whole = Sweep (sweep.octaves, sweep.phase, rate, size)
    # The clicks and voices around it have most of their sound low down.
    found = np.abs (np.fft.irfft (np.fft.rfft (heard, size) * np.conj (whole.spectrum) * (whole.f > 600), size))
    return int (np.argmax (found[:len (heard)]))


def unclipped (heard, sweep, rate, longest, rounds=80):
    """The recording with its clipped tops put back."""
    over = np.abs (heard) >= FULL
    if not np.any (over):
        return heard
    side, mended = np.sign (heard), heard.copy()
    before, keep = int (0.03 * rate), int (longest * rate)
    for _ in range (rounds):
        response = sweep.response (mended)
        response[keep:sweep.size - before] = 0.0
        guess = sweep.played (response)[:len (heard)]
        mended[over] = side[over] * np.maximum (side[over] * guess[over], FULL)
    return mended


def arrival (pressure, rate):
    """Where the direct sound of a response is, in samples."""
    f = np.fft.rfftfreq (len (pressure), 1 / rate)
    high = np.fft.rfft (pressure) * (f > 1500) * (f < 12000)
    envelope = np.hypot (np.fft.irfft (high), np.fft.irfft (1j * high))[:int (0.2 * rate)]
    return int (np.nonzero (envelope > 0.4 * np.max (envelope))[0][0])


def responses (channels, rate, octaves_a_second, phase, longest=1.6, seconds=3.0):
    """The impulse responses of the channels of one recording of a sweep, the first being
    the pressure (all by one sweep, so what is between them is kept). "longest" is how long
    the room can be heard, in seconds, and "seconds" how much is returned."""
    length = int ((np.log2 (LAST / FIRST) / octaves_a_second + seconds) * rate)
    sweep = Sweep (octaves_a_second, phase, rate, 1 << int (np.ceil (np.log2 (2 * length))))
    start = max (0, begins (channels[0], sweep, rate) - int (BEFORE * rate))
    # What the loudspeaker added at twice the pitch and more lands before the direct sound,
    # at the end of the circle, and is left there.
    found = [sweep.response (unclipped (c[start:start + length], sweep, rate, longest)) for c in channels]
    begin = max (0, arrival (found[0], rate) - int (0.003 * rate))
    result = [c[begin:begin + int (seconds * rate)] for c in found]
    rise = np.sin (np.linspace (0, np.pi / 2, int (0.002 * rate))) ** 2
    for c in result:
        c[:len (rise)] *= rise
    return result
