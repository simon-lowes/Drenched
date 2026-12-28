# Third-party software

Drenched is proprietary software. All rights reserved.

It is built with the following third-party components. Each is licensed for
use in closed-source commercial software. GPL-licensed code must never be
added to this repository.

| Component | Use | Licence |
| --- | --- | --- |
| [JUCE](https://juce.com) 9 | Plugin wrappers, GUI, platform layer | JUCE Starter or paid JUCE licence (not the AGPL option) |
| [clap-juce-extensions](https://github.com/free-audio/clap-juce-extensions) | CLAP format | MIT |
| [CLAP](https://github.com/free-audio/clap) | CLAP format | MIT |
| [clap-helpers](https://github.com/free-audio/clap-helpers) (inside clap-juce-extensions) | CLAP format | MIT |
| [Catch2](https://github.com/catchorg/Catch2) | Unit tests (not shipped) | BSL-1.0 |
| [Playwright](https://playwright.dev) | Interface tests in a browser (not shipped) | Apache-2.0 |
| [h5py](https://www.h5py.org), [NumPy](https://numpy.org) | Writing the small SOFA test files in `tests/data` (a script run by hand; not built or shipped) | BSD-3-Clause |
| [pffft](https://github.com/marton78/pffft) | FFT for convolution | BSD-style FFTPACK licence (Julien Pommier, Hayati Ayguen, Dario Mambro, UCAR) |
| [r8brain-free-src](https://github.com/avaneev/r8brain-free-src) 6.5 | Resampling loaded impulse responses | MIT (Aleksey Vaneev) |
| Ooura FFT (inside r8brain-free-src) | FFT for the resampler | Free for any use, including commercial (Takuya Ooura) |
| [Monocypher](https://monocypher.org) 4.0.2 | Checking the signature on activation codes (Ed25519) | BSD-2-Clause or CC0-1.0, used under CC0 (Loup Vaillant, Michael Savage, Fabio Scotoni) |
| [libmysofa](https://github.com/hoene/libmysofa) 1.3.5 | Reading SOFA impulse response files | BSD-3-Clause (Symonics GmbH, Christian Hoene) |
| [miniz](https://github.com/richgel999/miniz) 3.0.2 (its inflater only) | Decompressing SOFA files | MIT (Rich Geldreich, RAD Game Tools, Valve Software) |
| [Microsoft WebView2 SDK](https://developer.microsoft.com/microsoft-edge/webview2/) 1.0.2903.40 | Interface web view on Windows (loader linked statically) | BSD-3-Clause-style (Microsoft Corporation; text in the NuGet package, copied to `packaging/licences/`) |
| [pluginval](https://github.com/Tracktion/pluginval) 1.0.4 | Plug-in validation in CI only: built and run as a separate program, never linked or shipped | GPL-3.0 |
| [clap-validator](https://github.com/free-audio/clap-validator) 0.3.2 | CLAP validation in CI only (not shipped) | MIT |
| [FFmpeg](https://ffmpeg.org) with [soxr](https://sourceforge.net/projects/soxr/), [NumPy](https://numpy.org), [h5py](https://www.h5py.org) | Preparing the recorded-space library in `tools/library/build_library.py` (separate programs run by hand; not linked or shipped) | FFmpeg LGPL/GPL builds, soxr LGPL-2.1, NumPy and h5py BSD-3-Clause |

JUCE compiles these into the plug-in from its own source tree:

| Component | Use | Licence |
| --- | --- | --- |
| [VST3 SDK](https://github.com/steinbergmedia/vst3sdk) | VST3 format | MIT (Steinberg Media Technologies) |
| [Audio Unit SDK](https://github.com/apple/AudioUnitSDK) | Audio Unit format (macOS) | Apache-2.0 (Apple) |
| [FLAC](https://xiph.org/flac/), [Ogg, Vorbis](https://xiph.org), [Opus, opusfile, libopusenc](https://opus-codec.org) | Reading compressed impulse responses | BSD-3-Clause (Xiph.Org Foundation and contributors) |
| [zlib](https://zlib.net) | Compression | zlib (Jean-loup Gailly, Mark Adler) |
| [libpng](http://www.libpng.org/pub/png/libpng.html) | Images | libpng licence |
| [libjpeg](https://ijg.org) | Images | IJG licence (this software is based in part on the work of the Independent JPEG Group) |
| [libwebp](https://chromium.googlesource.com/webm/libwebp) | Images | BSD-3-Clause (Google) |
| [HarfBuzz](https://harfbuzz.github.io) | Text shaping | MIT ("Old MIT") |
| [SheenBidi](https://github.com/Tehreer/SheenBidi) | Bidirectional text | Apache-2.0 (Muhammad Tayyab Akram) |
| [LunaSVG](https://github.com/sammycage/lunasvg), [PlutoVG](https://github.com/sammycage/plutovg) | SVG drawing | MIT (Samuel Ugochukwu) |

The r8brain-free-src (MIT) licence requires its copyright and permission
notice in copies of the software; the installer's licence page must include
it.

The pffft licence requires its copyright notices and disclaimer to be
reproduced in documentation shipped with binaries; the installer's licence
page must include them.

The libmysofa (BSD-3-Clause) licence likewise requires its copyright notice,
conditions and disclaimer in documentation shipped with binaries; the
installer's licence page must include them, as must miniz's (MIT) notice.
libmysofa's test files are used by the tests only and not shipped.

The installers show all of these in full on their licence page, and the Windows one
installs them beside the app: `packaging/third-party-licences.txt`, built by
`tools/third_party_licences.py` from this file and each component's licence. Rebuild it
whenever this file or a dependency changes. The Windows installer is made with
[Inno Setup](https://jrsoftware.org/isinfo.php) (Inno Setup License, free for commercial
use), whose setup program ships inside it.

## Typefaces

The interface embeds these typefaces, all under the
[SIL Open Font Licence 1.1](source/ui/fonts/LICENSE-OFL.txt), as Latin
subsets from the [Fontsource](https://fontsource.org) packages. IBM Plex is the
exception: "Plex" is a Reserved Font Name, which a modified copy (such as another
party's subset) may not use, so it is IBM's own unmodified Latin-1 web subsets
(`@ibm/plex-sans` 1.1.0, `@ibm/plex-mono` 2.5.0). Keep it that way if they are updated.

| Typeface | Author |
| --- | --- |
| Fraunces | Undercase Type |
| Inter | Rasmus Andersson |
| IBM Plex Sans, IBM Plex Mono | IBM |
| Instrument Sans | Rodrigo Fuenzalida, Jordan Egstad |
| Geist, Geist Mono | Vercel |
| Space Grotesk | Florian Karsten |
| JetBrains Mono | JetBrains |
| Hanken Grotesk | Alfredo Marco Pradil, Hanken Design Co. |

## Recorded spaces

The bundled impulse responses in `library/ir/` are recordings published by
others under licences that allow use in a commercial product. Each is credited
in the plugin (space menu, Recording credits) and in
[library/README.md](library/README.md).

| Recordings | Spaces | Licence |
| --- | --- | --- |
| [MAIR library](https://github.com/APL-Huddersfield/MAIR-Library-and-Renderer): Hyunkook Lee and Connor Millns, Applied Psychoacoustics Lab, University of Huddersfield (2017) | St Paul's Hall, Huddersfield (five microphone setups) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [360° Binaural Room Impulse Response (BRIR) Database for 6DOF spatial perception research](https://zenodo.org/records/2641166): Bogdan Bacila and Hyunkook Lee, Applied Psychoacoustics Lab, University of Huddersfield (2019) | St Paul's Hall, Huddersfield (coincident pair, and the hall's spot mics) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [OpenAIR library](https://www.openair.hosted.york.ac.uk/) (www.openairlib.net), Audiolab, University of York, with the recordists each space's page names (listed in [library/README.md](library/README.md)); copied from audEERING's public mirror (`audb-public`, openair 1.0.0) | Jack Lyons Concert Hall, Spokane Woman's Club, Dixon Studio Theatre, York Minster, Lady Chapel St Albans, St Patrick's Patrington, St Margaret's York, Heslington Church, Spring Lane Stairwell, Hamilton Mausoleum, Tyndall Bruce Monument, Terry's Factory Warehouse, Terry's Typing Room, R1 Reactor Hall, Genesis 6 Studio Live Room, Elveden Hall Smoking Room, York Guildhall Council Chamber, Innocent Railway Tunnel, Gill Heads Mine, Hoffmann Lime Kiln, Newgrange, University of York Sports Hall, Falkland Palace Royal Tennis Court, Alcuin College Courtyard, Troller's Gill | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [AIR database](https://www.iks.rwth-aachen.de/en/research/tools-downloads/databases/aachen-impulse-response-database/): Marco Jeub, Magnus Schäfer, Hauke Krüger, Christoph M. Nelke, Christophe Beaugeant and Peter Vary, Institute of Communication Systems, RWTH Aachen University; copied from audEERING's public mirror (`audb-public`, air 1.4) | Aula Carolina, Office and Lecture Room, Aachen | [MIT](https://opensource.org/licenses/MIT) |
| [Detmold SRIR database](https://zenodo.org/records/4116247): Sebastia Vicenc Amengual Gari, Banu Sahin, Dusty Eddy and Malte Kob, Detmold University of Music (2020) | Detmold Konzerthaus (front stalls, mid hall), Brahmssaal, Sommertheater | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [ARVERIR](https://zenodo.org/records/20098848): Federico Miotello, Gioele Greco, Paolo Ostan, Francesca Del Gaudio, Luca Comanducci, Raffaele Malvermi, Mirco Pezzoli and Fabio Antonacci, Politecnico di Milano (2026) | Arvedi Auditorium, Cremona | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [ChurchIR](https://zenodo.org/records/14901751): Riccardo Giampiccolo, Sofia Parrinelli and Fabio Antonacci, Politecnico di Milano (2025) | Ss. Marcellino e Pietro, Cremona | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [WDR broadcast studios compilation](https://zenodo.org/records/3930833): P. Stade, B. Bernschütz and M. Rühl, TH Köln (2012) | WDR Großer Sendesaal (ORTF, spaced omnis), WDR Kleiner Sendesaal | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [St Nicholas Chapel measurements](https://zenodo.org/records/23312556): Martin Zerwas and Selin Kayku (2026) | St Nicholas Chapel, Aachen Cathedral | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [Sant Climent de Taüll impulse responses](https://zenodo.org/records/3558319): Adrià M. Cassorla, Gavin Kearney and Damian T. Murphy (2019) | Sant Climent de Taüll, Vall de Boí | [CC BY 2.0](https://creativecommons.org/licenses/by/2.0/) |
| [A High-Resolution Spatial Room Impulse Response Database](https://zenodo.org/records/5031335): Tim Lübeck, Johannes M. Arend and Christoph Pörschmann, TH Köln (2021) | Audimax and Classroom, TH Köln | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [RSoANU room impulse response dataset](https://zenodo.org/records/10720345): Grace Chesworth, Amy Bastine and Thushara Abhayapala, Australian National University (2024) | ANU Recording Studio, Felt and Wood Walls | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [OK5: spatial room impulse responses from 25 spaces in our work environment](https://zenodo.org/records/18622201): Sergio de las Heras, Nils Meyer-Kahlen, Tapio Lokki and Johannes M. Arend, Aalto University (2026) | Stair Hall, Stairwell, Corridor, Lecture Hall, Lecture Room and Washroom, Otakaari 5 (published after a release, downloaded in the plugin) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [Acoustic measurements in the ancient open-air theatre of Tyndaris](https://zenodo.org/records/7928804): Arianna Astolfi, Elena Bo and Louena Shtrepi, Politecnico di Torino (2023) | Ancient Theatre of Tyndaris (published after a release, downloaded in the plugin) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [IOT-SRIR: A Dataset of Spatial Room Impulse Responses Across an Indoor-Outdoor Transition](https://zenodo.org/records/24275634): Paul Popp, Lukas Treybig, Georg Stolz, Johannes Fried, Florian Klein and Stephan Werner, Technische Universität Ilmenau (2026) | University Hallway and Outside the Hallway Door, Ilmenau (published after a release, downloaded in the plugin) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [AIRCHIVE IR library](https://zenodo.org/records/23091674): Noh Seung Ju (2026), https://doi.org/10.5281/zenodo.23066420; the crypt was measured and recorded with kind permission of the Dom zu Salzburg | Salzburg Cathedral Crypt (main room, side room, entrance), Frohnburg Palace Hall (near, far end), Scharfling Railway Tunnel (published after a release, downloaded in the plugin) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [Sonic Palimpsest Impulse Response library](https://research.kent.ac.uk/sonic-palimpsest/impulse-responses/) © 2022 by the Sonic Palimpsest team, University of Kent | Chatham Historic Dockyard: Ropery, Tarred Yarn Store, Covered Slip (ground floor, upper floor near and far), HMS Cavalier (rear and front mess), HM Submarine Ocelot (front, rear), Commissioner's House (landing, drawing room, billiard room, cellar) and Air Raid Shelter (centre, ends) (published after a release, downloaded in the plugin) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [Spatial Acoustic Impulse Response Dataset of the Main Auditorium, Musical Theatre in Gdynia](https://doi.org/10.34808/xchx-nq11): Bartłomiej Mróz, Marek Swarcewicz and Bartosz Repiński, Gdańsk University of Technology (2026) | Gdynia Musical Theatre (amphitheatre, stalls, balcony, and more seats as extra spots) (published after a release, downloaded in the plugin) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [University of Rochester room impulse response dataset](https://doi.org/10.60593/ur.d.26801089.v2): Jenna Rutowski, Tre DiPassio, Benjamin R. Thompson, Michael C. Heilemann and Mark F. Bocko, University of Rochester (2024) | Mixing Room, Studio Control Room, Studio Live Room, Tall Live Room, Lecture and Concert Hall, Eastman Theatre, University Chapel, Glass Atrium and Tower Rotunda, Rochester (published after a release, downloaded in the plugin) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [House of Commons - Acoustic Reconstruction 1820-34](https://doi.org/10.5281/zenodo.7560885): Aglaia Foteinou, Damian Murphy and John P. D. Cooper, University of York (2023) | House of Commons Chamber, London, and Holywell Music Room, Convocation House and Divinity School, Oxford (published after a release, downloaded in the plugin) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [Motus](https://zenodo.org/records/4923187): Georg Götz, Sebastian J. Schlecht and Ville Pulkki (2021) | Motus Room, Bare and Furnished | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [BBC Maida Vale impulse response dataset](https://zenodo.org/records/10020866): Gavin Kearney, Helena Daffern, Patrick Cairns, Anthony Hunt, Ben Lee, Jacob Cooper, Panos Tsagkarakis, Tomasz Rudzki and Daniel Johnston, University of York, with BBC R&D (2023) | Maida Vale Studio 4, Maida Vale Studio 5 | [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/) |

The changes made to each recording (B-format decoding, array encoding,
resampling, trimming, channel mapping, normalising) are listed in [library/README.md](library/README.md)
and under Recording credits in the plugin.

The MIT licence of the AIR database requires its copyright notice and
permission notice in copies; the installer's licence page must include them.
The permission notice is the standard MIT text below. The copyright line must
be taken word for word from the `LICENSE` file in the original AIR release
(`air_database_release_1_4.zip` from the IKS site), which the mirror does not
carry; until it is, credit it as copyright the AIR database authors, Institute
of Communication Systems, RWTH Aachen University.

> Permission is hereby granted, free of charge, to any person obtaining a copy
> of this software and associated documentation files (the "Software"), to deal
> in the Software without restriction, including without limitation the rights
> to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
> copies of the Software, and to permit persons to whom the Software is
> furnished to do so, subject to the following conditions:
>
> The above copyright notice and this permission notice shall be included in
> all copies or substantial portions of the Software.
>
> THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
> IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
> FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
> AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
> LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
> OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
> SOFTWARE.

## Test sounds

The dry sounds in `library/sounds/`, which the play buttons put through a
space, are short passages of recordings published by others under licences that
allow use in a commercial product. Each is credited in the plugin (Recording
credits).

| Recordings | Sounds | Licence |
| --- | --- | --- |
| [Anechoic Pop-Rock Recordings](https://zenodo.org/records/24696828): Will John Cassidy, Russell Mason, Pedro Lladó and Enzo De Sena, University of Surrey, and Philip Coleman and Satvik Venkatesh, L-Acoustics (2026) | Drums, Snare | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [GuitarSet](https://zenodo.org/records/3371780): Qingyang Xi, Rachel M. Bittner, Xuzhou Ye and Juan P. Bello, New York University, and Johan Pauwels, Queen Mary University of London (2019) | Guitar | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [Anechoic recordings of Italian opera](https://zenodo.org/records/3628247): Dario D'Orazio, University of Bologna (2020) | Voice, Orchestra | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [TSP Speech Database](https://www.mmsp.ece.mcgill.ca/Documents/Data/): Peter Kabal, McGill University (2018) | Speech | BSD-2-Clause, below |

The changes made to all of them: one passage cut out, faded at both ends, made
mono at 48 kHz and 16 bits, and set to a common level. The drums are single hits
of the kit, put into a beat of our own: the recording is of someone else's song,
so no bar of it and none of its other instruments is used. The voice and the
orchestra play Verdi ("Di tale amor, che dirsi", from Il trovatore, 1853), which
is out of copyright.

The TSP Speech Database asks for its licence in what comes with a product:

> Copyright (c) 2018 Peter Kabal
> All rights reserved.
>
> Redistribution and use in source and binary forms, with or without modification,
> are permitted provided that the following conditions are met:
>
> 1. Redistributions of source code must retain the above copyright notice, this
> list of conditions and the following disclaimer.
>
> 2. Redistributions in binary form must reproduce the above copyright notice,
> this list of conditions and the following disclaimer in the documentation and/or
> other materials provided with the distribution.
>
> THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
> AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
> IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
> ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
> LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
> CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
> SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
> INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
> CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING
> IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY
> OF SUCH DAMAGE.

## Scene model

`library/scene/places365.drsn` is the Places365 scene recognition network
(ResNet-18 trained on Places365, with the SUN scene-attribute weights), which
Describe a room uses to tell what kind of place a photograph shows. It is
published by MIT CSAIL at [places2.csail.mit.edu](http://places2.csail.mit.edu)
and [github.com/CSAILVision/places365](https://github.com/CSAILVision/places365)
under [CC BY](https://creativecommons.org/licenses/by/4.0/), which asks for
credit: it is credited in the plugin (Recording credits) and in
[library/scene/README.md](library/scene/README.md). Cite: Bolei Zhou, Agata
Lapedriza, Aditya Khosla, Aude Oliva and Antonio Torralba, "Places: A 10
million Image Database for Scene Recognition", IEEE Transactions on Pattern
Analysis and Machine Intelligence, 2017. The scene attributes follow Genevieve
Patterson and James Hays, "SUN Attribute Database: Discovering, Annotating,
and Recognizing Scene Attributes", CVPR 2012.

The published PyTorch weights are converted by `tools/scene/convert_places365.py`
(weights quantised to 8 bits per output channel, batch normalisation folded
in) into the plugin's own file, read by `source/engine/src/SceneNet.cpp`; no
machine-learning runtime ships. The converter needs
[PyTorch](https://pytorch.org) (BSD-3-Clause) and NumPy, run by hand and not
shipped.

The category and attribute names inside the model file (`categories_places365.txt`,
`IO_places365.txt`, `labels_sunattribute.txt` from the CSAILVision/places365
repository) are under the MIT licence, Copyright (c) 2017 Bolei Zhou and MIT
CSAIL Computer Vision; the text is in
[library/scene/LICENSE-places365-lists.txt](library/scene/LICENSE-places365-lists.txt)
and in the licences file the installers ship.

## Images

The pictures in `source/ui/spaces/`, but for the photographs below, are
photorealistic illustrations generated with AI (Google Gemini, November 2026) for
this project. Each recorded space has its own picture in
`source/ui/spaces/rooms/` (`library.json` names it as `pic`), made from a
description of that room or place: an impression of it, not a record of how it
looks. The pictures of the kinds of space (`chapel.jpg`, `garage.jpg`,
`hall.jpg`, `outdoor.jpg`, `room.jpg`, `underground.jpg`, `vehicle.jpg`), shown
for the modelled spaces and for recorded ones without a picture of their own,
and `user.jpg` and `welcome.jpg` depict a kind of space, not a real room;
`chapel.jpg`, `garage.jpg` and `room.jpg` were made again in December 2026 with
OpenAI's GPT Image 2.5, through ElevenLabs, so that they look like a small stone
chapel, a car park and a studio live room, and `rooms/sp-tyndaris-theatre.jpg`,
`rooms/sp-taull-climent.jpg` and `rooms/sp-gdynia-theatre.jpg` were made the
same way, from descriptions of the Ancient Theatre of Tyndaris, of Sant Climent
de Taüll and of the Musical Theatre in Gdynia. In December 2026
`rooms/sp-aachen-stnicholas.jpg`, `rooms/sp-arvedi.jpg`,
`rooms/sp-maida-vale-4.jpg`, `rooms/sp-maida-vale-5.jpg`,
`rooms/sp-thk-audimax.jpg` and `rooms/sp-thk-classroom.jpg` were made with
Google Gemini, from descriptions of those rooms, replacing the kind picture (or,
for Arvedi, an earlier illustration) that did not look like the place.
`vehicle.jpg` and `rooms/sp-closed-car-behind.jpg`, the inside of a small car
seen towards the front and towards the back, were made in December 2026 on our
own computers with Z-Image-Turbo by Tongyi-MAI, a model under the Apache License
2.0 that is not part of Drenched, and so were twelve rooms, from descriptions of
them: `rooms/sp-commons-chamber.jpg`, `rooms/sp-oxford-convocation.jpg`,
`rooms/sp-oxford-divinity.jpg`, `rooms/sp-oxford-holywell.jpg` and, at the
University of Rochester, `rooms/sp-rochester-chapel.jpg`,
`rooms/sp-rochester-control.jpg`, `rooms/sp-rochester-eastman.jpg`,
`rooms/sp-rochester-hall.jpg`, `rooms/sp-rochester-live.jpg`,
`rooms/sp-rochester-live-tall.jpg`, `rooms/sp-rochester-mixing.jpg` and
`rooms/sp-rochester-rotunda.jpg`. The 24 pictures in `source/ui/spaces/things/`,
which the Through window shows, were made with it as well: each depicts a kind of
thing, such as a telephone or a closed door, not one make of it. The originals,
with their prompts and Content Credentials (C2PA) where the generator gave them,
are kept outside the plugin; the copies here are re-encoded, so they no longer
carry that metadata.

Twenty-six pictures in `source/ui/spaces/rooms/` are photographs of the places themselves,
used under these licences:

| Pictures | Source | Licence | Changes |
|---|---|---|---|
| `sp-salzburg-crypt.jpg`, `sp-frohnburg-hall.jpg`, `sp-scharfling-tunnel.jpg` | With the recordings of those places, in the [AIRCHIVE IR library](https://zenodo.org/records/23091674) by Noh Seung Ju (2026): `photo_DK_O02.jpg`, `photo_FB_O02.jpg`, `photo_TN_O03.jpg` | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) | Cropped to a square, scaled, toned |
| `sp-chatham-ropery.jpg`, `sp-chatham-yarn-store.jpg`, `sp-chatham-slip.jpg`, `sp-chatham-destroyer.jpg`, `sp-chatham-landing.jpg`, `sp-chatham-drawing-room.jpg`, `sp-chatham-billiard-room.jpg`, `sp-chatham-cellar.jpg`, `sp-chatham-shelter.jpg` | With the recordings of those places, in the [Sonic Palimpsest Impulse Response library](https://research.kent.ac.uk/sonic-palimpsest/impulse-responses/) © 2022 by the Sonic Palimpsest team, University of Kent | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) | Cropped, toned and a little grain added, and all but the shelter's enlarged, partly with an upscaling model (Swin2SR, which is not part of Drenched) |
| `sp-chatham-submarine.jpg` | The control room of HMS Ocelot: [Ocelot-Periscopes.JPG](https://commons.wikimedia.org/wiki/File:Ocelot-Periscopes.JPG) by ClemRutter (Wikimedia Commons, April 2007) | [CC BY 2.5](https://creativecommons.org/licenses/by/2.5/), one of the licences it is offered under | Scaled, toned, a little grain added |
| `sp-otakaari-stair-hall.jpg`, `sp-otakaari-stairwell.jpg`, `sp-otakaari-corridor.jpg`, `sp-otakaari-lecture-hall.jpg`, `sp-otakaari-lecture-room.jpg`, `sp-otakaari-washroom.jpg` | With the recordings of those rooms, in the [OK5 dataset](https://zenodo.org/records/18622201) by Sergio de las Heras, Nils Meyer-Kahlen, Tapio Lokki and Johannes M. Arend, Aalto University (2026): `pictures.zip` | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) | Scaled, toned; three of them cropped, and the maker's name on the washroom's soap dispenser smoothed out |
| `sp-ilmenau-hallway.jpg`, `sp-ilmenau-doorway.jpg` | With the recordings of that place, in the [IOT-SRIR dataset](https://zenodo.org/records/24275634) by Paul Popp, Lukas Treybig, Georg Stolz, Johannes Fried, Florian Klein and Stephan Werner, Technische Universität Ilmenau: `Kirchhoff_indoor_2.jpg`, `Kirchhoff_outdoor.jpg` | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) | Scaled, toned |
| `sp-anu-studio-felt.jpg`, `sp-anu-studio-wood.jpg` | With the recordings of that studio, in the [RSoANU dataset](https://zenodo.org/records/10720345) by Grace Chesworth, Amy Bastine and Thushara Abhayapala, Australian National University (2024): the two panoramas of its documentation | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) | Cropped to a part of the panorama, scaled, toned |
| `sp-motus-bare.jpg`, `sp-motus-furnished.jpg` | With the recordings of that room, in the [Motus dataset](https://zenodo.org/records/4923187) by Georg Götz, Sebastian J. Schlecht and Ville Pulkki, Aalto University (2021): the 360-degree photographs `0171_sph_img.jpeg` and `0020_sph_img.jpeg`. The first is of another of the room's layouts, with a carpet on the floor and absorbers that are out of the picture | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) | An ordinary view made from a part of each, toned |
| `sp-rochester-atrium.jpg` | With the recordings of that place, in the [University of Rochester room impulse response dataset](https://doi.org/10.60593/ur.d.26801089.v2) by Jenna Rutowski, Tre DiPassio, Benjamin R. Thompson, Michael C. Heilemann and Mark F. Bocko, University of Rochester (2024): `Room13View1.jpg` | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) | Cropped to a square, scaled, toned |

Six pictures in `source/ui/spaces/around/`, which the Look around window shows, are photographs too: of the
inside of recorded rooms, all the way round or most of it. They are used under these licences:

| Pictures | Source | Licence | Changes |
|---|---|---|---|
| `around-wdr-large.webp`, `around-wdr-small.webp` | With the recordings of those halls, in the [WDR broadcast studios impulse response compilation](https://zenodo.org/records/3930833) by P. Stade, B. Bernschütz and M. Rühl, TH Köln (2012): the photographs in `LBS_Pano.zip` and `SBS_Pano.zip` | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) | Stitched together from 98 photographs each, cropped, toned |
| `around-motus-bare.webp`, `around-motus-furnished.webp` | With the recordings of that room, in the [Motus dataset](https://zenodo.org/records/4923187) by Georg Götz, Sebastian J. Schlecht and Ville Pulkki, Aalto University (2021): the 360-degree photographs `0001_sph_img.jpeg` and `0020_sph_img.jpeg` | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) | Turned, cropped, colour blotches taken off the walls, toned |
| `around-anu-studio-felt.webp`, `around-anu-studio-wood.webp` | With the recordings of that studio, in the [RSoANU dataset](https://zenodo.org/records/10720345) by Grace Chesworth, Amy Bastine and Thushara Abhayapala, Australian National University (2024): the two panoramas of its documentation | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) | Straightened so that every degree is as wide as the next, a maker's name painted out, toned |

The pixel drawings in `source/ui/spaces/px/` were made for this project.

VST is a registered trademark of Steinberg Media Technologies GmbH.
