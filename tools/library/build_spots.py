#!/usr/bin/env python3
"""Build the extra captured spots of the B-format rooms, for download.

Each room in the library that ships a captured spot (ir/<id>.foa.flac) was often
recorded at more spots, or with the source in more places, than the one bundled.
This writes each of the others as its own spot file, made the same way as the bundled
one (four AmbiX channels, or eight for a source on each side), and the list the plugin
offers them from, library/spots.json, with each file's size and SHA-256 so a download
is checked before it plays.

    python3 tools/library/build_spots.py OUT_DIR [--only ID ...] [--keep SOURCE_DIR]

OUT_DIR gets <room>.<spot>.foa.flac, one flat folder, since a GitHub release holds no
folders. The files are uploaded as they are, to the place spots.json's "base" names
(.github/workflows/spots.yml builds and uploads them). The source recordings come from audEERING's public copy of
OpenAIR or, for the rooms in ZENODO below, from the same zip as the bundled
spot (each credited as the room is), one at a time, and are deleted once built unless
--keep names a folder for them. --only rebuilds just the rooms it names and keeps the
others' entries in spots.json as they are, so files already served stay valid.
"""

import argparse
import fnmatch
import csv
import hashlib
import io
import json
import pathlib
import re
import subprocess
import sys
import tempfile
import zipfile

import numpy as np

sys.path.insert (0, str (pathlib.Path (__file__).resolve().parent))
import build_library as lib  # noqa: E402

SPOTS = lib.ROOT / "library" / "spots.json"
INDEX = f"{lib.AUDB}openair/1.0.0/db.zip"
FORMAT = 1


def index():
    """Every file of audEERING's OpenAIR copy: its archive and MD5, by file name."""
    packed = zipfile.ZipFile (io.BytesIO (lib.fetch (INDEX)[0]))
    rows = csv.DictReader (io.StringIO (packed.read ("db.csv").decode ("utf-8")))
    return {row[""].split ("/")[-1]: (row["archive"], row["checksum"]) for row in rows if row[""].startswith ("wav/")}


def natural (text):
    return [int (part) if part.isdigit() else part for part in re.split (r"(\d+)", text)]


ORDINALS = {"1st": 1, "2nd": 2, "3rd": 3}
DRUMS = {"crash": "the crash cymbal", "kick": "the kick drum", "snare": "the snare", "ride": "the ride cymbal", "hh": "the hi-hat",
         "toma": "tom 1", "tomb": "tom 2", "tomc": "tom 3"}


def label (room, suffix):
    """What the spot is called in the plugin, from how OpenAIR named its file. A spot
    is where the B-format mic stood; a source is where the sound was played from."""
    s = suffix.lower()
    s = re.sub (r"_(rir_)?bform(at)?$|_ir_1_96000$|_96k$|^(rir|ir)_|_ir$", "", s)
    take = ""
    if m := re.search (r"_(\d)$", s):
        s, take = s[:m.start()], f", take {m[1]}"
    ways = ""
    if m := re.search (r"_(\d)way$", s):
        s, ways = s[:m.start()], f", {m[1]}-way source"
    if m := re.fullmatch (r"r(\d+)_(1st|2nd|3rd)_configuration", s):
        return f"Spot {m[1]}, source {ORDINALS[m[2]]}"
    if m := re.search (r"s(\d+)_?r(\d+)(front)?(_spist)?$", s):
        extra = (", front" if m[3] else "") + (", starting pistol" if m[4] else "")
        return f"Spot {m[2]}, source {m[1]}{extra}{take}"
    if m := re.fullmatch (r"(?:\w+_)?(?:lp|p|r)(\d+)", s):
        return f"Spot {m[1]}{take}"
    if m := re.fullmatch (r"impulseresponse\w*-0*(\d+)", s):
        return f"Spot {m[1]}"
    if s in DRUMS:
        return f"Source at {DRUMS[s]}"
    if m := re.fullmatch (r"tunnel_entrance_([a-z])", s):
        return f"Entrance {m[1].upper()}{ways}"
    if s == "middle_tunnel":
        return f"Mid tunnel{ways}"
    if m := re.fullmatch (r"\w+_site(\d)", s):
        return f"Site {m[1]}{ways}"
    text = s.replace ("_", " ")
    return text[:1].upper() + text[1:] + ways + take


def bundled_of (recipe):
    return [u.split ("#")[1] for u in lib.urls ({k: v for k, v in recipe.items() if "bformat" in k})]


def bundled_name (room, recipe):
    """What the bundled spot is called, beside the others."""
    names = bundled_of (recipe)
    suffix = lambda n: n.split ("__b-format__")[1][:-len (".wav")]
    if room == "york-guildhall":
        return "Spot 1, a source each side"
    if len (names) == 2:
        return " and ".join (label (room, suffix (n)) for n in names).replace (" and Source at", " and").replace ("Source at", "Sources at", 1)
    return label (room, suffix (names[0]))


def spots_of (room, recipe, files):
    """The room's spots other than the bundled one: (id, label, [file names])."""
    bundled = bundled_of (recipe)
    prefix = bundled[0].split ("__b-format__")[0] + "__b-format__"
    names = sorted ((n for n in files if n.startswith (prefix) and n not in bundled), key=natural)
    suffix = lambda n: n[len (prefix):-len (".wav")]

    if room == "york-guildhall":
        # As bundled, a source on each side (2 and 3) at each other seat; source 1, in
        # the middle, on its own.
        out, used = [], set()
        for seat in sorted ({re.search (r"_r(\d)_", n)[1] for n in names}):
            pair = [f"{prefix}councilchamber_s{s}_r{seat}_ir_1_96000.wav" for s in (2, 3)]
            if all (p in files for p in pair) and pair != bundled:
                out.append ((f"seat{seat}-pair", f"Spot {seat}, a source each side", pair))
                used.update (pair)
        out += [(suffix (n).replace ("_", "-"), label (room, suffix (n)), [n]) for n in names if n not in used and "_s1_" in n]
        return out

    return [(suffix (n).replace ("_", "-").lower(), label (room, suffix (n)), [n]) for n in names]


# The seats of the Musical Theatre in Gdynia that are offered, of the 33 measured, by their
# places on the authors' plan; left and right are those of someone facing the stage.
GDYNIA_SEATS = {1: "Stalls, far left", 3: "Left box", 5: "Balcony 1, left", 6: "Balcony 1, far left", 7: "Balcony 2, left",
                10: "Balcony 2, front", 11: "Balcony 2, front right", 12: "Balcony 2, back", 15: "Balcony 1, centre",
                18: "Balcony 2, right", 20: "Balcony 1, far right", 23: "Right box", 27: "Stalls, centre",
                30: "Amphitheatre, front", 31: "Amphitheatre, left", 32: "Amphitheatre, right", 33: "Amphitheatre, back"}


# Rooms from Zenodo records (and one like them): a pattern for the files in the bundled spot's zip that are
# the room's other spots, and the spot's id and name from the pattern's groups. Each
# keeps the room's recipe (its channel order and turn), so every spot shares one frame.
# Maida Vale keeps the bundled grid and loudspeaker; a receiver where the loudspeaker
# stood is left out. The make of the array in its file names stays a wildcard.
ZENODO = {
    "stpauls-pair": (r"360-BRIR-FOAIR-database/FOA/B Format \(AmbiX\)/(C|L|LW)(\d)m\.wav",
                     lambda m: (f"{m[1].lower()}{m[2]}", f"{dict (C='Centre', L='Left', LW='Far left')[m[1]]}, {m[2]} m from stage")),
    "aachen-stnicholas": (r"Nikolauskapelle_Source(\d)_BRIR/S\d-Do_R(\d+)\.wav",
                          lambda m: (f"s{m[1]}-r{m[2]}", f"Spot {m[2]}, source {m[1]}")),
    "taull-climent": (r"ImpulseResponses/Church/B-Format/Source(\d)_Receiver(\d)\.wav",
                      lambda m: (f"s{m[1]}-r{m[2]}", f"Spot {m[2]}, source {m[1]}")),
    "maida-vale-4": (r"MV4/AS2/AS2/TOA/MV4_AS2_[^_/]+_R_((?!PA-19_)[A-Z]{2}-\w+)_S_PA-19_N_3OA\.wav",
                     lambda m: (m[1].lower(), f"Spot {m[1]}")),
    "maida-vale-5": (r"MV5/AS1/AS1/TOA/MV5_AS1_[^_/]+_R_((?!PA-7B_)[A-Z]{2}-\w+)_S_PA-7B_N_3OA\.wav",
                     lambda m: (m[1].lower(), f"Spot {m[1]}")),
    "arvedi-auditorium": (r"arvedi_auditorium_dataset/rirs/rir-S1-A(\d)(\d\d)\.wav",
                          lambda m: (f"a{m[1]}{m[2]}", f"Row {m[1]}, seat {int (m[2])}")),
    "cremona-church": (r"([A-Z]{3})/SL_M([LCR])_\1_(\d+)\.wav",
                       lambda m: (f"{m[2].lower()}{m[3]}", f"Row {m[3]}, {dict (L='left', C='centre', R='right')[m[2]]}")),
    "anu-studio-felt": (r"RSoANU_RIRs_Bformat_[^/]+/Felt_Source(\d)/WAV Files/RIR_S\d_R(e?)(\d\d)x(\d\d)y\.wav", lambda m: anu_spot (m)),
    "anu-studio-wood": (r"RSoANU_RIRs_Bformat_[^/]+/Wood_Source(\d)/WAV Files/RIR_S\d_R(e?)(\d\d)x(\d\d)y\.wav", lambda m: anu_spot (m)),
    "gdynia-theatre": (rf"ambisonics/5oa-36ch/pkt({'|'.join (f'{seat:02}' for seat in GDYNIA_SEATS)})_5oa-36ch\.wav",
                       lambda m: (f"seat{m[1]}", GDYNIA_SEATS[int (m[1])])),
    "motus-bare": (r"0001_(\d)_sh_rirs\.wav", lambda m: (f"source-{m[1]}", f"Source {m[1]}")),
    "motus-furnished": (r"0020_(\d)_sh_rirs\.wav", lambda m: (f"source-{m[1]}", f"Source {m[1]}")),
}


def anu_spot (m):
    """An RSoANU receiver: its code gives its place on the grid, in metres from 0.75 m
    and 1.25 m (in tenths of a metre for the finer points, which start with e)."""
    step = 0.1 if m[2] else 1.0
    x, y = 0.75 + step * int (m[3]), 1.25 + step * int (m[4])
    return f"s{m[1]}-{m[2]}{m[3]}x{m[4]}y", f"Source {m[1]}, {x:g} m by {y:g} m"


def zenodo_spots (room, recipe):
    """A Zenodo room's spots: the bundled one's name, and (id, name, member) for the
    others, in the order of the zip's names."""
    first = recipe["left_sphere"][0] if "left_sphere" in recipe else recipe["bformat" if "bformat" in recipe else "left_array"]
    archive, bundled, _ = first.split ("#")
    pattern, describe = ZENODO[room]
    packed = zipfile.ZipFile (io.BufferedReader (lib.RemoteFile (archive), buffer_size=1 << 16))
    spots, bundled_label = [], None
    names = {m.filename for m in packed.infolist()}
    for name in sorted (names, key=natural):
        if m := re.fullmatch (pattern, name):
            spot_id, label = describe (m)
            if "left_array" in recipe and name.replace ("rir-S1-", "rir-S4-") not in names:
                continue
            if "left_sphere" in recipe and not all (each in names for each in sphere_members (name)[1:]):
                continue
            if name == bundled or fnmatch.fnmatchcase (name, bundled):
                bundled_label = label
            else:
                spots.append ((spot_id, label, name))
    return bundled_label, spots, packed, archive


def sphere_members (member):
    """A ChurchIR spot's files: the spherical microphone and the omni at that spot, for
    the left source and then the right."""
    folder, spot, row = re.fullmatch (r"([A-Z]{3})/SL_(M[LCR])_\1_(\d+)\.wav", member).groups()
    return [member, f"OMNI/SL_{spot}_OMNI_{row}.wav", f"{folder}/SR_{spot}_{folder}_{row}.wav", f"OMNI/SR_{spot}_OMNI_{row}.wav"]


def build_spot (target, wavs, recipe=None, array=None, sphere=None):
    """One spot file from its source recordings: B-format files (OpenAIR's, or read as
    the room's recipe says), or, with array (the positions file and the receiver), the
    capsule recordings of an array, one per source, or, with sphere (the same), a
    spherical microphone's recordings, each followed by the omni's at that spot."""
    channels = []
    if sphere:
        for capsules, omni in zip (wavs[::2], wavs[1::2]):
            audio, rate = lib.sphere_spot (capsules, omni, *sphere)
            channels += lib.ambix (audio, rate)
        wavs = []
    for path in wavs:
        if array:
            capsules, rate = lib.read (path, 8)
            audio = lib.array_bformat (capsules, *array)
        else:
            audio, rate = lib.first_order (path, recipe) if recipe else lib.read (path, 4)
        channels += lib.ambix (audio, rate)
    m = max (len (c) for c in channels)
    audio = np.stack ([np.pad (c, (0, m - len (c))) for c in channels])
    n = min (lib.tail_end (audio, rate), int (30 * rate))
    audio = audio[:, :n].copy()
    fade = min (n, int (0.05 * rate))
    audio[:, n - fade:] *= np.linspace (1.0, 0.0, fade)
    audio *= 10 ** (-1 / 20) / max (np.max (np.abs (audio)), 1e-9)
    target.parent.mkdir (parents=True, exist_ok=True)
    subprocess.run (["ffmpeg", "-v", "error", "-y", "-f", "f32le", "-ar", str (rate), "-ac", str (audio.shape[0]),
                     "-ch_layout", {4: "quad", 8: "7.1"}[audio.shape[0]], "-i", "-", "-map_metadata", "-1", "-c:a", "flac",
                     "-sample_fmt", "s32", "-bits_per_raw_sample", "24", "-compression_level", "12", str (target)],
                    input=audio.T.astype ("<f4").tobytes(), check=True)
    print (f"  {target.name}: {audio.shape[0]} channels, {rate} Hz, {n / rate:.2f} s, {target.stat().st_size // 1024} KB")
    return rate, audio.shape[0], n / rate


def build_zenodo (room, recipe, args, listed):
    bundled, spots, packed, archive = zenodo_spots (room, recipe)
    print (f"{room}: {len (spots)} extra spots")
    if args.list:
        for spot_id, name, _ in spots:
            print (f"  {spot_id}: {name}")
        print (f"  (bundled: {bundled})")
        return
    entries = []
    with tempfile.TemporaryDirectory() as scratch:
        source_dir = args.keep or pathlib.Path (scratch)
        source_dir.mkdir (parents=True, exist_ok=True)
        array = sphere = None
        if "positions" in recipe:
            positions = source_dir / f"{room}.positions.csv"
            positions.write_bytes (lib.unzip (packed, recipe["positions"].split ("#")[1], archive))
        for spot_id, name, member in spots:
            # An array room plays a source on each side, as its bundled spot does.
            members = [member, member.replace ("rir-S1-", "rir-S4-")] if "left_array" in recipe else [member]
            if "left_sphere" in recipe:
                members = sphere_members (member)
            paths, sources = [], []
            for i, each in enumerate (members):
                data = lib.unzip (packed, each, archive)
                path = source_dir / f"{room}.{spot_id}.{i}.wav"
                path.write_bytes (data)
                paths.append (path)
                # The make of a microphone in a file name stays a wildcard.
                hidden = re.sub (r"_[A-Z]{3}_(\d+\.wav)$", r"_*_\1", each.rsplit ("/", 1)[-1])
                sources.append ({"file": re.sub (r"^(MV\d_AS\d_)[^_]+(_R_)", r"\1*\2", hidden),
                                 "md5": hashlib.md5 (data).hexdigest()})
            if "left_array" in recipe:
                array = (positions, re.search (r"-(A\d+)\.wav$", member)[1])
            if "left_sphere" in recipe:
                sphere = (positions, re.search (r"_(M[LCR])_[A-Z]{3}_(\d+)\.wav$", member).expand (r"\1_\2"))
            target = args.out_dir / f"{room}.{spot_id}.foa.flac"
            rate, channels, seconds = build_spot (target, paths, recipe, array, sphere)
            built = target.read_bytes()
            entries.append ({"id": spot_id, "name": name, "file": target.name, "bytes": len (built),
                             "sha256": hashlib.sha256 (built).hexdigest(), "channels": channels, "rate": rate,
                             "seconds": round (seconds, 2), "sources": sources})
            if not args.keep:
                for path in paths:
                    path.unlink()
    listed["rooms"][room] = {"bundled": bundled, "spots": entries}


def main():
    parser = argparse.ArgumentParser (description=__doc__.split ("\n")[0])
    parser.add_argument ("out_dir", type=pathlib.Path)
    parser.add_argument ("--only", action="append", metavar="ID", help="build only this room (repeat for more)")
    parser.add_argument ("--keep", type=pathlib.Path, help="keep the source recordings in this folder")
    parser.add_argument ("--list", action="store_true", help="only list the spots each room would get")
    parser.add_argument ("--relabel", action="store_true", help="only rename the spots already in spots.json")
    args = parser.parse_args()

    files = index()
    rooms = {room: recipe for room, recipe in lib.SOURCES.items()
             if ("bformat" in recipe or "left_bformat" in recipe or room in ZENODO) and (not args.only or room in args.only)
             and (room in ZENODO or all (url.startswith (f"{lib.AUDB}openair/") for url in lib.urls (recipe)))}
    listed = json.loads (SPOTS.read_text (encoding="utf-8")) if SPOTS.exists() else {"format": FORMAT, "rooms": {}}
    listed["format"] = FORMAT
    listed.setdefault ("base", "")

    if args.relabel:
        for room, entry in listed["rooms"].items():
            names = {spot_id: name for spot_id, name, _ in spots_of (room, lib.SOURCES[room], files)}
            entry["bundled"] = bundled_name (room, lib.SOURCES[room])
            for spot in entry["spots"]:
                spot["name"] = names[spot["id"]]
            listed["rooms"][room] = {"bundled": entry.pop ("bundled"), **entry}
        SPOTS.write_text (json.dumps (listed, indent=1, ensure_ascii=True) + "\n", encoding="utf-8")
        return

    for room, recipe in rooms.items():
        if room in ZENODO:
            build_zenodo (room, recipe, args, listed)
            continue
        spots = spots_of (room, recipe, files)
        print (f"{room}: {len (spots)} extra spots")
        if args.list:
            for spot_id, name, wavs in spots:
                print (f"  {spot_id}: {name} ({len (wavs)} source{'s' if len (wavs) > 1 else ''})")
            print (f"  (bundled: {bundled_name (room, recipe)})")
            continue

        entries = []
        with tempfile.TemporaryDirectory() as scratch:
            source_dir = args.keep or pathlib.Path (scratch)
            source_dir.mkdir (parents=True, exist_ok=True)
            for spot_id, name, wavs in spots:
                paths = []
                for wav in wavs:
                    archive, md5 = files[wav]
                    path = source_dir / wav
                    if not path.exists():
                        lib.download (f"{lib.AUDB}openair/media/1.0.0/{archive}.zip#{wav}#{md5}", path)
                    paths.append (path)
                target = args.out_dir / f"{room}.{spot_id}.foa.flac"
                rate, channels, seconds = build_spot (target, paths)
                data = target.read_bytes()
                entries.append ({"id": spot_id, "name": name, "file": f"{room}.{spot_id}.foa.flac", "bytes": len (data),
                                 "sha256": hashlib.sha256 (data).hexdigest(), "channels": channels, "rate": rate,
                                 "seconds": round (seconds, 2), "sources": [{"file": w, "md5": files[w][1]} for w in wavs]})
                if not args.keep:
                    for path in paths:
                        path.unlink()
        listed["rooms"][room] = {"bundled": bundled_name (room, recipe), "spots": entries}

    if not args.list:
        listed["rooms"] = dict (sorted (listed["rooms"].items()))
        SPOTS.write_text (json.dumps (listed, indent=1, ensure_ascii=True) + "\n", encoding="utf-8")
        total = sum (s["bytes"] for r in listed["rooms"].values() for s in r["spots"])
        print (f"{SPOTS.relative_to (lib.ROOT)}: {sum (len (r['spots']) for r in listed['rooms'].values())} spots, {total / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
