#!/usr/bin/env python3
"""Checks a spaces.json before it replaces the one Drenched fetches (.github/workflows/list.yml).

    check_listing.py NEW LIVE RELEASE

NEW is the list to publish, LIVE the one there now and RELEASE what `gh release view --json assets`
says of the release. The new list must keep every space the live one has, with the same files (what a
space is called or shown with may change), name each space once and only files the release holds, and
name the newest Drenched ("latest"), if it does, as the plugin reads it.
"""
import json
import re
import sys

FILES = ("file", "sha256", "bytes", "spatialFile", "spatialSha256", "spatialBytes")


def named_release (latest):
    """Whether this is a "latest" that parseNewest() in source/plugin/NewerSpaces.cpp takes."""
    if not isinstance (latest, dict):
        return False

    version, build = latest.get ("version"), latest.get ("build")
    return isinstance (version, str) and len (version) <= 16 and re.fullmatch (r"[0-9]+(\.[0-9]+)+", version) is not None \
        and type (build) is int and 0 < build < 2 ** 31


def problems (new, live, assets):
    found = []
    latest, before = new.get ("latest"), live.get ("latest")

    if latest is None:
        if before:
            found.append (f"the live list names Drenched {before['version']}, this one none")
    elif not named_release (latest):
        found.append ('"latest" must be like {"version": "0.2.0", "build": 600}')
    elif before and latest["build"] < before["build"]:
        found.append (f"build {latest['build']} is older than the one announced, {before['build']}")

    if (new.get ("format"), new.get ("base")) != (live.get ("format"), live.get ("base")):
        found.append ("the format or the address changed")

    spaces = {}

    for space in new.get ("spaces", []):
        if space["id"] in spaces:
            found.append (f"{space['id']} is listed twice")

        spaces[space["id"]] = space

    for space in live["spaces"]:
        kept = spaces.get (space["id"])

        if kept is None or any (kept.get (field) != space.get (field) for field in FILES):
            found.append (f"{space['id']} is missing, or has other files")

    held = {asset["name"]: asset for asset in assets}

    for space in spaces.values():
        for name, size, sha256 in ((space.get ("file"), space.get ("bytes"), space.get ("sha256")),
                                   (space.get ("spatialFile"), space.get ("spatialBytes"), space.get ("spatialSha256"))):
            if not name:
                continue

            asset = held.get (name, {})

            if asset.get ("size") != size:
                found.append (f"the release has no {name} of {size} bytes")
            elif asset.get ("digest") and asset["digest"] != f"sha256:{sha256}":
                found.append (f"{name} in the release has another SHA-256")

    return found


if __name__ == "__main__":
    new, live, release = (json.load (open (path, encoding="utf-8")) for path in sys.argv[1:4])
    found = problems (new, live, release["assets"])
    latest = new.get ("latest")
    print ("\n".join (found) or f"{len (new['spaces'])} spaces, and "
           + (f"Drenched {latest['version']}, build {latest['build']}" if latest else "no newer Drenched"))
    sys.exit (1 if found else 0)
