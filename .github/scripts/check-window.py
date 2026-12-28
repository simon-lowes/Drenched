#!/usr/bin/env python3
"""Is the interface there? Reads a picture of the app's window and says whether it holds one.

A web view that hasn't loaded its page, or can't be had at all, leaves one flat colour, or a few words on
one. The interface has a photograph or an illustration of a space in every look, so its picture holds
thousands of colours. Nothing but Python's own library, so that it runs on any CI machine.

    check-window.py PICTURE.png [BEFORE.png]

With a picture of the same window from before, it says instead how much of it has changed, and whether that
is as much as a window opening within it changes.
"""

import struct
import sys
import zlib
from collections import Counter

LEAST_WIDE, LEAST_HIGH = 900, 570   # the interface is 1200 by 760 at its usual size; a small screen shrinks it
LEAST_COLOURS = 3000
MOST_FLAT = 0.6                     # how much of the window its commonest colour may take
LEAST_CHANGED = 0.1                 # the interface's own windows take a quarter of it and more


def pixels (path):
    """The picture's width, height and rows of pixels, each a list of (red, green, blue)."""
    data = open (path, 'rb').read()

    if data[:8] != b'\x89PNG\r\n\x1a\n':
        raise ValueError ('not a PNG file')

    at, packed, header = 8, b'', None

    while at < len (data):
        length, kind = struct.unpack ('>I4s', data[at:at + 8])
        body = data[at + 8:at + 8 + length]
        at += 12 + length

        if kind == b'IHDR':
            header = struct.unpack ('>IIBBBBB', body)
        elif kind == b'IDAT':
            packed += body

    width, height, depth, colour, _, _, interlaced = header

    if depth != 8 or colour not in (2, 6) or interlaced:
        raise ValueError (f'a kind of PNG this can\'t read: {depth} bits, colour type {colour}')

    step = 3 if colour == 2 else 4
    raw, line, before = zlib.decompress (packed), width * step, bytearray (width * step)

    for y in range (height):
        start = y * (line + 1)
        how, row = raw[start], bytearray (raw[start + 1:start + 1 + line])

        if how == 1:
            for x in range (step, line):
                row[x] = (row[x] + row[x - step]) & 255
        elif how == 2:
            for x in range (line):
                row[x] = (row[x] + before[x]) & 255
        elif how == 3:
            for x in range (line):
                row[x] = (row[x] + (((row[x - step] if x >= step else 0) + before[x]) >> 1)) & 255
        elif how == 4:
            for x in range (line):
                a, b, c = row[x - step] if x >= step else 0, before[x], before[x - step] if x >= step else 0
                p = a + b - c
                pa, pb, pc = abs (p - a), abs (p - b), abs (p - c)
                row[x] = (row[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255

        before = row
        yield width, height, [bytes (row[x:x + 3]) for x in range (0, line, step)]


def changed (path, before):
    """How much of the window isn't what it was."""
    differ = total = 0

    for (_, _, row), (_, _, old) in zip (pixels (path), pixels (before)):
        total += len (row)

        if row != old:
            differ += sum (max (abs (a - b) for a, b in zip (now, then)) > 12 for now, then in zip (row, old))

    return differ / total


def main():
    if len (sys.argv) > 2:
        share = changed (*sys.argv[1:3])
        print (f'{share:.0%} of the window has changed')
        return 0 if share >= LEAST_CHANGED else 1

    colours = Counter()

    for width, height, row in pixels (sys.argv[1]):
        colours.update (row)

    flat = colours.most_common (1)[0][1] / (width * height)
    print (f'{width} by {height}, {len (colours)} colours, {flat:.0%} of it the commonest one')

    if width < LEAST_WIDE or height < LEAST_HIGH:
        print ('The window is smaller than the interface.')
        return 1

    if len (colours) < LEAST_COLOURS or flat > MOST_FLAT:
        print ('The window is all but empty: the interface isn\'t in it.')
        return 1

    return 0


if __name__ == '__main__':
    sys.exit (main())
