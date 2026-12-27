#!/usr/bin/env python3
"""Builds the bundled space library (library/ir/*.flac) from the source recordings.

Each space is made from impulse responses in a published, licence-checked
collection, assembled into one FLAC file the plugin reads:

  2 channels: one source recorded in stereo (left, right);
  4 channels: true stereo, left-to-left, left-to-right, right-to-left, right-to-right,
              made from a source on each side of the stage.

The sources come in six shapes:

  - mono files, one per microphone (MAIR, ChurchIR): paired into stereo, a Decca
    tree's centre folded into both sides;
  - a stereo file (OpenAIR ORTF pairs, dummy heads, WDR's stereo pairs): used as it is;
  - a first-order B-format file (OpenAIR, the St Nicholas Chapel, Sant Climent de Taüll), or the first
    order of a higher-order AmbiX file (Maida Vale, Motus): decoded to a coincident pair of
    virtual supercardioids 110 degrees apart, turned to face the source where the
    recipe says;
  - two B-format files of one microphone, with the source on either side: each
    decoded as above, and made into true stereo;
  - two stereo files of one microphone, with the source on either side: true stereo;
  - two files of an array of cardioid capsules (ARVERIR), with the source on either
    side: each encoded to first-order B-format from the capsule positions, decoded
    as above, and made into true stereo; the B-format of both is kept as for two
    B-format files.

A space whose files hold what the microphone heard of a sweep, not the response (the
Musical Theatre in Gdynia), has the response worked out first (sweeps.py).

A space measured with a probe of six omnis in opposed pairs on three axes (OK5) is
made into first-order B-format from their mean and the pairs' differences, and
decoded as above.

A space recorded with a recorder's own coincident pair (AIRCHIVE) is taken as middle and
side, the side raised until the reverberation is as wide as in the pairs decoded above;
two recordings of one room make true stereo. Where the source was a bursting balloon,
its colour is taken out.

A space recorded by two microphones apart (Sonic Palimpsest) is worked on side by side.
Where the source was a burst, its colour is taken out, and what the recorder's limiter held
down at its start is given back. A file its makers faded out has the fade undone first, as
far as its hiss shows it.

A space measured with one microphone, moved from place to place (University of Rochester), is
made into true stereo from two of its places for each of two loudspeakers. The loudspeaker's
colour is taken out, and the files, each normalised, are brought to one level of reverberation.

A space whose stereo comes from omnis can also keep the B-format of a 32-capsule
spherical microphone at the same spot (ChurchIR), with the source on either side:
each encoded to first order and toned to match the omni there, for its spot mics
only. A space measured on a rigid sphere at many points (TH Köln's SOFA files), with
a source on either side, is encoded the same way and gives both its stereo file and
its B-format. So is the inside of a closed car, from a 64-capsule sphere (IR64-CAR) whose
layout wasn't published and is worked out from the recordings themselves.

The level between channels is kept, and each file is peak-normalised to -1 dBFS
before it is stored as 24-bit FLAC. Files recorded above 48 kHz are resampled to
48 kHz, and every space except St Paul's Hall has the silence after its tail cut off
to keep the plugin small. Noise removal and loudness matching happen in the plugin,
as for any loaded file.

Usage: build_library.py [--download] [--analyse TOOL] [--newer OUT_DIR] [--only ID]... SOURCE_DIR

SOURCE_DIR holds the downloaded WAV files (with --download they are fetched there
first). Each --only names a space to build; without it every space is built. With
--analyse, the drenched_analyse_library tool (built with
`cmake --build build --target drenched_analyse_library`) then measures each space,
and its decay per band and room size are written into library/library.json. A
space whose entry has "fixedSize": true keeps the size the manifest gives it.
Needs numpy and ffmpeg (with soxr), and h5py for the SOFA spaces.

With --newer, the spaces built are those of library/newer.json instead: spaces
published after a release, which builds download by themselves rather than carry.
Their files go to OUT_DIR, and OUT_DIR/spaces.json is library/spaces.json with
these spaces added (or replaced), giving each file's size and SHA-256 for the
plugin to check. The workflow "Publish newer spaces" uploads both to the release
library/spaces.json names; commit its spaces.json and newer.json afterwards.
"""

import argparse
import csv
import fnmatch
import functools
import hashlib
import http.client
import io
import json
import pathlib
import re
import subprocess
import sys
import time
import urllib.error
import urllib.request
import zipfile

import numpy as np

import sweeps

ROOT = pathlib.Path (__file__).resolve().parents[2]
MANIFEST = ROOT / "library" / "library.json"
OUT = ROOT / "library" / "ir"
NEWER = ROOT / "library" / "newer.json"
LISTING = ROOT / "library" / "spaces.json"

# The licences a space published after a release may carry: the plugin refuses others.
NEWER_LICENCES = re.compile (r"^(CC0 1\.0|MIT|BSD-[23]-Clause|CC BY [0-9]\.[0-9])$")

MAX_RATE = 48000

# The MAIR library: St Paul's Hall, University of Huddersfield, CC BY 4.0.
MAIR = "https://raw.githubusercontent.com/APL-Huddersfield/MAIR-Library-and-Renderer/master/"

# audEERING's public copies of OpenAIR (University of York, CC BY 4.0) and of the AIR
# database (RWTH Aachen, MIT). Each file is a zip holding one WAV; the archive ids and
# MD5 sums are from each database's db.csv.
AUDB = "https://s3.dualstack.eu-north-1.amazonaws.com/audb-public/"

# Zenodo records, each one zip read in place over HTTP ranges, so only the files used
# are fetched. The MD5 sums are of each file as first fetched for the library.
ZENODO = "https://zenodo.org/api/records/"


def mair (folder, prefix, mic, speaker, channel):
    return f"{MAIR}{folder}/{prefix}_{mic}_{speaker}_{channel}.wav"


def pair (folder, prefix, speaker):
    """Left and right microphones of a two-channel main array, for one speaker."""
    return [mair (folder, prefix, "M01", speaker, "FL"), mair (folder, prefix, "M02", speaker, "FR")]


def decca (speaker):
    """A Decca tree's left, right and centre microphones; the centre is folded into both sides."""
    folder, prefix = "MainArrays/3ch_DeccaTree", "Main_DeccaTree"
    return [mair (folder, prefix, "M01", speaker, "FL"), mair (folder, prefix, "M02", speaker, "FR"),
            mair (folder, prefix, "M03", speaker, "FC")]


def openair (archive, md5, name):
    return f"{AUDB}openair/media/1.0.0/{archive}.zip#{name}#{md5}"


def air (archive, md5, name):
    return f"{AUDB}air/media/1.4.0/{archive}.zip#{name}#{md5}"


def zenodo (record, archive, name, md5):
    """A file inside a zip in a Zenodo record. A name with "!" is a file in a zip inside that zip."""
    return f"{ZENODO}{record}/files/{archive}/content#{name}#{md5}"


# BBC Maida Vale impulse responses (University of York, CC BY 3.0): third-order AmbiX
# (ACN, 16 channels) spatial responses in studios MV4 and MV5. The file names carry the
# make of the array, so they are matched with a wildcard in its place.
def maida_vale (studio, name, md5):
    return zenodo (10020866, f"{studio}.zip", name, md5)


# St Nicholas Chapel, Aachen Cathedral (Zerwas and Kayku, CC BY 4.0): first-order
# B-format (FuMa: W, X, Y, Z) responses to a dodecahedron.
def nicholas (name, md5):
    return zenodo (23312556, "impulse_responses.zip", name, md5)


# Sant Climent de Taüll (Cassorla, Kearney and Murphy, University of York, CC BY 2.0):
# first-order B-format (FuMa: W, X, Y, Z) responses measured in the church.
def taull (name, md5):
    return zenodo (3558319, "ImpulseResponses.zip", f"ImpulseResponses/Church/B-Format/{name}", md5)


# RSoANU (Chesworth, Bastine and Abhayapala, Australian National University, CC BY 4.0):
# first-order B-format (FuMa: W, X, Y, Z) responses in a recording studio whose two
# variable walls were set to felt and to wood. The names of the zip and its folder carry
# the make of the microphone, so they are matched with a wildcard.
def anu (panels, name, md5):
    return zenodo (10720345, "RSoANU_RIRs_Bformat_*.zip", f"RSoANU_RIRs_Bformat_*/{panels}_Source2/WAV Files/{name}", md5)


# Motus (Götz, Schlecht and Pulkki, Aalto University, CC BY 4.0): fourth-order AmbiX
# (ACN, SN3D, 25 channels) responses in one small room, bare and furnished.
def motus (config, md5):
    return zenodo (4923187, "sh_rirs.zip", f"{config}_1_sh_rirs.wav", md5)


# Detmold SRIR database (Detmold University of Music, CC BY 4.0), dummy-head responses.
def detmold (name, md5):
    return zenodo (4116247, "DetmoldSRIR_v01.zip", name, md5)


# ARVERIR (Politecnico di Milano, CC BY 4.0): 8-capsule arrays in the Arvedi Auditorium.
def arvedi (name, md5):
    return zenodo (20098848, "arvedi_auditorium_dataset.zip", f"arvedi_auditorium_dataset/{name}", md5)


# ChurchIR (Politecnico di Milano, CC BY 4.0): omni responses in Ss. Marcellino e Pietro,
# and the 32 capsules of a spherical microphone at the same spots (its folder and file
# names carry a short form of its make, so they are matched with "???" in its place).
def church (name, md5, folder="OMNI/"):
    return zenodo (14901751, "ChurchIR.zip", f"{folder}{name}", md5)


# TH Köln's high-resolution spatial database (CC BY 4.0, in its files too): single
# files, each source measured on a rigid sphere at 2702 points (SOFA), and an omni at
# the same spot (whose file names carry its make, so they are matched with a wildcard).
def thk (name, md5):
    return f"{ZENODO}5031335/files/{name}/content#{md5}"


# OK5 (Aalto University, CC BY 4.0, in its files too): 25 spaces of the Otakaari 5
# building in Espoo, each measured with a probe of six omnis in opposed pairs on three
# axes, the loudspeaker straight ahead on the first axis at 1.5, 2 and 3 m.
def ok5 (name, md5):
    return zenodo (18622201, "measurements.zip", f"measurements/{name}.sofa", md5)


# The ancient theatre of Tyndaris, Sicily (Politecnico di Torino, CC BY 4.0): single
# files, an omni at 1.2 m in the seats, an omnidirectional source in the orchestra.
def tyndaris (name, md5):
    return f"{ZENODO}7928804/files/{name}/content#{md5}"


# IOT-SRIR (TU Ilmenau, CC BY 4.0, in its files too): a hallway, its open door and the
# yard outside, measured every 20 or 50 cm along a line with six omnis around a seventh.
def ilmenau (name, md5):
    return zenodo (24275634, "TUIL-Kirchhoff-West-Indoor-Outdoor-2024.zip", f"{name}.sofa", md5)


# WDR broadcast studios (TH Köln, CC BY 4.0): the stereo microphone responses.
def wdr (name, md5):
    return zenodo (3930833, "miro_wav_format_data.zip", f"miro_wav_format_data/WDR_MIC.zip!{name}", md5)


# AIRCHIVE (Noh Seung Ju, CC BY 4.0, in its files too): rooms in and near Salzburg, each
# response recorded with a recorder's own coincident pair, from a loudspeaker's sweep
# (SWP) or a bursting balloon (BAL).
def airchive (name, md5):
    return zenodo (23091674, "AIRCHIVE_IR_library_v1.4.1.zip", f"AIRCHIVE_IR_library_v1.4.1/ir/{name}_xy.wav", md5)


# How a bursting balloon colours a room against a loudspeaker's sweep there, in dB by
# frequency: the reverberation of seven bursts and eleven sweeps in AIRCHIVE's crypt
# and entrance hall, in third octaves. The two rooms agree to about 3 dB.
AIRCHIVE_BURST = ((125, 1.5), (250, 1.5), (500, 0.0), (1000, -0.5), (2000, -5.5), (4000, -8.0), (8000, -10.0), (16000, -12.5))


# Sonic Palimpsest (University of Kent, CC BY 4.0 by the page that offers it,
# https://research.kent.ac.uk/sonic-palimpsest/impulse-responses/): the buildings, ships and
# shelter of Chatham Historic Dockyard in stereo, one zip of WAV files on Google Drive, read
# in place as Zenodo's are. (The page's other download is made for another reverb product and
# is not used.) The file names carry the makes of the microphones, so they are matched with
# wildcards; a "?" also stands for the "#" in the slip's, which would split the address here.
def palimpsest (name, md5):
    return ("https://drive.usercontent.google.com/download?id=1utDu8wCdpj6fj0AlXNMXMIeWgn93arEF&export=download&confirm=t"
            f"#Sonic Palimpsest -Impulse Response Library/{name}#{md5}")


# How the bursts in its house, shelter and ships colour a room, by the pair of microphones that
# heard them: their reverberation in the house's six rooms and at the shelter's three places
# against the middle of this library's other recordings, in third octaves, smoothed and held to
# 12 dB below 100 Hz, where a burst has next to nothing. From 200 Hz up the rooms agree to 2-4 dB.
PALIMPSEST_CARDIOIDS = ((63, -12.0), (100, -8.0), (160, -3.0), (250, 1.5), (500, 1.5), (800, 0.0), (2000, 1.0), (3200, -2.5),
                        (5000, -6.0), (8000, -9.0), (16000, -14.0))
PALIMPSEST_OMNIS = ((63, -12.0), (125, -7.0), (200, 1.0), (250, 2.5), (500, 2.0), (1000, -1.0), (2000, 0.0), (4000, -2.5),
                    (8000, -5.0), (16000, -8.5))


# 360-degree BRIR database (Bacila and Lee, University of Huddersfield, CC BY 4.0, in the
# zip too): St Paul's Hall (its poster at the AES 146th Convention names the hall) in
# first-order AmbiX (ACN, SN3D) at thirteen places on a grid, the microphone facing the
# stage at each, the loudspeaker in the middle of the stage close to its front (by the
# directions and times the direct sound arrives from and at).
def hall_grid (name, md5):
    return zenodo (2641166, "360-BRIR-FOAIR-database.zip", f"360-BRIR-FOAIR-database/FOA/B Format (AmbiX)/{name}", md5)


# Musical Theatre in Gdynia (Mroz, Swarcewicz and Repinski, Gdansk University of Technology,
# CC BY 4.0): 33 seats, each a recording of one sweep from a loudspeaker 2 m up in the middle
# of the stage, as fifth-order AmbiX, the microphone facing it. GDYNIA_SWEEP is the sweep
# (octaves a second, starting phase in degrees), worked out from ten of the recordings.
GDYNIA_SWEEP = (2.8860, 190)

# How its loudspeaker colours the hall, in dB by frequency: the energy of the reverberation
# over its decay time, which in a room is the power the loudspeaker gave out, by third
# octaves, the middle of 17 seats (they agree within about 1 dB from 1 to 4 kHz and 4 dB below).
# Held where it gave too little to go by, under 80 Hz and over 8 kHz. From 3 kHz up it is 2 to
# 4 dB less than measured: any loudspeaker sends less of its highs to the sides than ahead,
# so taking out all that the hall misses would leave the direct sound too bright.
GDYNIA_SPEAKER = ((80, -11.0), (100, -5.0), (125, 2.5), (160, 6.5), (200, 9.5), (250, 12.0), (315, 12.0), (400, 9.0),
                  (500, 8.5), (630, 8.0), (800, 5.5), (1000, 3.0), (1250, -1.0), (2000, -1.0), (2500, -5.0), (3150, -6.0),
                  (4000, -8.0), (5000, -9.5), (6300, -7.0), (8000, -8.0))


def gdynia (seat, md5):
    page = "spatial-acoustic-impulse-response-dataset-of-the-main-auditorium-musical-theatre-in-gdynia,225073258258139-0"
    return f"https://mostwiedzy.pl/en/open-research-data/{page}/download#ambisonics/5oa-36ch/pkt{seat:02}_5oa-36ch.wav#{md5}"


# Four rooms from "House of Commons - Acoustic Reconstruction 1820-34" (Foteinou, Murphy and
# Cooper, University of York, CC BY 4.0), measured in 2017 and 2018. Their first-order B-format
# (FuMa: W, X, Y, Z) is under "IRs w-channel"; the files beside that folder are speech played
# through the rooms. The House of Commons ones are six channels, 5.1 with an empty centre
# and LFE between X and Y, and only W was published of the Holywell Music Room.
def commons (room, name, md5):
    return zenodo (7560885, f"{room.replace (' ', '%20')}.zip", f"{room}/{name}", md5)


# University of Rochester room impulse response dataset (Rutowski, DiPassio, Thompson, Heilemann
# and Bocko, CC BY 4.0): fourteen rooms, each with a loudspeaker in two corners and one
# measurement microphone at three places for each, a mono file for each, normalised to its direct
# sound. Room 13's files for its second loudspeaker are those for its first again.
def rochester (room, speaker, mic, md5):
    folder = {"2a": "Room002/withoutWindows"}.get (room, f"Room{room:0>3}")
    return ("https://ndownloader.figshare.com/files/48711175"
            f"#{folder}/Room{room}_IRwavs/Room{room}_Speak{speaker}_Mic{mic}.wav#{md5}")


# How its loudspeaker colours a room, in dB by frequency: the level the reverberation starts
# from, which in a room is the power the loudspeaker gave out over the room's size, in third
# octaves, the middle of the five largest rooms. From 500 Hz to 6 kHz they agree within 0.8 dB, and
# with the maker's own chart, which comes with the recordings. It stood in the rooms' corners,
# whose three surfaces give up to 9 dB more of the low notes than the open floor other spaces were
# played from: that is taken out too, below 100 Hz and less and less up to 400 Hz.
ROCHESTER_SPEAKER = ((50, 7.0), (63, 12.0), (100, 12.0), (125, 10.0), (160, 7.5), (200, 6.5), (250, 4.5), (315, 2.5), (400, 0.0),
                     (500, 3.0), (630, 1.0), (800, -0.5), (1250, -2.0), (1600, -1.5), (2000, 0.0), (3150, -0.5), (4000, 1.0),
                     (6300, 2.3), (12700, 2.0), (16000, -5.5))

# Room 3 and most of room 8 were recorded with something duller: the middle of the two rooms, held
# above 12.7 kHz.
ROCHESTER_DULL = ((63, -1.0), (80, 3.5), (100, 5.0), (125, 6.5), (160, 2.0), (200, -1.0), (250, -2.0), (315, 0.5), (400, 3.0),
                  (500, 2.5), (630, 1.0), (1000, -0.5), (1600, 0.5), (2000, 1.5), (2500, -3.5), (3150, -3.0), (4000, 1.5), (5000, 2.0),
                  (6300, -1.0), (8000, -6.0), (10000, -10.0), (12700, -15.0))


# IR64-CAR (Lopez-Ballester, Greco, Roger, Lopez, Ferri and Cobos, CC BY 4.0, in the zip too):
# the 64 capsules of a spherical microphone in the middle of a parked car's cabin, at ear height,
# its doors and windows shut, and a loudspeaker in the open 1.5 m from the car in eight
# directions, by azimuth. Its readme doesn't say which way that goes round: 0 is taken for
# straight ahead and 90 for the left (in a car, the other side would hardly differ).
def car (azimuth, md5):
    return zenodo (15168578, "dataset.zip", f"IR64CAR_{azimuth}.wav", md5)


# Stage positions (MAIR guide, Fig. 2): S3 and S6 are front-row speakers either
# side of centre, S10 and S13 the far corners of the back row.
SOURCES = {
    "stpauls-ortf":   {"left": pair ("MainArrays/2ch_ORTF", "Main_ORTF", "S03"),
                       "right": pair ("MainArrays/2ch_ORTF", "Main_ORTF", "S06")},
    "stpauls-spaced": {"left": pair ("MainArrays/2ch_AB", "Main_AB", "S03"),
                       "right": pair ("MainArrays/2ch_AB", "Main_AB", "S06")},
    "stpauls-decca":  {"left": decca ("S03"), "right": decca ("S06")},
    "stpauls-back":   {"left": decca ("S10"), "right": decca ("S13")},
    "stpauls-hall":   {"stereo": [mair ("AmbienceArrays/Hamasaki06", "Amb_Hamasaki06", "M01", "S01", "FL"),
                                  mair ("AmbienceArrays/Hamasaki06", "Amb_Hamasaki06", "M02", "S01", "FR")]},
    # The same hall in B-format, so it has spot mics: 4 m from the stage, beside the arrays above.
    "stpauls-pair":   {"bformat": hall_grid ("C4m.wav", "e8f78eeed0c95a42e4730c44164834cd"), "acn": 4, "quieten": (3.6, 4.7)},

    # OpenAIR. B-format files are FuMa order (W, X, Y, Z); the level of W against
    # X, Y and Z is taken from each file's diffuse tail, since it differs between captures.
    "york-jacklyons":   {"bformat": openair ("6ccd87a8-e38a-dffa-f841-ad819f2902af", "788d24a04159d58191f62ae9b892f31b",
                                             "jack_lyons_concert_hall_university_york__b-format__rir_jack_lyons_lp1_96k.wav")},
    "spokane-club":     {"file": openair ("0baca816-1949-ec24-cd66-4183e6a6299b", "4e36d3a2ede9bdefbf079e88078e1911",
                                          "spokane_womans_club__stereo__spokane_womans_club_ir.wav")},
    "york-dixon":       {"bformat": openair ("48c5bb02-fa78-77d9-3646-7ea6409eaa88", "e8bbf8875b9bcfb858af80a65873e137",
                                             "dixon_studio_theatre_university_york__b-format__r3_rir_bformat.wav")},
    "york-minster":     {"file": openair ("40357e66-0bed-f841-fca2-ec873ade3fac", "3a18b00948747d4e65da8040e6f250aa",
                                          "york_minster__stereo__minster1_000_ortf_48k.wav")},
    "stalbans-lady":    {"file": openair ("8b50a145-8ea6-8b65-e56b-4f6e832b0011", "1e57722d6edfe8f121ab3f110adb3d45",
                                          "lady_chapel_st_albans_cathedral__stereo__stalbans_a_ortf.wav")},
    "heslington-church": {"bformat": openair ("6cbe6c5e-85ee-e804-46bb-7c75ff30271d", "94d034008a278b088bd9d99424067569",
                                              "heslington_church_vaa_group_2__b-format__impulseresponseheslingtonchurch-001.wav")},
    "york-stmargarets": {"bformat": openair ("fb3eda6c-a67e-604a-8e5c-34af524fa9e5", "c2b8604885f8604b667960150da263ba",
                                             "st_margarets_church_national_centre_early_music__b-format__r13_1st_configuration.wav")},
    "patrington-church": {"file": openair ("0f097c96-9074-a313-0203-159095186f2c", "a7afef7afa5408905153f1e90ce6ebc4",
                                           "st_patricks_church_patrington__stereo__ortf_s3r3.wav")},
    "hamilton-mausoleum": {"file": openair ("17b70ae3-ed3a-e2d6-90ec-8ad1f480345d", "b3c1c717ac2c73cd1cde000cdd6b38ec",
                                            "hamilton_mausoleum__stereo__hm2_000_ortf_48k.wav")},
    "tyndall-monument": {"file": openair ("c7e9714b-325d-bfa8-5545-b02c2d027235", "ca4f84b51afd37402bd37c07fadb7699",
                                          "tyndall_bruce_monument__stereo__tyndall_bruce_ortf.wav")},
    "york-stairwell":   {"file": openair ("2f7a08d5-1b3d-448c-4fb7-bf68edbc65d4", "920461d9539fff09b46bfffc8a869f67",
                                          "spring_lane_building_university_york__stereo__stairwell_ir_stereo_trimmed.wav")},
    "terrys-warehouse": {"file": openair ("cdd2f994-7f8a-a496-880a-ffca36c20384", "5a0d4a34464ac2fbbcc1924f9348b9f1",
                                          "terrys_factory_warehouse__stereo__terrys_warehouse_stereo.wav")},
    "terrys-typing":    {"file": openair ("176e47f1-470c-277a-ad8f-1da90f664932", "7b55773284393ebf5dd03efea312bc60",
                                          "terrys_typing_room__stereo__terrys_typing_ortf.wav")},
    "r1-reactor":       {"file": openair ("c0caa95a-76a0-e477-b6b2-1facbce061fc", "422deb49e20926f742dc1db95ea6cd5e",
                                          "r1_nuclear_reactor_hall__stereo__r1_ortf-48k.wav")},

    # Rooms. Genesis 6: the microphone faces the drum kit, measured from where each
    # drum stands; the ride (to the microphone's left, from the direct sound's
    # direction) and the hi-hat (to its right) make true stereo. Guildhall: receiver 1,
    # in the public pews, with sources 2 and 3 on either side of the council pews
    # (left and right, from the direct sound's direction).
    "york-genesis-studio": {"left_bformat": openair ("91e300e3-a5e8-72bf-3564-1dbc3e286675", "466495b6262ff0b9ef4e1fe98ec59a7c",
                                                     "genesis_6_studio_live_room_drum_set__b-format__ride_ir.wav"),
                            "right_bformat": openair ("58722005-382f-ea68-065d-b48afd504967", "6c24e5929af2be69e5e0ecc30235cfd2",
                                                      "genesis_6_studio_live_room_drum_set__b-format__hh_ir.wav")},
    "elveden-smoking-room": {"file": openair ("32dd5b26-8785-cfc5-0875-a85cc8f4f8ba", "17ca5ee736c2812a6c432e562d0287c0",
                                              "elveden_hall_suffolk_england__stereo__18a_smoking_room.wav"),
                             "seconds": 1.5},
    "york-guildhall":   {"left_bformat": openair ("bb62ac94-2cbd-7d5e-3247-503c92d0373b", "2c870d83f16a25e77139f51828e87a54",
                                                  "york_guildhall_council_chamber__b-format__councilchamber_s2_r1_ir_1_96000.wav"),
                         "right_bformat": openair ("9d7aa0c8-d4cb-1792-8804-1f2e5378bc9b", "1036cdb1d51d5f610389d318599d278c",
                                                   "york_guildhall_council_chamber__b-format__councilchamber_s3_r1_ir_1_96000.wav")},

    # Odd spaces and open air. Where OpenAIR has a response made with one loudspeaker
    # and one made with an array of two or four pointing different ways (to come
    # closer to an omni source), the array's is used.
    "edinburgh-tunnel": {"bformat": openair ("3deb645b-c18d-609a-302e-34bf9118fbd6", "4e28663cd85e48d9f9eeee3e9d4aa73b",
                                             "innocent_railway_tunnel__b-format__middle_tunnel_4way_bformat.wav")},
    "gillheads-mine":   {"bformat": openair ("2b7a3aa5-26e0-59ee-4c5b-9ba395cd25d3", "4aff9f69f241b6c3e91dcb67a86e0125",
                                             "gill_heads_mine__b-format__mine_site2_2way_bformat.wav"),
                         "seconds": 2.5},
    "hoffmann-kiln":    {"bformat": openair ("64adfe47-790d-11fd-8452-e5c284e8516b", "90e1197aca514fc9f79ededb77e90e6d",
                                             "hoffmann_lime_kiln_langcliffeuk__b-format__ir_p2.wav")},
    "newgrange":        {"bformat": openair ("96812303-b2d1-bca0-f07b-20223e1c768c", "dab6841cd1991af3f0e5430321adba42",
                                             "newgrange__b-format__newgrange_s1r1.wav")},
    "york-sports-hall": {"file": openair ("512cb966-2ba4-9c45-bfcf-3e4563ee9b3c", "2b725b94e9e1f9a6cc782a7f2d9bcb9b",
                                          "sports_centre_university_york__stereo__sportscentre_ortf.wav")},
    "falkland-tennis-court": {"file": openair ("a803eb1d-2c85-d831-65a5-1ae6222e66bb", "99633af8a825809da96a308745bbc154",
                                               "falkland_palace_royal_tennis_court__stereo__falkland_tennis_court_ortf.wav")},
    "york-alcuin-courtyard": {"bformat": openair ("b4ad5e35-4737-157f-a6f9-349c03295c44", "ff194ab86994cc1f374f143d4df6b13a",
                                                  "alcuin_college_university_york__b-format__alcuin_s2r1_bformat.wav")},
    "trollers-gill":    {"bformat": openair ("a85a85b5-3b73-0c18-a35f-d10c7725e2ee", "76522c55005d74d18ace256993bfaf2a",
                                             "trollers_gill__b-format__dales_site2_4way_bformat.wav")},

    # AIR: the dummy head at the third position, turned so the source is 45 degrees to
    # its left (azimuth 45: the left ear hears it first and 12 dB louder) and to its
    # right (azimuth 135). The 16-bit copies end in digital silence, so their last
    # stretch is faded out.
    "aachen-aula":      {"left_file": air ("4fc1b220-9f80-13fd-afa4-9fb4bdcc92e8", "05b833aa0b0b60c7378ad082fc711c14",
                                           "air_binaural_aula_carolina_1_3_45_3.wav"),
                         "right_file": air ("13589139-f0c4-23b7-2ac0-b8a940f40060", "990c198b98f807a46051795a2a612dfd",
                                            "air_binaural_aula_carolina_1_3_135_3.wav"),
                         "fadeTail": True},

    # AIR office and lecture room: the dummy head with the source straight ahead
    # (azimuth 90), 3 m away in the office and 7.1 m in the lecture room.
    "aachen-office":    {"file": air ("0481688a-18a1-d6b9-ea88-056d539ce8c3", "2e3d11c458cef4fcfabd238c3b289e02",
                                      "air_binaural_office_1_3.wav"),
                         "fadeTail": True},
    "aachen-lecture":   {"file": air ("7e0ce2f1-3ef0-c82a-bf45-c8f8ec06537e", "f8852be5af780f85f4035ef2c04a89ca",
                                      "air_binaural_lecture_1_4.wav"),
                         "fadeTail": True},

    # Detmold. Konzerthaus (set C): a dummy head in the hall with a pair of the
    # loudspeaker orchestra's sources, the front pair 4 m apart or the outer pair 8 m
    # apart (set C has no enhancement system switched in). Brahmssaal and
    # Sommertheater (set A): one source on stage, the dummy head in the audience.
    "detmold-konzerthaus": {"left_file": detmold ("SetC_DenseKH_LSOrchestra/Data/DummyHead/S2R126.wav", "37e1178b94209c258ae803249bc99811"),
                            "right_file": detmold ("SetC_DenseKH_LSOrchestra/Data/DummyHead/S3R126.wav", "4976eaad6462b22435e68fdeecdac6c5")},
    "detmold-konzerthaus-mid": {"left_file": detmold ("SetC_DenseKH_LSOrchestra/Data/DummyHead/S1R285.wav", "5134548da027abb5d76a246857f630cc"),
                                "right_file": detmold ("SetC_DenseKH_LSOrchestra/Data/DummyHead/S4R285.wav", "dc61af0e8d39809412184e70c7deb905")},
    "detmold-brahmssaal": {"file": detmold ("SetA_SingleSources/Data/Brahmssaal/DummyHead/C1S1R5.wav", "9951f172c262a13bad84e3c201d12c1e")},
    "detmold-sommertheater": {"file": detmold ("SetA_SingleSources/Data/SommerTheater/DummyHead/C1S1R3.wav", "380e8df6fa08501667a2ceca3bda9b19")},

    # ARVERIR: row 4, seat 10, with the first violin's loudspeaker (S1, on the
    # listener's left) and the cello's (S4, on the right). The pair faces the omni
    # source S0 at the centre of the stage, which is the origin of the positions.
    "arvedi-auditorium": {"left_array": arvedi ("rirs/rir-S1-A410.wav", "1d7091c2153f6ffba00c484f373b131c"),
                          "right_array": arvedi ("rirs/rir-S4-A410.wav", "b0150eeb1f6f649571180b3318266573"),
                          "positions": arvedi ("pos_receivers.csv", "ebd6388f15a811fa4feefc66e982ebb6"),
                          "receiver": "A410"},

    # ChurchIR: the omni at the left and right positions of row 5 (about 5 m apart,
    # from the arrival times), with the left and right sources.
    "cremona-church": {"left": [church ("SL_ML_OMNI_5.wav", "0e22d406ec2d0415453a650dc0760282"),
                                church ("SL_MR_OMNI_5.wav", "cb0469cb94339ddb40540318756baa8f")],
                       "right": [church ("SR_ML_OMNI_5.wav", "1af1a1b428c0d0cfae916675532a13e3"),
                                 church ("SR_MR_OMNI_5.wav", "3780a31540bb6ccd68432592aeade93c")],
                       "trim": True,
                       # The spherical microphone at the centre of row 5, between that
                       # pair, each side with the omni at the same spot to match its tone.
                       "left_sphere": [church ("SL_MC_???_5.wav", "21eda169569c0107cb842ce09d387237", "???/"),
                                       church ("SL_MC_OMNI_5.wav", "2bc83ac3ead2a2b5310e120de4a1168e")],
                       "right_sphere": [church ("SR_MC_???_5.wav", "7cb1dfa2017a20839744734ab39bdc52", "???/"),
                                        church ("SR_MC_OMNI_5.wav", "42638f1d88f7f5f7df1a3b23a279c01b")],
                       "positions": church ("pos.csv", "73e6deb2fbd13d085d72dc7521f603e5", ""),
                       "receiver": "MC_5"},

    # WDR: the stereo pairs in the large (CHL) and small (CHS) studios, with the
    # omni source at the centre of the stage (SBC).
    "wdr-large-ortf": {"file": wdr ("CHL_MIC_ORTF_MK4-SBC.wav", "53ceb6d244cfff8b6edb8afe786d6ef8")},
    "wdr-large-ab":   {"file": wdr ("CHL_MIC_LargeAB_MK2-SBC.wav", "5fb7189719e0c6f13f8525e851d2e6a3")},
    "wdr-small-ortf": {"file": wdr ("CHS_MIC_ORTF_MK4-SBC.wav", "2a8f8a3b428ba382105dbe57579d0ae2")},

    # St Nicholas Chapel: receiver 3 in the main hall, 6.5 m from source 1. The
    # microphone faced away from the source (its direct sound arrives from 110 degrees
    # to the left), so the pair is turned to face it.
    "aachen-stnicholas": {"bformat": nicholas ("Nikolauskapelle_Source1_BRIR/S1-Do_R3.wav", "29d4264bb46ab2f0b890b3627571fcf9"),
                          "turn": 110},

    # Maida Vale: the 6DOF/3DOF grids (the ISO 3382 sets are not meant for listening),
    # the first order of each third-order response, the loudspeaker facing north. MV4:
    # receiver OA-03 in front of the performance area, source PA-19 4 m away. MV5:
    # receiver PA-01, source PA-7B 4.2 m away. Both arrays faced away from the source
    # (it arrives from about 170 and -160 degrees), so each pair is turned to face it.
    "maida-vale-4": {"bformat": maida_vale ("MV4", "MV4/AS2/AS2/TOA/MV4_AS2_*_R_OA-03_S_PA-19_N_3OA.wav", "54a613fa19641460e3651886a3408f35"),
                     "acn": 16, "turn": 170},
    "maida-vale-5": {"bformat": maida_vale ("MV5", "MV5/AS1/AS1/TOA/MV5_AS1_*_R_PA-01_S_PA-7B_N_3OA.wav", "a49759e0d40c6fb32d9ae3a72d806275"),
                     "acn": 16, "turn": -160},

    # Sant Climent de Taüll: receiver 4, the farthest from source 1, the
    # array already facing it.
    "taull-climent": {"bformat": taull ("Source1_Receiver4.wav", "d3753b6ba132089ad8491691d2be88e7")},

    # Motus: the first order of the fourth-order response from source 1, 1.6 m in
    # front of the array, in the bare room (configuration 1) and with carpet, shelves,
    # containers and absorbers in it (configuration 20).
    "motus-bare": {"bformat": motus ("0001", "632d6639919297c4218a60cf2f355da6"), "acn": 25},
    "motus-furnished": {"bformat": motus ("0020", "4b486755b0c443fdbaab5fb876d009dc"), "acn": 25},

    # RSoANU studio: receiver 06x03y, 2.5 m from source 2 in the middle of the room.
    # The microphone's front pointed about 90 degrees left of the room's x axis (the
    # direct sound arrives from 89 degrees with the felt and 86 with the wood), so each
    # pair is turned to face the source.
    "anu-studio-felt": {"bformat": anu ("Felt", "RIR_S2_R06x03y.wav", "a8fd2db75d42e8c53a4e9d5967e2502d"), "turn": 89},
    "anu-studio-wood": {"bformat": anu ("Wood", "RIR_S2_R06x03y.wav", "a4195da3419319f50c0ec34e353c922c"), "turn": 86},

    # TH Köln's Audimax: the sphere at P1, 10.7 m from the stage on the raked seating,
    # with the left and right loudspeakers (4.35 m either side of the centre), each
    # toned to the omni at P1. The sphere faced about 5 degrees left of the stage's
    # centre (from the direct sound of the two), so it is turned back.
    "thk-audimax": {"left_sofa": [thk ("DRIR_Audimax_LSL_SMA_P1_lbdv2702.sofa", "501d489742f63ba8e7e82924903391c3"),
                                  thk ("Omni_ir_*_Audimax_LSL_P1.wav", "bb5e3ae7cac168dbe6a0aee0ca3e66b6")],
                    "right_sofa": [thk ("DRIR_Audimax_LSR_SMA_P1_lbdv2702.sofa", "b1ef587da62353dfc5f8bf2c54c49b34"),
                                   thk ("Omni_ir_*_Audimax_LSR_P1.wav", "9324e1b89e1ac79deda2c7ba47320f18")],
                    "turn": -5},

    # TH Köln's classroom: the sphere at P1, 4.4 m from the loudspeakers at the front,
    # with the left and right ones, each toned to the omni at P1. The two arrive from
    # 21 degrees either side, so the sphere faced the front.
    "thk-classroom": {"left_sofa": [thk ("DRIR_Classroom_LSL_SMA_P1_lbdv2702.sofa", "2c5b7e8377284f9f28cfb5fa065abb09"),
                                    thk ("Omni_ir_*_Classroom_LSL_P1.wav", "e1a0c56278126dd8a4f0726175e75295")],
                      "right_sofa": [thk ("DRIR_Classroom_LSR_SMA_P1_lbdv2702.sofa", "7823769e824d6697bf50e018f4f4014e"),
                                     thk ("Omni_ir_*_Classroom_LSR_P1.wav", "130287ded0e698bfe8e7ec0524675ea9")]},

    # Published after a release (library/newer.json): the main stair hall of Otakaari 5,
    # terrazzo and glass over two floors, the loudspeaker 3 m ahead of the probe.
    "otakaari-stair-hall": {"probe": ok5 ("main_stairway_second_floor", "34bc260aa3093630b2cb7f02103c5c97"), "source": 2,
                            "seconds": 1.5},

    # More of Otakaari 5, each from its farthest loudspeaker (3 m, 8 m in the lecture
    # hall, 1.5 m in the washroom), each band's decay carried on below the background
    # noise and cut about 60 dB down or more.
    "otakaari-stairwell": {"probe": ok5 ("stairway_second_floor", "eba9460499e58f8a16ab3b37b413a4af"), "source": 2,
                           "quieten": True, "seconds": 3.5},
    "otakaari-corridor": {"probe": ok5 ("corridor_second_floor", "d58b1ba18dfbba300f4d4f473e0f0e0b"), "source": 2,
                          "quieten": True, "seconds": 2.6},
    "otakaari-lecture-hall": {"probe": ok5 ("jeti_lecture_hall", "d9f8ebf3dec550dfd57fa675fe049282"), "source": 5,
                              "quieten": True, "seconds": 1.7},
    "otakaari-lecture-room": {"probe": ok5 ("karjalainen_lecture_room", "1709ac73c8df00378a3c06689ba38bd3"), "source": 2,
                              "quieten": True, "seconds": 2.0},
    "otakaari-washroom": {"probe": ok5 ("toilet_second_floor", "9820b0f23631d4ca2d4a940a6dcd4f2c"), "source": 0,
                          "quieten": True, "seconds": 2.6},

    # The ancient theatre of Tyndaris: two seats of the front row about 9 m apart, the
    # source 16.7 and 16.2 m away in the orchestra. Facing the stage, R6 is on the left.
    "tyndaris-theatre": {"stereo": [tyndaris ("S1_R6_dodecahedron.wav", "70937eaa3c7c7189d204c5c7831bb6f7"),
                                    tyndaris ("S1_R9_dodecahedron.wav", "0b1c39ce0b0dc86d41f960fbdea37d11")],
                         "quieten": (1.5, 2.7), "seconds": 1.3},

    # The hallway of TU Ilmenau's Kirchhoff building, the loudspeaker inside each time:
    # the centre omnis of two positions a metre apart, side by side 3 m from it (facing
    # it, y 2.20 is on the left), and one behind the other 2.7 and 3.7 m outside the open
    # door, out of its sight.
    "ilmenau-hallway": {"omnis": [ilmenau ("02_K-West-Indoor-Outdoor_0.95X_2.20Y", "e592ed1def9d9fec8845abc978ce72eb"),
                                  ilmenau ("00_K-West-Indoor-Outdoor_0.95X_3.20Y", "4bd2f231fbbb7d5f3962e77ee7c1bf31")],
                        "source": 0, "receiver": 6, "quieten": (2.5, 2.9), "seconds": 2.9},
    "ilmenau-doorway": {"omnis": [ilmenau ("25_K-West-Indoor-Outdoor_0.95X_-2.70Y", "98a0fba9c9af52a52e57c05fe6963172"),
                                  ilmenau ("27_K-West-Indoor-Outdoor_0.95X_-3.70Y", "ff102131f7809d23404953c0e10f5f42")],
                        "source": 0, "receiver": 6, "quieten": (2.5, 2.9), "seconds": 2.9},

    # AIRCHIVE's crypt of Salzburg Cathedral: the main room from two set-ups of the
    # loudspeaker and the recorder, the room beside it, and a balloon burst at the entrance.
    "salzburg-crypt": {"pairs": [airchive ("DK_IR_SWP_01", "542c8bec266c6c19768a521fb4a379e6"),
                                 airchive ("DK_IR_SWP_02", "ff0b2d3329e074e9680bdb09f2bf8092")],
                       "side": 9, "quieten": (2.6, 3.9), "seconds": 2.5},
    "salzburg-crypt-side": {"pairs": [airchive ("DK_IR_SWP_05", "3fa04e8490e2ba1e8185f0eb73458a8a")],
                            "side": 9, "quieten": (3.0, 3.9), "seconds": 3.6},
    "salzburg-crypt-entrance": {"pairs": [airchive ("DK_IR_BAL_05", "ec6a6074e76f610aaa61398a190f43d6")],
                                "side": 9, "burst": AIRCHIVE_BURST, "strays": [[(0.61, 0.70), (1.16, 1.34)]],
                                "quieten": (2.6, 3.9), "seconds": 2.5},

    # Its entrance hall of Schloss Frohnburg: the loudspeaker on a table, from two of the
    # sweeps the dataset calls one set-up (they are not: their first reflections differ, while
    # 1 and 5, and 2 to 4, match), and two bursts at the far end, at the glass porch and beside it.
    "frohnburg-hall": {"pairs": [airchive ("FB_IR_SWP_05", "3fc6467ec60ddd9d7e42dae83815d214"),
                                 airchive ("FB_IR_SWP_02", "8a5bbeb187c41d419822618f295c96e5")],
                       "side": 9, "quieten": (5.2, 6.9), "seconds": 5.5},
    "frohnburg-hall-far": {"pairs": [airchive ("FB_IR_BAL_01", "d4a2bb289be173a34e2debbe9858b159"),
                                     airchive ("FB_IR_BAL_03", "7286cf1152fc17099c90482e1ebc0617")],
                           "side": 9, "burst": AIRCHIVE_BURST, "strays": [[], [(1.39, 1.85)]],
                           "quieten": (5.2, 6.9), "seconds": 5.5},

    # Its railway tunnel, 21 m long and open at both ends: two bursts, the first
    # nearer the pair's left, the second nearer its right.
    "scharfling-tunnel": {"pairs": [airchive ("TN_IR_BAL_02", "64f9ad7a0ef1f80e7e2984e801b15220"),
                                    airchive ("TN_IR_BAL_03", "88cf956b9a4bf36a8ed621574549c326")],
                          "side": 9, "burst": AIRCHIVE_BURST, "strays": [[(0.25, 0.34)], [(0.39, 0.51), (0.66, 0.94)]],
                          "quieten": (1.3, 1.72), "seconds": 1.8},

    # Sonic Palimpsest: Chatham Historic Dockyard. The ropery, the yarn store and the covered
    # slip were measured with sweeps. The ropery's stereo was decoded by its makers from an
    # Ambisonic microphone, and its file ends mid-tail. The slip's files were faded out from
    # 1.5 to 2 s on, while its low notes still rang: the fade is undone first.
    "chatham-ropery": {"file": palimpsest ("01 Ropery/01-Ropery-*-Stereo-BURST.wav", "5880e539474893be1129cd808c451240"),
                       "fadeTail": True},
    "chatham-yarn-store": {"file": palimpsest ("02 Tarred Yarn Store/02-TYS-D*BURST.wav", "6a5047d44c76a5dfa0d38211b1c52c82")},
    "chatham-slip": {"file": palimpsest ("03 Number 3 Covered Slip/03b-?3Ground-D*-BURST.wav", "d2219c724bb0f82a1c509a7af04a2c88"),
                     "faded": ((0.6, 1.4), 40.0), "quieten": (4.2, 4.9), "lowest": 125},
    "chatham-slip-upper": {"file": palimpsest ("03 Number 3 Covered Slip/03a-?3Mezz-*-MidSpace-BURST.wav", "a6bbd0a541f611e952fc1aa87f38ccce"),
                           "faded": ((1.0, 1.7),), "quieten": (3.1, 3.7), "lowest": 125},
    "chatham-slip-upper-far": {"file": palimpsest ("03 Number 3 Covered Slip/03a-?3Mezz-*-Distant-BURST.wav", "acc5fbba86da3d9c736eae0dbd4764ee"),
                               "faded": ((0.8, 1.7),), "quieten": (3.2, 3.9), "lowest": 125},

    # Its bursts. In the two ships only the omnis were used, and their recorder's limiter held
    # the start of every burst down. How far, and for how long, is worked out from the sound
    # itself: the straight line of the decay after it, carried back, stands above the recording
    # by nearly the same amount in every octave from 500 Hz to 14 kHz, falling in a straight
    # line. (Where the cardioids heard the same bursts cleanly, in the house and the shelter,
    # that brings the omnis' first 100 ms to within about 3 dB of them.) The destroyer's messes
    # were each heard from two bursts, one nearer either side.
    "chatham-destroyer-rear": {"pairs": [palimpsest ("04_Cavalier/04a-Cavalier_RearMess01-*-BURST.wav", "513a2b11c0dd7d7f5cc2ed2d40d2ddf8"),
                                         palimpsest ("04_Cavalier/04a-Cavalier_RearMess02-*-BURST.wav", "0aef6e1d381bfab14a71281d99e89299")],
                               "burst": PALIMPSEST_OMNIS, "limited": [(15.5, 0.12), (27.0, 0.23)], "strays": [[(0.53, 0.68)], []],
                               "quieten": [(0.95, 1.15), (1.1, 1.38)], "lowest": 100},
    "chatham-destroyer-front": {"pairs": [palimpsest ("04_Cavalier/04b-Cavalier_FrontMess02-*-BURST.wav", "d832155382a8f9d8e2a18df906353f8b"),
                                          palimpsest ("04_Cavalier/04b-Cavalier_FrontMess01-*-BURST.wav", "71bc1ef0a7ad6b57b8a59d8b993200b6")],
                                "burst": PALIMPSEST_OMNIS, "limited": [(23.5, 0.16), (25.0, 0.145)], "strays": [[(0.52, 0.72)], [(0.67, 0.92)]],
                                "quieten": [(0.72, 0.8), (0.9, 1.0)], "lowest": 100},
    "chatham-submarine-front": {"pairs": [palimpsest ("05_Ocelot/05a_Ocelot_Front-*-BURST.wav", "2410daf14fde71c4f579953f22adde8e")],
                                "burst": PALIMPSEST_OMNIS, "limited": [(14.5, 0.075)], "strays": [[(0.42, 0.57)]], "quieten": (1.1, 1.5), "lowest": 100},
    "chatham-submarine-rear": {"pairs": [palimpsest ("05_Ocelot/05b_Ocelot_Rear-*-BURST.wav", "f0867b60ff987b75476a146c40c7c200")],
                               "burst": PALIMPSEST_OMNIS, "limited": [(18.5, 0.085)], "quieten": (1.5, 2.2), "lowest": 100},

    # The Commissioner's House, from the cardioids. The two sets of files give the same bursts
    # different names; the omnis' names are used, because the photographs agree with them (the
    # cellar low and full of beams and shelves, the billiard room high and bare).
    "chatham-house-landing": {"pairs": [palimpsest ("06_Commissioners_House/K*/06f-*.wav", "9ac92dbe4862cc23e4cf597fb6f01ee7")],
                              "burst": PALIMPSEST_CARDIOIDS, "quieten": (1.4, 1.58), "lowest": 100},
    "chatham-house-drawing-room": {"pairs": [palimpsest ("06_Commissioners_House/K*/06c-*.wav", "e189314922bc32ace90522763a1bd6d4")],
                                   "burst": PALIMPSEST_CARDIOIDS, "strays": [[(0.62, 0.9)]], "quieten": (0.9, 1.08), "lowest": 100},
    "chatham-house-billiard-room": {"pairs": [palimpsest ("06_Commissioners_House/K*/06a-*.wav", "9be953f2260c0c045bbfe8959885bfc0")],
                                    "burst": PALIMPSEST_CARDIOIDS, "strays": [[(1.05, 1.28)]], "quieten": (1.25, 1.55), "lowest": 100},
    "chatham-house-cellar": {"pairs": [palimpsest ("06_Commissioners_House/K*/06b-*.wav", "038f51f9d23c26ad3f9416262a2966f1")],
                             "burst": PALIMPSEST_CARDIOIDS, "quieten": (0.48, 0.6), "lowest": 100},

    # The air raid shelter, from the cardioids: the burst in its centre, and those at its front
    # and its rear, a little to the pair's left and right.
    "chatham-shelter": {"pairs": [palimpsest ("07_Air_Raid_Shelter/07-K*/07a-*.wav", "2c95f3fdee91c435a2aadca78b11fa72")],
                        "burst": PALIMPSEST_CARDIOIDS, "quieten": (2.4, 3.3), "lowest": 100},
    "chatham-shelter-ends": {"pairs": [palimpsest ("07_Air_Raid_Shelter/07-K*/07c-*.wav", "727d7ea6619cc7ce01ab5e77f0ceab6e"),
                                       palimpsest ("07_Air_Raid_Shelter/07-K*/07b-*.wav", "f89d53e3dc8327152eeb76e1ef5c53dc")],
                             "burst": PALIMPSEST_CARDIOIDS, "strays": [[(0.83, 0.98), (1.02, 1.38)], [(0.52, 0.68), (1.1, 1.25)]],
                             "quieten": [(1.5, 1.85), (1.7, 2.2)], "lowest": 100},

    # Musical Theatre in Gdynia: the middle of the amphitheatre's front, of the stalls and of
    # the first balcony. The recordings are clipped in the sweep's low notes, which sweeps.py
    # puts right. While the sweep was at its loudest, around 400 Hz, X, Y and Z also picked up a
    # rumble under 100 Hz that W did not ("rumble"), and their highs lean to the right
    # ("straighten"). The last of the tail is under the hall's own noise in the high notes
    # ("quieten").
    "gdynia-theatre": {"bformat": gdynia (30, "4f056f33b63573f12e8184a01b082de1"),
                       "acn": 36, "swept": GDYNIA_SWEEP, "speaker": GDYNIA_SPEAKER,
                       "straighten": True, "rumble": 200, "quieten": (1.5, 2.6)},
    "gdynia-theatre-stalls": {"bformat": gdynia (27, "9f12c65ff261a1700e2fcaaa7635a263"),
                              "acn": 36, "swept": GDYNIA_SWEEP, "speaker": GDYNIA_SPEAKER,
                              "straighten": True, "rumble": 200, "quieten": (1.5, 2.6)},
    "gdynia-theatre-balcony": {"bformat": gdynia (15, "5da6c4d12ef92b72d62c98561d60e3bd"),
                               "acn": 36, "swept": GDYNIA_SWEEP, "speaker": GDYNIA_SPEAKER,
                               "straighten": True, "rumble": 200, "quieten": (1.5, 2.6)},

    # University of Rochester: for each loudspeaker, two of the places it was heard at, left and
    # right, chosen so the two stand about as far from it, the nearer one on its own side. The
    # files end two seconds after the direct sound: in the rotunda that is long before the hall has
    # died away, so its file is kept whole. Room 8's first two for its first loudspeaker
    # are nearly one recording, and made with the equipment of the other rooms.
    "rochester-mixing": {"places": [rochester ("2a", 1, 1, "843447dbc179147127f4f93584a2c7a8"),
                                    rochester ("2a", 1, 3, "f001afbc76ff3a6812e42fd503cdb9cf"),
                                    rochester ("2a", 2, 3, "c9f65f1c480a7b11aab126aaebfe6e22"),
                                    rochester ("2a", 2, 2, "c2dc885d3d50eb2a79d9a132f5b7e702")],
                         "speaker": ROCHESTER_SPEAKER},
    "rochester-control": {"places": [rochester ("4", 1, 1, "bffa0e8b9f9d5ca0612505bd9b978d4a"),
                                     rochester ("4", 1, 2, "8a3bfd3856f8c29c663f86f583e7db0b"),
                                     rochester ("4", 2, 3, "c5d3203abe9a35d75d3a3ed2d6091391"),
                                     rochester ("4", 2, 1, "91d1e48e7eaac747f6c6dd8d018fe97a")],
                          "speaker": ROCHESTER_SPEAKER},
    "rochester-live": {"places": [rochester ("6", 1, 1, "925495bad602c4b2fe2201aa0e64f37c"),
                                  rochester ("6", 1, 3, "07f7e1e67421dfa6f5c508b689daf687"),
                                  rochester ("6", 2, 3, "b7a4992edb0a6be9edeee20f1e7b2ad2"),
                                  rochester ("6", 2, 2, "22ea28992df3235a546c374b2041a03c")],
                       "speaker": ROCHESTER_SPEAKER},
    "rochester-live-tall": {"places": [rochester ("8", 1, 1, "33777c9c12198db757e703678e801f23"),
                                       rochester ("8", 1, 3, "a33d455a939082a0b205de2647753376"),
                                       rochester ("8", 2, 1, "9a9dc6d828ead3855b9c5c2961de61dd"),
                                       rochester ("8", 2, 3, "6f95a08e26c251f1af24d9fa5a7c2590")],
                            "speaker": [ROCHESTER_SPEAKER, ROCHESTER_DULL, ROCHESTER_DULL, ROCHESTER_DULL]},
    "rochester-hall": {"places": [rochester ("9", 1, 2, "cad0090772b352babc8632411fb2a709"),
                                  rochester ("9", 1, 1, "3bf9b7bc6cadfa7fca6825329f56e81c"),
                                  rochester ("9", 2, 2, "dddae2608cf9a77b1176277ad18092c5"),
                                  rochester ("9", 2, 3, "bccbbfc88c9aec7e0fb1c9de6cc6c181")],
                       "speaker": ROCHESTER_SPEAKER},
    "rochester-eastman": {"places": [rochester ("11", 1, 1, "a96d2f6dc67ffb6772688d8ff249516d"),
                                     rochester ("11", 1, 2, "5eb5cccf725e1eaae964e8dbee966525"),
                                     rochester ("11", 2, 2, "57e4ab8232148edbfc20d8dbed072d21"),
                                     rochester ("11", 2, 1, "2e1e54953ccca1e4b2e2713c175c7c0c")],
                          "speaker": ROCHESTER_SPEAKER},
    "rochester-chapel": {"places": [rochester ("12", 1, 2, "8ec1a9f2a267cc1a0676e5f33a7f9ec4"),
                                    rochester ("12", 1, 1, "378f0fa6efbb8202c3da7467a4d290ce"),
                                    rochester ("12", 2, 3, "9829454137c8364c14eaee14da94fcc5"),
                                    rochester ("12", 2, 1, "7582d84ed6bee5f0beda554b6b84466a")],
                         "speaker": ROCHESTER_SPEAKER},
    "rochester-atrium": {"places": [rochester ("13", 1, 2, "ebd491a65cf0780d4cef4afe082fd49c"),
                                    rochester ("13", 1, 3, "d758348fef834060c569292e2e4969b4")],
                         "speaker": ROCHESTER_SPEAKER},
    "rochester-rotunda": {"places": [rochester ("14", 1, 2, "c4b6686ceda09c55e4820ee6703b9cad"),
                                     rochester ("14", 1, 3, "7f008994fbf969d31e8e6dacdb0bc27b"),
                                     rochester ("14", 2, 2, "bdff0812967bb2709ab6d35e8abbf061"),
                                     rochester ("14", 2, 1, "8128579ad975e558fbac2cb064120424")],
                          "speaker": ROCHESTER_SPEAKER, "trim": False},

    # The authors' plans give the places. In the Commons the microphone stood in front of the
    # opposition's benches (R5), a loudspeaker before the Speaker's chair (S1) and one across the floor (S2);
    # in Convocation House it stood on the floor (R1), a loudspeaker on the benches to
    # either side (S3, S2). At Holywell the loudspeakers were on the benches either side of the
    # stage (S2, S3) and the microphone in the two far corners (R4, R6) in turn.
    "commons-chamber": {"left_bformat": commons ("modern House of Commons", "IRs w-channel/HoC Position 5 S1-R5.wav", "0f6445912c8f793080224ec1ba94ef20"),
                        "right_bformat": commons ("modern House of Commons", "IRs w-channel/HoC Position 6 S2-R5.wav", "6b56ae55bd17a4cc4bee12c7f0f0b2d1"),
                        "of": [6, 0, 1, 4, 5], "turn": 25, "matched": True, "quieten": (3.0, 4.6)},
    "oxford-convocation": {"left_bformat": commons ("Convocation House", "IRs w-channel/Bodleian_BForm_S3_R1_a.wav", "dcfff122b6d6bbed4c80fabcb5f4d6d5"),
                           "right_bformat": commons ("Convocation House", "IRs w-channel/Bodleian_BForm_S2_R1_a.wav", "84431df8d65cf50d8a37d9a30417eddf"),
                           "turn": 6, "matched": True, "quieten": (3.7, 4.6)},
    "oxford-divinity": {"bformat": commons ("Divinity School", "IR w-channel/Divinity_BForm_S1_R1_a.wav", "2592a4679a1a33a5ae82fbf412a6b7db"),
                        "quieten": (3.7, 4.6), "cut": True},
    "oxford-holywell": {"places": [commons ("Holywell Music Room", "IRs w-channel/Holywell_BForm_S2_R4_1.wav", "599be196acc43271458990c90642272a"),
                                   commons ("Holywell Music Room", "IRs w-channel/Holywell_BForm_S2_R6_1.wav", "d9fad49bf906d5a3d50cb8288ac1a617"),
                                   commons ("Holywell Music Room", "IRs w-channel/Holywell_BForm_S3_R4_1.wav", "01031de20aed339c9752faf064394873"),
                                   commons ("Holywell Music Room", "IRs w-channel/Holywell_BForm_S3_R6_1.wav", "6b3c92b351f90b8134a7b706f7db9eea")]},

    # Inside a closed car, whoever is in it facing the front throughout: heard from outside ahead
    # and behind in true stereo, a loudspeaker 45 degrees to either side, and from its left and right.
    "closed-car": {"car": [car (45, "7fe294bb0d5868e79f75f5b1f7f12e16"), car (315, "aa9e20cb932085bc225df8fa39b7cb3a")]},
    "closed-car-behind": {"car": [car (135, "121b9b690175a7240df7b2b43ed61dc2"), car (225, "de14f61b478508dc94b135cc890cb302")],
                          "behind": True},
    "closed-car-left": {"car": [car (90, "e90d48fadd52f32be71f1eaf717f53c9")]},
    "closed-car-right": {"car": [car (270, "baf2f8b7cb4e99f32b1ee51cbfb40ab7")]},
}


def urls (recipe):
    """Every source file a recipe uses."""
    found = []
    for value in recipe.values():
        if isinstance (value, str) and "://" in value:
            found.append (value)
        elif isinstance (value, list): # not a list of times, as in "strays"
            found.extend (one for one in value if isinstance (one, str))
    return found


def local (source_dir, url):
    if url.count ("#") == 1: # a single file of a Zenodo record, and its MD5
        return source_dir / url.split ("/content#")[0].rsplit ("/", 1)[1].replace ("*", "-")
    name = url.split ("#")[1].replace ("!", "/").replace ("/", "_").replace ("*", "-").replace ("?", "-") if "#" in url else url.rsplit ("/", 1)[1]
    return source_dir / name


def fetch (request, attempts=8):
    """The body of a web request. Zenodo answers 429 when many requests come from one
    address (GitHub's runners share theirs), so busy or failing answers are retried,
    waiting as long as the server asks or twice as long each time."""
    for attempt in range (attempts):
        try:
            with urllib.request.urlopen (request, timeout=300) as response:
                return response.read(), response.headers
        except urllib.error.HTTPError as error:
            if error.code not in (429, 500, 502, 503, 504) or attempt == attempts - 1:
                raise
            wait = error.headers.get ("Retry-After", "")
            time.sleep (min (300, int (wait) if wait.isdigit() else 5 * 2 ** attempt))
        except (urllib.error.URLError, http.client.HTTPException, ConnectionError, TimeoutError):
            if attempt == attempts - 1:
                raise
            time.sleep (5 * 2 ** attempt)


def resolved (address):
    """A Zenodo file address whose name holds a * wildcard (where the real name carries
    the make of a microphone), made into the real address from the record's file list."""
    if "*" not in address:
        return address
    record, name = re.match (r"(.*)/files/(.*)/content$", address).groups()
    files = json.loads (fetch (record)[0])["files"]
    names = [f["key"] for f in files if fnmatch.fnmatchcase (f["key"], name)]
    if len (names) != 1:
        sys.exit (f"{record}: expected one {name}, found {len (names)}")
    return f"{record}/files/{names[0]}/content"


def save (url, target):
    target.write_bytes (fetch (url)[0])


class RemoteFile (io.RawIOBase):
    """A file on a web server, read with HTTP range requests. Each request asks for at
    least a few megabytes and keeps them, so reading many small members of a zip in
    turn takes a few requests rather than thousands (Zenodo limits how many it answers)."""

    block_size = 4 << 20

    def __init__ (self, url):
        self.url, self.pos = resolved (url), 0
        headers = fetch (urllib.request.Request (self.url, headers={"Range": "bytes=0-0"}))[1]
        self.size = int (headers["Content-Range"].split ("/")[1])
        self.block_start, self.block = 0, b""

    def readable (self):
        return True

    def seekable (self):
        return True

    def tell (self):
        return self.pos

    def seek (self, offset, whence=io.SEEK_SET):
        self.pos = {io.SEEK_SET: 0, io.SEEK_CUR: self.pos, io.SEEK_END: self.size}[whence] + offset
        return self.pos

    def readinto (self, buffer):
        end = min (self.size, self.pos + len (buffer))
        if end <= self.pos:
            return 0
        if not (self.block_start <= self.pos and end <= self.block_start + len (self.block)):
            last = min (self.size, self.pos + max (len (buffer), self.block_size)) - 1
            request = urllib.request.Request (self.url, headers={"Range": f"bytes={self.pos}-{last}"})
            self.block_start, self.block = self.pos, fetch (request)[0]
        offset = self.pos - self.block_start
        data = self.block[offset:offset + end - self.pos]
        buffer[:len (data)] = data
        self.pos += len (data)
        return len (data)


def unzip (packed, name, archive):
    """One member of a zip, found by its path (which may hold a * wildcard) or, for the
    audb copies, its file name. Some zip64 archives made on macOS (WDR's) give offsets
    past 4 GB without their top bits; the member's header is then a multiple of 4 GB
    before where it says."""
    members = [m for m in packed.infolist()
               if name in (m.filename, m.filename.rsplit ("/", 1)[-1]) or (any (c in name for c in "*?") and fnmatch.fnmatchcase (m.filename, name))]
    if len (members) != 1:
        sys.exit (f"{archive}: expected one {name}, found {len (members)}")
    info = members[0]
    for wraps in range (4):
        offset = info.header_offset - wraps * 2 ** 32
        if offset < 0:
            break
        packed.fp.seek (offset)
        if packed.fp.read (4) == b"PK\x03\x04":
            info.header_offset = offset
            return packed.read (info)
    sys.exit (f"{archive}: cannot find {name}")


def download (url, target):
    if "#" not in url:
        save (url, target)
        return

    if url.count ("#") == 1:
        address, md5 = url.split ("#")
        save (resolved (address), target)
        if hashlib.md5 (target.read_bytes()).hexdigest() != md5:
            target.unlink()
            sys.exit (f"{target.name}: checksum does not match the one recorded")
        return

    archive, name, md5 = url.split ("#")
    outer, *inner = name.split ("!")
    data = unzip (zipfile.ZipFile (io.BufferedReader (RemoteFile (archive), buffer_size=1 << 20)), outer, archive)
    for member in inner:
        data = unzip (zipfile.ZipFile (io.BytesIO (data)), member, outer)
    if hashlib.md5 (data).hexdigest() != md5:
        sys.exit (f"{name}: checksum does not match the one recorded")
    target.write_bytes (data)


def read (path, channels=1):
    """Decodes an audio file to float64 samples (one row per channel) and its sample rate.
    Files above 48 kHz are resampled to 48 kHz."""
    probe = subprocess.run (["ffprobe", "-v", "error", "-select_streams", "a:0", "-show_entries", "stream=sample_rate,channels",
                             "-of", "json", str (path)], check=True, capture_output=True, text=True)
    stream = json.loads (probe.stdout)["streams"][0]
    if int (stream["channels"]) != channels:
        sys.exit (f"{path}: expected {channels} channels")
    rate = int (stream["sample_rate"])
    resample = []
    if rate > MAX_RATE:
        resample = ["-af", "aresample=resampler=soxr:precision=28", "-ar", str (MAX_RATE)]
        rate = MAX_RATE
    raw = subprocess.run (["ffmpeg", "-v", "error", "-i", str (path), *resample, "-f", "f32le", "-"],
                          check=True, capture_output=True).stdout
    audio = np.frombuffer (raw, dtype="<f4").astype (np.float64).reshape (-1, channels).T
    return (audio[0] if channels == 1 else audio), rate


def stereo_from (paths, source_dir):
    """Left and right from a pair, or from a Decca tree with its centre folded in at -3 dB."""
    signals, rates = zip (*(read (local (source_dir, p)) for p in paths))
    if len (set (rates)) != 1:
        sys.exit ("mixed sample rates in one space")
    n = max (len (s) for s in signals)
    signals = [np.pad (s, (0, n - len (s))) for s in signals]
    left, right = signals[0], signals[1]
    if len (signals) == 3:
        centre = signals[2] * 10 ** (-3 / 20)
        left, right = left + centre, right + centre
    return [left, right], rates[0]


def omni_pair (paths, source, receiver):
    """Left and right from one microphone (receiver) of two SOFA files, the direct
    sound of the later one moved to meet the earlier one's (within 5 ms) and both
    brought to one level, so the source stays in the middle however far each stood."""
    import h5py

    signals, rates = [], []
    for path in paths:
        with h5py.File (path, "r") as sofa:
            rates.append (int (sofa["Data.SamplingRate"][0]))
            signals.append (np.asarray (sofa["Data.IR"][source, receiver], dtype=np.float64))
    if len (set (rates)) != 1:
        sys.exit ("mixed sample rates in one space")
    rate, n = rates[0], min (len (s) for s in signals)
    signals = [s[:n] for s in signals]
    onsets = [int (np.argmax (np.abs (s) > 0.3 * np.max (np.abs (s)))) for s in signals]
    first = max (0, min (onsets) - rate // 200)
    early = [s[first:first + rate // 40] for s in signals]
    size = 2 * len (early[0])
    match = np.fft.irfft (np.fft.rfft (early[1], size) * np.conj (np.fft.rfft (early[0], size)), size)
    reach = rate // 200
    lag = int (np.argmax (np.concatenate ([match[-reach:], match[:reach + 1]]))) - reach
    later = 1 if lag > 0 else 0
    signals[later] = np.concatenate ([signals[later][abs (lag):], np.zeros (abs (lag))])
    level = [np.sqrt (np.sum (s[first:first + rate // 2] ** 2)) for s in signals]
    return [signals[0], signals[1] * level[0] / level[1]], rate


def without_fade (pair, rate, steady, most=30.0):
    """Both sides of a file its makers faded out, with the fade undone as far as "most" dB and
    the rest cut off. Its hiss shows the fade: over 15 kHz there is no reverberation left to
    hear by then, so what the hiss there falls by, from its level in the steady part (from
    and to, in seconds), is what everything was turned down by."""
    n, hop = pair.shape[1], int (0.01 * rate)
    size = 1 << int (np.ceil (np.log2 (2 * n)))
    over = np.fft.irfft (np.fft.rfft (pair, size) * (np.fft.rfftfreq (size, 1 / rate) > 15000.0), size)[:, :n]
    power = np.sum (over ** 2, axis=0)[:n // hop * hop].reshape (-1, hop).mean (axis=1)
    window = np.hanning (23)[1:-1] # over 0.1 s
    level = np.convolve (np.pad (power, 10, mode="edge"), window / np.sum (window), mode="valid")
    first, last = (int (at * rate / hop) for at in steady)
    down = 10 * np.log10 (level / np.mean (power[first:last]) + 1e-12)
    down[:last] = 0.0
    down = np.minimum.accumulate (np.minimum (down, 0.0)) # a fade out never comes back up
    down[down > -0.5] = 0.0
    gain = 10 ** (-np.interp (np.arange (n), (np.arange (len (down)) + 0.5) * hop, down) / 20)
    return (pair * gain)[:, gain < 10 ** (most / 20)]


def without_limiter (pair, rate, lift, seconds):
    """Both sides of a response whose start the recorder's limiter held down, given its level
    back: "lift" dB at the direct sound, falling in a straight line to nothing "seconds" after
    it (a limiter that holds a dying sound to one level lets go at the rate it dies away)."""
    loudest = np.max (np.abs (pair), axis=0)
    after = (np.arange (len (loudest)) - int (np.argmax (loudest > 0.3 * np.max (loudest)))) / rate
    return pair * 10 ** (np.where (after < -0.001, 0.0, lift * np.clip (1 - after / seconds, 0.0, 1.0)) / 20)


def without_burst (signal, rate, colour):
    """A burst's response as a loudspeaker would have given it: the burst's colour (dB by
    frequency) taken out with a smooth, zero-phase filter."""
    size = 1 << int (np.ceil (np.log2 (len (signal) + rate // 4)))
    octave = np.log2 (np.maximum (np.fft.rfftfreq (size, 1 / rate), 1.0))
    at, level = zip (*colour)
    gain = 10 ** (-np.interp (octave, np.log2 (at), level) / 20)
    return np.fft.irfft (np.fft.rfft (signal, size) * gain, size)[:len (signal)]


def without_speaker (signal, rate, colour):
    """A response with its loudspeaker's colour (dB by frequency) taken out, by a
    minimum-phase filter, as a loudspeaker's own colour is."""
    size = 1 << int (np.ceil (np.log2 (len (signal) + rate)))
    octave = np.log2 (np.maximum (np.fft.rfftfreq (size, 1 / rate), 1.0))
    at, level = zip (*colour)
    cepstrum = np.fft.irfft (-np.interp (octave, np.log2 (at), level) * np.log (10) / 20, size)
    cepstrum[1:size // 2] *= 2.0
    cepstrum[size // 2 + 1:] = 0.0
    return np.fft.irfft (np.fft.rfft (signal, size) * np.exp (np.fft.rfft (cepstrum)), size)[:len (signal)]


def without_strays (signal, rate, spans, frame=2048):
    """The signal with something that happened while it died away (a piece of the burst
    balloon landing, a step) turned down: in each span ("from" and "to", in seconds after
    the direct sound), no third octave stays louder than the straight line, in dB, from
    its level just before the span to its level just after."""
    hop, window, n = frame // 4, np.hanning (frame), len (signal)
    starts = np.arange (0, n + frame, hop)
    padded = np.pad (signal, (frame, 2 * frame))
    frames = np.fft.rfft (np.stack ([padded[i:i + frame] * window for i in starts]), axis=1)
    bins = frames.shape[1]
    summed = np.pad (np.cumsum (np.abs (frames) ** 2, axis=1), ((0, 0), (1, 0)))
    low = np.minimum ((np.arange (bins) * 2 ** (-1 / 6)).astype (int), bins - 1)
    high = np.maximum (np.minimum (bins, (np.arange (bins) * 2 ** (1 / 6)).astype (int) + 1), low + 1)
    energy = (summed[:, high] - summed[:, low]) / (high - low) + 1e-30
    onset = int (np.argmax (np.abs (signal) > 0.3 * np.max (np.abs (signal))))
    middle = (starts - frame / 2 - onset) / rate # of each frame, in seconds after the direct sound
    around = 0.5 * frame / rate
    for begin, end in spans:
        before, after = ((middle > at - around - 0.06) & (middle < at - around) for at in (begin, end + 2 * around + 0.06))
        first, last = (10 * np.log10 (np.mean (energy[beside], axis=0)) for beside in (before, after))
        inside = np.nonzero ((middle > begin - around) & (middle < end + around))[0]
        way = ((middle[inside] - begin + around) / (end - begin + 2 * around))[:, None]
        frames[inside] *= np.minimum (1.0, np.sqrt (10 ** ((first + (last - first) * way) / 10) / energy[inside]))
    out = np.zeros (len (starts) * hop + 3 * frame)
    for i, spectrum in zip (starts, frames):
        out[i:i + frame] += np.fft.irfft (spectrum, frame) * window
    return out[frame:frame + n] / (np.sum (window ** 2) / hop)


def microphone_pairs (paths, recipe):
    """Left and right for each source, from a stereo file of each, and the sample rate.

    "side" says the two capsules were a recorder's own coincident pair, which is worked on as
    middle and side and is narrow, its reverberation nearly the same in both ears: the side
    is raised by that many dB. Without it the two are microphones apart, each worked on by
    itself. "limited" lists, for each source, how far the recorder's limiter had held it down
    and for how long (without_limiter), "strays" the spans in which something else was heard
    (without_strays); "quieten" says where only noise is left, for all or for each, to carry the
    tail on below it, and "lowest" the lowest note whose decay can be told (outlast_noise), and
    "burst" is the colour of a burst to take out (without_burst). The sources, whose files are
    each normalised, are brought to one level of reverberation (250 Hz to 4 kHz, 80-500 ms after
    the direct sound), as sources of one loudness would have."""
    channels, rates = [], []
    for k, path in enumerate (paths):
        pair, rate = read (path, 2)
        if "limited" in recipe:
            pair = without_limiter (pair, rate, *recipe["limited"][k])
        if "side" in recipe:
            pair = [(pair[0] + pair[1]) / 2, (pair[0] - pair[1]) / 2]
        if "strays" in recipe and recipe["strays"][k]:
            pair = [without_strays (c, rate, recipe["strays"][k]) for c in pair]
        quiet = recipe["quieten"][k] if isinstance (recipe["quieten"], list) else recipe["quieten"]
        pair = [outlast_noise ([c], rate, quiet=quiet, lowest=recipe.get ("lowest", 0.0))[0] for c in pair]
        if "burst" in recipe:
            pair = [without_burst (c, rate, recipe["burst"]) for c in pair]
        heard = pair[:1] if "side" in recipe else pair # the side is too weak to go by
        loudest = np.max (np.abs (heard), axis=0)
        onset = int (np.argmax (loudest > 0.3 * np.max (loudest)))
        late = sum (np.abs (np.fft.rfft (c[onset + int (0.08 * rate):onset + int (0.5 * rate)], rate)) ** 2 for c in heard) # 1 Hz a bin
        if "side" in recipe:
            pair[1] = pair[1] * 10 ** (recipe["side"] / 20)
        pair = [c / np.sqrt (np.sum (late[250:4000])) for c in pair]
        channels += [pair[0] + pair[1], pair[0] - pair[1]] if "side" in recipe else pair
        rates.append (rate)
    if len (set (rates)) != 1:
        sys.exit ("mixed sample rates in one space")
    return channels, rates[0]


def one_microphone (paths, recipe):
    """The responses heard at places one after another with a single microphone, and the sample
    rate: each from 5 ms before its direct sound, with the loudspeaker's colour ("speaker", one
    for all or one for each, if there is any to speak of) taken out, all
    brought to one level of reverberation (250 Hz to 4 kHz, 30-500 ms after the direct sound),
    which for one loudspeaker is the same all over a room however near the microphone stood."""
    signals, rates = zip (*(read (path) for path in paths))
    if len (set (rates)) != 1:
        sys.exit ("mixed sample rates in one space")
    rate, places = rates[0], []
    speaker = recipe.get ("speaker")
    colours = speaker if isinstance (speaker, list) else [speaker] * len (signals)
    for signal, colour in zip (signals, colours):
        if colour:
            signal = without_speaker (signal, rate, colour)
        onset = int (np.argmax (np.abs (signal) > 0.3 * np.max (np.abs (signal))))
        signal = signal[max (0, onset - rate // 200):].copy()
        signal[:rate // 1000] *= np.linspace (0.0, 1.0, rate // 1000)
        late = signal[rate // 200 + int (0.03 * rate):rate // 200 + int (0.5 * rate)]
        places.append (signal / np.sqrt (np.sum (np.abs (np.fft.rfft (late, rate))[250:4000] ** 2))) # 1 Hz a bin
    n = min (len (place) for place in places)
    return [place[:n] for place in places], rate


def first_order (path, recipe):
    """W, X, Y, Z of a space's B-format file and its sample rate: a first-order file in
    that order, or the first four channels of a higher-order AmbiX file ("acn": its
    channel count; ACN order W, Y, Z, X), or the four channels "of" lists after how many
    the file has. "turn" turns the microphone that many
    degrees to the left, so a source at that azimuth ends up straight ahead. "swept" is
    the sweep (sweeps.py) of a file that holds a recording of one, and "speaker" the
    colour of its loudspeaker, to take out (without_speaker). "straighten" brings its
    highs to where its middle notes come from (straightened). "rumble" holds X, Y and
    Z below that many Hz to the pressure's own decay (follow_pressure). "quieten"
    carries the tail on below its noise (outlast_noise). "cut" starts it 5 ms before the direct
    sound, where a recording has a long silence first."""
    if "of" in recipe:
        audio, rate = read (path, recipe["of"][0])
        audio = audio[recipe["of"][1:]]
    else:
        audio, rate = read (path, recipe.get ("acn", 4))
    if "swept" in recipe:
        audio = sweeps.responses (audio[:4], rate, *recipe["swept"])
    if "speaker" in recipe:
        audio = [without_speaker (c, rate, recipe["speaker"]) for c in audio]
    w, x, y, z = (audio[0], audio[3], audio[1], audio[2]) if "acn" in recipe else audio
    angle = np.radians (recipe.get ("turn", 0))
    x, y = np.cos (angle) * x + np.sin (angle) * y, np.cos (angle) * y - np.sin (angle) * x
    wxyz = [w, x, y, z]
    if recipe.get ("straighten"):
        wxyz = straightened (wxyz, rate)
    if "rumble" in recipe:
        wxyz = follow_pressure (wxyz, rate, frame=4096, below=recipe["rumble"])
    if "quieten" in recipe:
        wxyz = outlast_noise (wxyz, rate, quiet=recipe["quieten"])
    return (from_direct (wxyz, rate) if recipe.get ("cut") else wxyz), rate


def from_direct (wxyz, rate):
    """The channels from 5 ms before the direct sound, faded in over the first of them."""
    onset = int (np.argmax (np.abs (wxyz[0]) > 0.3 * np.max (np.abs (wxyz[0]))))
    wxyz = np.stack (wxyz)[:, max (0, onset - rate // 200):].copy()
    wxyz[:, :rate // 1000] *= np.linspace (0.0, 1.0, rate // 1000)
    return wxyz


def first_orders (recipe, source_dir):
    """W, X, Y, Z of each source of a space recorded with one on each side, and the sample rate.
    "matched" brings two files that were each normalised to one level of reverberation (250 Hz
    to 4 kHz, 80-500 ms after the direct sound), as loudspeakers of one loudness would have,
    and starts each 5 ms before its direct sound, so neither side comes first."""
    sources, rates = zip (*(first_order (local (source_dir, recipe[side]), recipe) for side in ("left_bformat", "right_bformat")))
    if len (set (rates)) != 1:
        sys.exit ("mixed sample rates in one space")
    rate = rates[0]
    if recipe.get ("matched"):
        cut = []
        for wxyz in sources:
            wxyz = from_direct (wxyz, rate)
            late = wxyz[0, rate // 200 + int (0.08 * rate):rate // 200 + int (0.5 * rate)]
            cut.append (wxyz / np.sqrt (np.sum (np.abs (np.fft.rfft (late, rate))[250:4000] ** 2))) # 1 Hz a bin
        n = min (wxyz.shape[1] for wxyz in cut)
        sources = [list (wxyz[:, :n]) for wxyz in cut]
    return sources, rate


def straightened (wxyz, rate):
    """X, Y and Z with their highs brought to where the middle notes come from. The first
    order of a large spherical microphone goes wrong above a few kHz, the same way in every
    recording: at the theatre in Gdynia the highs of a sound straight ahead lean up to 60
    degrees to the right, and the reverb's a little. So from 1 to 2 kHz up, what each
    direction hears in step with the pressure beyond its share from 500 to 1500 Hz, by third
    octaves, is taken off it: as measured in the direct sound for the direct sound, and as
    measured from 80 to 500 ms, where the sound comes from everywhere, for all that follows."""
    onset = int (np.argmax (np.abs (wxyz[0]) > 0.3 * np.max (np.abs (wxyz[0]))))
    length = len (wxyz[0])
    fade = np.zeros (length)  # 1 through the direct sound, then to nothing from 2 to 5 ms after it
    fade[:onset + int (0.002 * rate)] = 1
    down = fade[onset + int (0.002 * rate):onset + int (0.005 * rate)]
    down[:] = np.cos (np.linspace (0, np.pi / 2, len (down))) ** 2
    direct = fade.copy()
    begin = max (0, onset - int (0.0015 * rate))
    direct[:begin] = 0
    direct[begin:onset] = np.sin (np.linspace (0, np.pi / 2, onset - begin)) ** 2
    late = np.zeros (length)
    late[onset + int (0.08 * rate):onset + int (0.5 * rate)] = 1
    size = 1 << int (np.ceil (np.log2 (length + rate // 4)))
    f = np.fft.rfftfreq (size, 1 / rate)
    low = (np.arange (len (f)) * 2 ** (-1 / 6)).astype (int)
    high = np.maximum (np.minimum (len (f), (np.arange (len (f)) * 2 ** (1 / 6)).astype (int) + 1), low + 1)

    def third_octaves (values):
        summed = np.concatenate ([[0], np.cumsum (values)])
        return summed[high] - summed[low]

    middle = (f > 500) & (f < 1500)
    share = np.clip (np.log2 (np.maximum (f, 1.0) / 1000), 0, 1)
    result = [c.copy() for c in wxyz]
    for measured, corrected in ((direct, fade), (late, 1 - fade)):
        heard = [np.fft.rfft (c * measured, size) for c in wxyz]
        pressure = np.abs (heard[0]) ** 2
        part = np.fft.rfft (wxyz[0] * corrected, size)
        for i in (1, 2, 3):
            cross = np.conj (heard[0]) * heard[i]
            excess = share * (third_octaves (cross) / third_octaves (pressure) - np.sum (cross[middle].real) / np.sum (pressure[middle]))
            result[i] -= np.fft.irfft (part * excess, size)[:length]
    return result


def decode_bformat (wxyz, rate):
    """A coincident pair of virtual supercardioids at +-55 degrees from first-order B-format
    (W, X, Y, Z, with Y to the left). W is scaled to the pressure X, Y and Z are measured
    against, using the diffuse part of the tail, where X, Y and Z together carry the
    pressure's energy whatever the format's normalisation."""
    w, x, y, z = wxyz
    onset = int (np.argmax (np.abs (w) > 0.3 * np.max (np.abs (w))))
    late = slice (onset + int (0.08 * rate), onset + int (0.4 * rate))
    gain = np.sqrt ((np.sum (x[late] ** 2) + np.sum (y[late] ** 2) + np.sum (z[late] ** 2)) / np.sum (w[late] ** 2))
    return supercardioids (w * gain, x, y)


def array_bformat (capsules, positions, receiver):
    """W, X, Y, Z from an array of cardioid capsules (ARVERIR). Each capsule hears half
    the pressure plus half the particle velocity along the direction it faces, out from
    the array's centre; a least-squares fit over the capsules gives the pressure and
    velocity, turned so X faces the origin (the centre of the stage), Y is to the
    listener's left and Z is up."""
    rows = {row["mic"]: row for row in csv.DictReader (io.StringIO (positions.read_text (encoding="utf-8")), delimiter=";")}
    row = rows[receiver]
    centre = np.array ([float (row[f"C_{k}"]) for k in "xyz"])
    facing = np.array ([float (row[f"x{i}_{k}"]) for i in range (1, len (capsules) + 1) for k in "xyz"]).reshape (-1, 3) - centre
    facing /= np.linalg.norm (facing, axis=1, keepdims=True)
    w, *velocity = np.linalg.pinv (0.5 * np.hstack ([np.ones ((len (facing), 1)), facing])) @ capsules
    front = -centre * [1, 1, 0]
    front /= np.linalg.norm (front)
    left = np.cross ([0, 0, 1], front)
    up = np.cross (front, left)
    return [w, front @ velocity, left @ velocity, up @ velocity]


# The 32 omni capsules of a rigid spherical array 4.2 cm in radius (ChurchIR's
# fourth-order microphone): colatitude and azimuth in degrees, azimuth to the left.
SPHERE_RADIUS = 0.042
SPHERE_CAPSULES = [(69, 0), (90, 32), (111, 0), (90, 328), (32, 0), (55, 45), (90, 69), (125, 45),
                   (148, 0), (125, 315), (90, 291), (55, 315), (21, 91), (58, 90), (121, 90), (159, 89),
                   (69, 180), (90, 212), (111, 180), (90, 148), (32, 180), (55, 225), (90, 249), (125, 225),
                   (148, 180), (125, 135), (90, 111), (55, 135), (21, 269), (58, 270), (122, 270), (159, 271)]

# The 64 omni capsules of the car's (IR64-CAR), a rigid sphere of the same size, by channel, the
# front of the car at 0. Its layout wasn't published with the recordings, so it was worked out
# from them. Low down a sphere's capsules hear nothing above the first order, so 64
# signals are mixtures of four, whose shares give each capsule's direction; what the higher
# orders leave over up to 5.4 kHz sharpens them, and the sound's first millisecond from the
# eight known directions turns the whole the right way round. The two halves of the recordings
# agree to 1.1 degrees on average, and the same steps find the 32 above in another recording
# to 1.3. The layout comes back to itself after half a turn about any of three axes at right
# angles; averaged over those, it fits the recordings as well as before.
CAR_CAPSULES = [(33, 166), (30, 220), (41, 264), (14, 108), (14, 288), (44, 308), (30, 40), (33, 346),
                (59, 160), (83, 157), (44, 128), (71, 132), (63, 105), (69, 256), (94, 257), (56, 230),
                (84, 233), (73, 208), (53, 192), (78, 182), (59, 340), (83, 337), (71, 312), (96, 307),
                (63, 285), (86, 283), (41, 84), (69, 76), (56, 50), (73, 28), (53, 12), (78, 2),
                (147, 194), (150, 140), (139, 96), (166, 252), (166, 72), (136, 52), (147, 14), (150, 320),
                (124, 130), (96, 127), (127, 168), (107, 152), (102, 178), (121, 200), (97, 203), (136, 232),
                (109, 228), (139, 276), (117, 255), (111, 284), (109, 48), (84, 53), (117, 75), (94, 77),
                (111, 104), (86, 103), (124, 310), (127, 348), (107, 332), (121, 20), (102, 358), (97, 23)]


def capsule_directions (layout):
    """Unit vectors (x ahead, y left, z up) for rows of colatitude and azimuth in degrees."""
    colatitude, azimuth = np.radians (np.array (layout, dtype=float)).T
    return np.stack ([np.sin (colatitude) * np.cos (azimuth), np.sin (colatitude) * np.sin (azimuth), np.cos (colatitude)], axis=1)


def sphere_bformat (capsules, rate, layout=SPHERE_CAPSULES, radius=SPHERE_RADIUS, lift=20):
    """W, X, Y, Z from the capsules of a rigid spherical array (by default ChurchIR's
    32). A least-squares fit of a constant and a dipole over the capsules gives the
    zeroth and first orders (the 32-capsule layout keeps orders two to four out of
    them to within 1 %), then sphere_orders equalises them."""
    facing = capsule_directions (layout)
    fit = np.linalg.pinv (np.hstack ([np.ones ((len (facing), 1)), facing])) @ capsules
    return sphere_orders (fit, rate, radius, lift)


def sphere_orders (fit, rate, radius, lift=20):
    """The zeroth and first orders a rigid sphere of that radius picked up, each divided
    by how strongly it picks up a plane wave in that order, limited to "lift" dB,
    so W is the pressure and X, Y and Z the velocity, as from a coincident B-format
    microphone, up to where the capsules alias (about 8 kHz for 32 capsules)."""
    size = 1 << int (np.ceil (np.log2 (fit.shape[1] + rate // 4)))
    spectra = np.fft.rfft (fit, size, axis=1)
    kr = np.maximum (2 * np.pi * np.fft.rfftfreq (size, 1 / rate) * radius / 343.0, 1e-6)
    # Spherical Hankel functions of the first kind and their derivatives.
    h0 = -1j * np.exp (1j * kr) / kr
    h1 = -np.exp (1j * kr) * (kr + 1j) / kr ** 2
    derivatives = (-h1, h0 - 2 * h1 / kr)
    lift = 10 ** (lift / 20)
    for order, derivative in enumerate (derivatives):
        # The sphere's pickup in this order of a plane wave arriving from a source,
        # with numpy's sign of time (hence the conjugate).
        pickup = np.conj ((-1j) ** order * 1j / (kr ** 2 * derivative)) * (1 if order == 0 else 3)
        inverse = 1 / pickup
        size_of = np.abs (inverse)
        inverse *= (2 * lift / np.pi) * np.arctan (np.pi * size_of / (2 * lift)) / size_of
        rows = slice (0, 1) if order == 0 else slice (1, 4)
        spectra[rows] *= inverse
    w, x, y, z = np.fft.irfft (spectra, size, axis=1)[:, :fit.shape[1]]
    return [w, x, y, z]


def sofa_bformat (path):
    """W, X, Y, Z and the sample rate from a SOFA file of one source measured on a rigid
    sphere at many points (TH Köln's 2702-point Lebedev grid), read a block of points
    at a time: the fit of a constant and a dipole is summed block by block."""
    import h5py  # only the SOFA spaces need it

    with h5py.File (path, "r") as sofa:
        points = sofa["ReceiverPosition"][:, :, 0]
        radius = float (np.mean (np.linalg.norm (points, axis=1)))
        facing = points / np.linalg.norm (points, axis=1, keepdims=True)
        rate = int (sofa["Data.SamplingRate"][0])
        solve = np.linalg.pinv (np.hstack ([np.ones ((len (facing), 1)), facing]))
        data = sofa["Data.IR"]
        block = data.chunks[1] if data.chunks else 256
        # The responses start just before the direct sound: room ahead of it for the
        # equalisation's ringing.
        lead = 1024
        fit = np.zeros ((4, lead + data.shape[2]))
        for start in range (0, data.shape[1], block):
            fit[:, lead:] += solve[:, start:start + block] @ data[0, start:start + block, :]
    return steady_tail (sphere_orders (fit, rate, radius), rate), rate


def car_bformat (path):
    """W, X, Y, Z and the sample rate of one recording in the closed car, X towards its
    front, from 5 ms before the direct sound. The recording is quiet enough (its noise 40 to 60
    dB down from 63 Hz to 4 kHz) for more lift, which W needs in the highs and X, Y and Z in the
    lows. A car dies away in a tenth of a second or so, so the noise under its tail is
    told from it in short frames."""
    capsules, rate = read (path, len (CAR_CAPSULES))
    wxyz = from_direct (sphere_bformat (capsules, rate, CAR_CAPSULES, lift=30), rate)
    return outlast_noise (list (wxyz), rate, frame=1024, quiet=(0.7, 0.9), after=0.01), rate


def steady_tail (wxyz, rate):
    """W, X, Y, Z with X, Y and Z scaled down, in third octaves, wherever together they
    carry more of the reverberant tail's energy than W does, which no sound field can.
    A sphere measured one point after another drifts over the hours it takes, so the
    late tail's points no longer line up and its first order comes out too strong
    (two to eight times in the Audimax, rising with frequency). The scaling holds for
    the whole response; the direct sound still comes from where it did."""
    w, *velocity = wxyz
    onset = int (np.argmax (np.abs (w) > 0.3 * np.max (np.abs (w))))
    tail = slice (onset + int (0.05 * rate), onset + int (1.0 * rate))
    size = 1 << int (np.ceil (np.log2 (len (w) + rate // 4)))
    frequencies = np.fft.rfftfreq (size, 1 / rate)
    summed = [np.concatenate ([[0.0], np.cumsum (p)]) for p in
              (np.abs (np.fft.rfft (w[tail], size)) ** 2, sum (np.abs (np.fft.rfft (v[tail], size)) ** 2 for v in velocity))]
    centres = np.maximum (frequencies, 20.0)
    low = np.searchsorted (frequencies, centres * 2 ** (-1 / 6))
    high = np.searchsorted (frequencies, centres * 2 ** (1 / 6), side="right")
    pressure, motion = ((total[high] - total[low]) for total in summed)
    gain = np.minimum (1.0, np.sqrt (pressure / np.maximum (motion, 1e-30)))
    velocity = np.fft.irfft (np.fft.rfft (velocity, size, axis=1) * gain, size, axis=1)[:, :len (w)]
    return [w, *velocity]


def matched_tone (wxyz, reference, rate):
    """W, X, Y and Z through one smooth, zero-phase filter that gives W's reverberant
    tail the spectrum of the reference's (an omni at the same spot), in third octaves,
    by no more than 12 dB either way."""
    def tail_power (signal, size):
        onset = int (np.argmax (np.abs (signal) > 0.3 * np.max (np.abs (signal))))
        tail = signal[onset + int (0.05 * rate):onset + int (1.0 * rate)]
        return np.abs (np.fft.rfft (tail, size)) ** 2

    size = 1 << int (np.ceil (np.log2 (len (wxyz[0]) + rate // 4)))
    frequencies = np.fft.rfftfreq (size, 1 / rate)
    # Each power summed over the third octave around every frequency, from 20 Hz up.
    summed = [np.concatenate ([[0.0], np.cumsum (tail_power (signal, size))]) for signal in (reference, wxyz[0])]
    centres = np.maximum (frequencies, 20.0)
    low = np.searchsorted (frequencies, centres * 2 ** (-1 / 6))
    high = np.searchsorted (frequencies, centres * 2 ** (1 / 6), side="right")
    wanted, got = ((total[high] - total[low]) for total in summed)
    gain = np.clip (np.sqrt (wanted / np.maximum (got, 1e-30)), 10 ** (-12 / 20), 10 ** (12 / 20))
    return list (np.fft.irfft (np.fft.rfft (wxyz, size, axis=1) * gain, size, axis=1)[:, :len (wxyz[0])])


def sphere_spot (sphere, omni, positions, receiver):
    """W, X, Y, Z and the sample rate at one ChurchIR spot: the spherical microphone,
    toned to the omni at that spot and turned so X faces the centre of the stage, with
    Y to the listener's left. The microphone stood with its front towards the stage (along -x in the
    positions; the direct sound of the three sources, at 17 spots, comes from where the
    positions put it to within about 10 degrees, with no turn common to them)."""
    capsules, rate = read (sphere, 32)
    reference, other = read (omni)
    if other != rate:
        sys.exit (f"{sphere}: the omni's sample rate differs")
    w, x, y, z = matched_tone (sphere_bformat (capsules, rate), reference, rate)
    rows = {row["name"]: row for row in csv.DictReader (io.StringIO (positions.read_text (encoding="utf-8")), delimiter=";")}
    spot, stage = rows[receiver], rows["SC"]
    # Where the stage centre lies, in the microphone's frame (X = -x, Y = -y).
    angle = np.arctan2 (float (spot["y"]) - float (stage["y"]), float (spot["x"]) - float (stage["x"]))
    return [w, np.cos (angle) * x + np.sin (angle) * y, np.cos (angle) * y - np.sin (angle) * x, z], rate


@functools.lru_cache (maxsize=4)
def sofa_spot (sofa, omni, turn):
    """W, X, Y, Z and the sample rate of one source at a SOFA sphere's spot, toned to
    the omni there and turned that many degrees to the left (kept, as the stereo file
    and the B-format original both read it)."""
    wxyz, rate = sofa_bformat (sofa)
    reference, other = read (omni)
    if other != rate:
        sys.exit (f"{sofa}: the omni's sample rate differs")
    w, x, y, z = matched_tone (wxyz, reference, rate)
    angle = np.radians (turn)
    return [w, np.cos (angle) * x + np.sin (angle) * y, np.cos (angle) * y - np.sin (angle) * x, z], rate


PROBE_SPACING = 0.025 # metres between the two omnis of a pair, from the direct sound's arrival


def probe_bformat (path, source, quieten=False):
    """W, X, Y, Z (their tail noise replaced by outlast_noise if asked) and the sample rate of one source measured with a probe of six omnis
    in opposed pairs (channels: front, back, then the two lateral and the two vertical
    pairs). W is their mean; each axis is the difference of its pair, integrated, its
    gain held where the pair is too close for the wavelength (below 100 Hz) or too far
    (above a quarter wave). A difference of two close omnis carries their noise far
    above the room's, so the late tail's X, Y and Z are made to follow W: wherever, in
    a third octave and a moment of the tail, they carry more of W's energy than they
    did early in it (as noise makes them), they are scaled down to that."""
    import h5py  # only the SOFA spaces need it

    with h5py.File (path, "r") as sofa:
        rate = int (sofa["Data.SamplingRate"][0])
        mics = np.asarray (sofa["Data.IR"][source], dtype=np.float64)
    n = mics.shape[1]
    size = 1 << int (np.ceil (np.log2 (n + 2048)))
    spectra = np.fft.rfft (mics, size, axis=1)
    phase = np.pi * np.fft.rfftfreq (size, 1 / rate) * PROBE_SPACING / 343.0
    gain = 2j * np.maximum (np.sin (np.minimum (phase, np.pi / 2)), np.sin (np.pi * 100.0 * PROBE_SPACING / 343.0))
    w = spectra.mean (axis=0)
    x, y, z = ((spectra[a] - spectra[b]) / gain for a, b in ((0, 1), (2, 3), (5, 4)))
    wxyz = follow_pressure ([np.fft.irfft (v, size)[:n] for v in (w, x, y, z)], rate)
    return (outlast_noise (wxyz, rate) if quieten else wxyz), rate


def follow_pressure (wxyz, rate, frame=1024, below=None):
    """X, Y and Z scaled down, frame by frame and third octave by third octave after
    the first 80 ms, wherever they carry more of W's energy than in 80-500 ms.
    "below" leaves everything above that many Hz as it is."""
    w, *velocity = wxyz
    hop, window, n = frame // 4, np.hanning (frame), len (w)
    starts = np.arange (0, n + frame, hop)

    def frames (signal):
        padded = np.pad (signal, (frame, 2 * frame))
        return np.fft.rfft (np.stack ([padded[i:i + frame] * window for i in starts]), axis=1)

    def third_octaves (energy):
        bins = energy.shape[1]
        summed = np.pad (np.cumsum (energy, axis=1), ((0, 0), (1, 0)))
        low = (np.arange (bins) * 2 ** (-1 / 6)).astype (int)
        high = np.maximum (np.minimum (bins, (np.arange (bins) * 2 ** (1 / 6)).astype (int) + 1), low + 1)
        return (summed[:, high] - summed[:, low]) / (high - low)

    pressure = frames (w)
    motion = [frames (v) for v in velocity]
    ew = third_octaves (np.abs (pressure) ** 2)
    ev = third_octaves (sum (np.abs (m) ** 2 for m in motion))
    onset = int (np.argmax (np.abs (w) > 0.3 * np.max (np.abs (w))))
    at = lambda seconds: (onset + frame + int (seconds * rate)) // hop
    ratio = np.median (ev[at (0.08):at (0.5)] / np.maximum (ew[at (0.08):at (0.5)], 1e-30), axis=0)
    scale = np.minimum (1.0, np.sqrt (ratio * ew / np.maximum (ev, 1e-30)))
    scale[:at (0.08)] = 1.0
    if below:
        scale[:, int (np.ceil (below * frame / rate)):] = 1.0
    norm = np.sum (window ** 2) / hop
    result = []
    for m in motion:
        out = np.zeros (len (starts) * hop + 3 * frame)
        for k, i in enumerate (starts):
            out[i:i + frame] += np.fft.irfft (m[k] * scale[k], frame) * window
        result.append (out[frame:frame + n] / norm)
    return [w, *result]


def outlast_noise (wxyz, rate, frame=4096, quiet=(2.8, 3.4), lowest=0.0, after=0.05):
    """The channels with each third octave's decay carried on below the background noise.
    W gives the noise ("quiet": from and to, in seconds after the direct sound) and, from "after"
    seconds while it stays 8 dB above it, the decay, fitted as a straight line in dB. From where that ends, all four
    channels are turned down alike, to the share of the energy the line accounts for, so
    the room is untouched above the noise and the noise dies away at the room's own rate.
    A band too close to the noise to be fitted takes the decay of the nearest one that was,
    and those under "lowest" Hz, where what was played had too little to go by, the decay at it."""
    w = wxyz[0]
    hop, window, n = frame // 4, np.hanning (frame), len (w)
    starts = np.arange (0, n + frame, hop)
    seconds = hop / rate
    onset = (int (np.argmax (np.abs (w) > 0.3 * np.max (np.abs (w)))) + frame // 2) // hop + 1
    first, last = onset + int (after / seconds), onset + int (quiet[1] / seconds)

    def frames (signal):
        padded = np.pad (signal, (frame, 2 * frame))
        return np.fft.rfft (np.stack ([padded[i:i + frame] * window for i in starts]), axis=1)

    power = np.abs (frames (w)) ** 2
    bins = power.shape[1]
    summed = np.pad (np.cumsum (power, axis=1), ((0, 0), (1, 0)))
    low = np.minimum ((np.arange (bins) * 2 ** (-1 / 6)).astype (int), bins - 1)
    high = np.maximum (np.minimum (bins, (np.arange (bins) * 2 ** (1 / 6)).astype (int) + 1), low + 1)
    energy = (summed[:, high] - summed[:, low]) / (high - low)
    noise = np.mean (energy[onset + int (quiet[0] / seconds):last], axis=0) + 1e-30
    level = 10 * np.log10 (np.maximum (energy - noise, 1e-30))
    smooth = 10 * np.log10 (np.stack ([np.convolve (e, np.ones (3) / 3, mode="same") for e in energy.T], axis=1) + 1e-30)
    slope, start, ends = np.zeros (bins), np.zeros (bins), np.zeros (bins, dtype=int)
    for b in range (bins):
        under = np.nonzero (smooth[first:last, b] < 10 * np.log10 (noise[b]) + 8.0)[0]
        ends[b] = first + (under[0] if len (under) else last - first)
        if ends[b] - first >= 6:
            k = np.arange (first, ends[b])
            slope[b], start[b] = np.polyfit (k, level[k, b], 1)
    fitted = np.nonzero (slope / seconds < -5.0)[0]
    for b in range (bins):
        if slope[b] / seconds >= -5.0:
            slope[b] = slope[fitted[np.argmin (np.abs (fitted - b))]]
            start[b] = 10 * np.log10 (noise[b]) + 8.0 - slope[b] * ends[b]
    lows = np.arange (round (lowest * frame / rate))
    slope[lows] = slope[len (lows)]
    start[lows] = 10 * np.log10 (noise[lows]) + 8.0 - slope[lows] * ends[lows]
    k = np.arange (len (starts))[:, None]
    room = 10 ** ((start + slope * k) / 10)
    share = np.sqrt (room / (room + noise))
    gain = np.where (k < ends, 1.0, np.minimum (1.0, share / share[ends, np.arange (bins)]))
    norm = np.sum (window ** 2) / hop
    result = []
    for signal in wxyz:
        out = np.zeros (len (starts) * hop + 3 * frame)
        for i, spectrum in zip (starts, frames (signal) * gain):
            out[i:i + frame] += np.fft.irfft (spectrum, frame) * window
        result.append (out[frame:frame + n] / norm)
    return result


def decode_array (capsules, positions, receiver):
    """The supercardioid pair from an array of cardioid capsules, as array_bformat
    turns it."""
    w, x, y, _ = array_bformat (capsules, positions, receiver)
    return supercardioids (w, x, y)


def supercardioids (pressure, x, y):
    a = 0.37 # supercardioid
    angle = np.radians (55.0)
    left = a * pressure + (1 - a) * (np.cos (angle) * x + np.sin (angle) * y)
    right = a * pressure + (1 - a) * (np.cos (angle) * x - np.sin (angle) * y)
    return [left, right]


def tail_end (audio, rate):
    """Where the recording has sunk into its noise floor (or 100 dB below its loudest),
    plus a quarter of a second of the floor so the plugin can still measure it."""
    energy = np.mean (audio ** 2, axis=0)
    width = int (0.05 * rate)
    level = 10 * np.log10 (np.convolve (energy, np.ones (width) / width, mode="same") + 1e-30)
    floor = 10 * np.log10 (np.mean (energy[int (0.9 * len (energy)):]) + 1e-30)
    threshold = max (floor + 3.0, np.max (level) - 100.0)
    above = np.nonzero (level > threshold)[0]
    end = int (above[-1]) if len (above) else len (energy)
    return min (len (energy), end + int (0.25 * rate), int (30 * rate))


def build (space_id, recipe, source_dir):
    trimmed = False
    if "stereo" in recipe:
        channels, rate = stereo_from (recipe["stereo"], source_dir)
        if "quieten" in recipe: # spaced microphones, so each by its own noise
            channels = [outlast_noise ([c], rate, quiet=recipe["quieten"])[0] for c in channels]
            trimmed = True
    elif "omnis" in recipe:
        channels, rate = omni_pair ([local (source_dir, url) for url in recipe["omnis"]], recipe["source"], recipe["receiver"])
        channels = [outlast_noise ([c], rate, quiet=recipe["quieten"])[0] for c in channels]
        trimmed = True
    elif "pairs" in recipe:
        channels, rate = microphone_pairs ([local (source_dir, url) for url in recipe["pairs"]], recipe)
        trimmed = True
    elif "places" in recipe:
        channels, rate = one_microphone ([local (source_dir, url) for url in recipe["places"]], recipe)
        trimmed = recipe.get ("trim", True)
    elif "left" in recipe:
        (ll, lr), rate = stereo_from (recipe["left"], source_dir)
        (rl, rr), other = stereo_from (recipe["right"], source_dir)
        if other != rate:
            sys.exit (f"{space_id}: mixed sample rates")
        channels, trimmed = [ll, lr, rl, rr], recipe.get ("trim", False)
    elif "left_array" in recipe:
        positions = local (source_dir, recipe["positions"])
        (left, rate), (right, other) = (read (local (source_dir, recipe[side]), 8) for side in ("left_array", "right_array"))
        if other != rate:
            sys.exit (f"{space_id}: mixed sample rates")
        channels = decode_array (left, positions, recipe["receiver"]) + decode_array (right, positions, recipe["receiver"])
        trimmed = True
    elif "left_sofa" in recipe:
        channels = []
        for side in ("left_sofa", "right_sofa"):
            audio, rate = sofa_spot (*(local (source_dir, url) for url in recipe[side]), recipe.get ("turn", 0))
            channels += decode_bformat (audio, rate)
        trimmed = True
    elif "probe" in recipe:
        audio, rate = probe_bformat (local (source_dir, recipe["probe"]), recipe["source"], recipe.get ("quieten", False))
        channels, trimmed = decode_bformat (audio, rate), True # and its original, below
    elif "file" in recipe:
        audio, rate = read (local (source_dir, recipe["file"]), 2)
        if "faded" in recipe:
            audio = without_fade (audio, rate, *recipe["faded"])
        if "quieten" in recipe: # microphones apart, so each by its own noise
            audio = [outlast_noise ([c], rate, quiet=recipe["quieten"], lowest=recipe["lowest"])[0] for c in audio]
        channels, trimmed = list (audio), True
    elif "bformat" in recipe:
        audio, rate = first_order (local (source_dir, recipe["bformat"]), recipe)
        channels, trimmed = decode_bformat (audio, rate), True # and its original, below
    elif "left_bformat" in recipe:
        (left, right), rate = first_orders (recipe, source_dir)
        channels, trimmed = decode_bformat (left, rate) + decode_bformat (right, rate), True
    elif "car" in recipe:
        channels, trimmed = [], True
        for url in recipe["car"]:
            (w, x, y, z), rate = car_bformat (local (source_dir, url))
            # To the listener's left and right either way, the pair turned to the side the sound is on.
            channels += supercardioids (w, -x if recipe.get ("behind") else x, y)
    else:
        (ll, lr), rate = read (local (source_dir, recipe["left_file"]), 2)
        (rl, rr), other = read (local (source_dir, recipe["right_file"]), 2)
        if other != rate:
            sys.exit (f"{space_id}: mixed sample rates")
        channels, trimmed = [ll, lr, rl, rr], True

    n = max (len (c) for c in channels)
    audio = np.stack ([np.pad (c, (0, n - len (c))) for c in channels])

    if trimmed:
        # A noise floor that wanders by more than the margin keeps the whole file;
        # "seconds" then gives where the tail has been seen to reach the floor.
        n = min (tail_end (audio, rate), int (recipe.get ("seconds", 30) * rate))
        audio = audio[:, :n]

    # A short fade at the end, in case the recording stops mid-tail; a long one where
    # a 16-bit source has run out of resolution.
    fade = min (n, int ((0.3 * n) if recipe.get ("fadeTail") else (0.05 * rate)))
    audio[:, n - fade:] *= np.linspace (1.0, 0.0, fade)

    audio *= 10 ** (-1 / 20) / max (np.max (np.abs (audio)), 1e-9)
    write_flac (OUT / f"{space_id}.flac", audio, rate)

    if any (key in recipe for key in ("bformat", "left_bformat", "left_array", "left_sphere", "left_sofa", "probe", "car")):
        build_spatial (space_id, recipe, source_dir, n, fade)


def ambix (wxyz, rate):
    """W, X, Y, Z in AmbiX order (W, Y, Z, X), W scaled to the pressure X, Y and Z
    are measured against, as decode_bformat scales it."""
    w, x, y, z = wxyz
    onset = int (np.argmax (np.abs (w) > 0.3 * np.max (np.abs (w))))
    late = slice (onset + int (0.08 * rate), onset + int (0.4 * rate))
    gain = np.sqrt ((np.sum (x[late] ** 2) + np.sum (y[late] ** 2) + np.sum (z[late] ** 2)) / np.sum (w[late] ** 2))
    return [w * gain, y, z, x]


def build_spatial (space_id, recipe, source_dir, n, fade):
    """The B-format original of a space decoded from one, as <id>.foa.flac, so the
    plugin can stand a virtual microphone of any pattern, turned any way, at the
    captured spot: four AmbiX channels, or eight (the left source's four, then the
    right's) for a space recorded with a source on each side. Trimmed and faded as the
    stereo file is, and peak-normalised on its own (the plugin matches the levels)."""
    channels = []
    if "left_array" in recipe:
        positions = local (source_dir, recipe["positions"])
        for side in ("left_array", "right_array"):
            capsules, rate = read (local (source_dir, recipe[side]), 8)
            channels += ambix (array_bformat (capsules, positions, recipe["receiver"]), rate)
    if "left_sphere" in recipe:
        positions = local (source_dir, recipe["positions"])
        for side in ("left_sphere", "right_sphere"):
            sphere, omni = (local (source_dir, url) for url in recipe[side])
            audio, rate = sphere_spot (sphere, omni, positions, recipe["receiver"])
            channels += ambix (audio, rate)
    for side in [s for s in ("left_sofa", "right_sofa") if s in recipe]:
        audio, rate = sofa_spot (*(local (source_dir, url) for url in recipe[side]), recipe.get ("turn", 0))
        channels += ambix (audio, rate)
    if "probe" in recipe:
        audio, rate = probe_bformat (local (source_dir, recipe["probe"]), recipe["source"], recipe.get ("quieten", False))
        channels += ambix (audio, rate)
    if "bformat" in recipe:
        audio, rate = first_order (local (source_dir, recipe["bformat"]), recipe)
        channels += ambix (audio, rate)
    if "left_bformat" in recipe:
        sources, rate = first_orders (recipe, source_dir)
        for audio in sources:
            channels += ambix (audio, rate)
    for url in recipe.get ("car", []):
        (w, x, y, z), rate = car_bformat (local (source_dir, url)) # its W is the pressure already
        channels += [w, y, z, x]
    m = max (len (c) for c in channels)
    audio = np.stack ([np.pad (c, (0, m - len (c))) for c in channels])[:, :n].copy()
    audio = np.pad (audio, ((0, 0), (0, n - audio.shape[1])))
    audio[:, n - fade:] *= np.linspace (1.0, 0.0, fade)
    audio *= 10 ** (-1 / 20) / max (np.max (np.abs (audio)), 1e-9)
    write_flac (OUT / f"{space_id}.foa.flac", audio, rate)


def write_flac (target, audio, rate):
    OUT.mkdir (parents=True, exist_ok=True)
    n = audio.shape[1]
    subprocess.run (["ffmpeg", "-v", "error", "-y", "-f", "f32le", "-ar", str (rate), "-ac", str (audio.shape[0]),
                     "-ch_layout", {2: "stereo", 4: "quad", 8: "7.1"}[audio.shape[0]],
                     "-i", "-", "-map_metadata", "-1", "-c:a", "flac", "-sample_fmt", "s32", "-bits_per_raw_sample", "24",
                     "-compression_level", "12", str (target)],
                    input=audio.T.astype ("<f4").tobytes(), check=True)
    shown = target.relative_to (ROOT) if target.is_relative_to (ROOT) else target
    print (f"{shown}: {audio.shape[0]} channels, {rate} Hz, {n / rate:.2f} s, {target.stat().st_size // 1024} KB")


def main():
    parser = argparse.ArgumentParser (description=__doc__.split ("\n")[0])
    parser.add_argument ("source_dir", type=pathlib.Path)
    parser.add_argument ("--download", action="store_true", help="fetch the source recordings first")
    parser.add_argument ("--analyse", type=pathlib.Path, help="the drenched_analyse_library tool")
    parser.add_argument ("--only", action="append", metavar="ID", help="build only this space (repeat for more)")
    parser.add_argument ("--newer", type=pathlib.Path, metavar="OUT_DIR",
                         help="build the spaces of library/newer.json into OUT_DIR, with their spaces.json")
    args = parser.parse_args()

    global MANIFEST, OUT
    if args.newer:
        check_newer()
        MANIFEST, OUT = NEWER, args.newer / "ir"

    listed = {space["id"] for space in json.loads (MANIFEST.read_text (encoding="utf-8"))}
    if args.newer:
        args.only = args.only or sorted (listed)
        if not args.only:
            sys.exit (f"{NEWER.relative_to (ROOT)} lists no spaces")
    elif not args.only:
        # Spaces published after a release are built only with --newer.
        newer = {space["id"] for space in json.loads (NEWER.read_text (encoding="utf-8"))}
        args.only = [space_id for space_id in SOURCES if space_id not in newer]
    chosen = {space_id: recipe for space_id, recipe in SOURCES.items() if not args.only or space_id in args.only}

    for space_id in args.only or []:
        if space_id not in SOURCES:
            sys.exit (f"{space_id} is not a space this script builds")

    if args.download:
        args.source_dir.mkdir (parents=True, exist_ok=True)
        for recipe in chosen.values():
            for url in urls (recipe):
                target = local (args.source_dir, url)
                if not target.exists():
                    download (url, target)

    for space_id, recipe in chosen.items():
        if space_id not in listed:
            sys.exit (f"{space_id} is not in {MANIFEST.relative_to (ROOT)}")
        build (space_id, recipe, args.source_dir)

    if args.analyse:
        analyse (args.analyse, args.newer, set (chosen))

    if args.newer:
        write_listing (args.newer, set (chosen))


def check_newer():
    """Spaces of library/newer.json must not clash with the bundled ones, and must
    carry what the plugin asks of a downloaded space."""
    bundled = {space["id"] for space in json.loads ((ROOT / "library" / "library.json").read_text (encoding="utf-8"))}
    for space in json.loads (NEWER.read_text (encoding="utf-8")):
        problem = None
        if not re.fullmatch (r"[a-z0-9-]{1,64}", space["id"]):
            problem = "its id may use only a-z, 0-9 and -, up to 64 characters"
        elif space["id"] in bundled:
            problem = "it is already bundled (library/library.json)"
        elif not NEWER_LICENCES.match (space.get ("licence", "")):
            problem = "its licence is not CC0 1.0, CC BY, MIT or BSD"
        elif not space.get ("licenceUrl", "").startswith ("https://"):
            problem = "its licenceUrl is not https"
        elif not space.get ("name") or not space.get ("credit"):
            problem = "it has no name or credit"
        if problem:
            sys.exit (f"{space['id']}: {problem}")


def write_listing (out, built):
    """OUT_DIR/spaces.json: library/spaces.json with the spaces just built in it."""
    listing = json.loads (LISTING.read_text (encoding="utf-8"))
    entries = {space["id"]: space for space in listing["spaces"]}
    for space in json.loads (NEWER.read_text (encoding="utf-8")):
        if space["id"] not in built:
            continue
        entry = {k: v for k, v in space.items() if k != "fixedSize"}
        for kind, name in (("", f"{space['id']}.flac"), ("spatial", f"{space['id']}.foa.flac")):
            path = out / "ir" / name
            if not path.exists():
                continue
            data = path.read_bytes()
            key = (lambda k: kind + k[0].upper() + k[1:]) if kind else (lambda k: k)
            entry[key ("file")] = name
            entry[key ("sha256")] = hashlib.sha256 (data).hexdigest()
            entry[key ("bytes")] = len (data)
        entries[space["id"]] = entry
    listing["spaces"] = [entries[k] for k in sorted (entries)]
    (out / "spaces.json").write_text (json.dumps (listing, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")
    print (f"{out / 'spaces.json'}: {len (entries)} spaces")


def analyse (tool, newer=None, built=()):
    folder = MANIFEST.parent
    if newer:
        # The tool reads library.json and ir/ from one folder.
        folder = newer
        spaces = [s for s in json.loads (MANIFEST.read_text (encoding="utf-8")) if s["id"] in built]
        (folder / "library.json").write_text (json.dumps (spaces), encoding="utf-8")
    measured = json.loads (subprocess.run ([str (tool), str (folder)], check=True, capture_output=True, text=True).stdout)
    spaces = json.loads (MANIFEST.read_text (encoding="utf-8"))
    for space in spaces:
        if space["id"] not in measured:
            continue
        result = measured[space["id"]]
        space["bands"] = [round (b, 2) for b in result["bands"]]
        if not space.get ("fixedSize"):
            for key in ("W", "D", "H"):
                space[key] = round (result[key], 1)
        print (f"{space['id']}: RT60 {space['bands'][3]} s at 500 Hz")
    write_manifest (spaces)


def write_manifest (spaces):
    """One block per space and one line per field, so diffs stay readable."""
    blocks = ["  {" + ",\n   ".join (f"{json.dumps (k)}: {json.dumps (v, ensure_ascii=False)}" for k, v in space.items()) + "}"
              for space in spaces]
    MANIFEST.write_text ("[\n" + ",\n".join (blocks) + "\n]\n", encoding="utf-8")


if __name__ == "__main__":
    main()
