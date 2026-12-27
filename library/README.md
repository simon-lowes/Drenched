# Recorded spaces

The spaces bundled in the plugin. Each is an impulse response from a published
collection whose licence allows use in a product that is sold (CC0, CC BY, or
MIT/BSD-style). Share-alike, non-commercial and unlicensed recordings are left
out, and so is anything made for or taken from another reverb product.

- `library.json`: one entry per space, in menu order. The interface shows
  `name`, `no`, `place`, `rec` and `date`; `credit`, `licence` and `source`
  appear under Recording credits; `bands` (RT60 per octave, 63 Hz to 8 kHz)
  and `W`, `D`, `H` (metres) are measured from the recording. `kind` and
  `img` pick the plan drawing and picture: `hall`, `chapel`, `room`, `garage`
  (any bare concrete or industrial space, listed as industrial), `outdoor`
  (open to the sky), `underground` (a tunnel, mine, cave, kiln or buried
  hall) or `vehicle` (the inside of anything that travels; a car's drawing turns
  to the side its `position` says the sound is on). `pic` names the room's own
  picture, `source/ui/spaces/rooms/sp-<pic>.jpg` (an AI impression of that room, or
  a photograph of it where NOTICE.md lists one), shown over the kind's picture. Pictures are dark, because words lie on
  them: a mean of about 40 to 80 of 255, and next to nothing over 166 (0.65), the
  lightest the interface's tests read its words over. `fixedSize` keeps the size
  given instead of the measured one (the real dimensions, or a shoebox of the
  volume the source publishes). `soundsUntil`, seconds after the direct sound, is
  only for a recording its makers faded out or cut off while the room could still be
  heard: how long it is good, after which the plugin carries on as the room was dying away.
  Every other recording is good until it sinks into its own hiss, which the plugin
  finds by itself. The `id` is saved in sessions: never change or reuse one.
- `ir/<id>.flac`: the response, 24-bit, at 44.1 or 48 kHz. Two channels are one
  source recorded in stereo; four are true stereo (left to left, left to right,
  right to left, right to right).
- `ir/<id>.foa.flac`: for a space captured in first-order B-format, its original
  at the same spot, trimmed like the stereo file, in AmbiX order (W, Y, Z, X)
  with W scaled to the pressure the others are measured against; eight channels,
  the left source's four then the right's, for a space recorded with a source on
  each side. The plugin stands the Mics window's mics there, turned and patterned
  as asked, and tells the interface (`spatial`). About 16 MB for the twenty-five such
  spaces.
- `sounds/<id>.flac`: the dry sounds the play buttons put through a space (see Test
  sounds below).

## Rebuilding

    python3 tools/library/build_library.py --download --analyse \
        build/tools/library/drenched_analyse_library_artefacts/Release/drenched_analyse_library \
        /tmp/drenched-library-sources

Build the analysis tool first with
`cmake --build build --target drenched_analyse_library`. The script fetches the
source recordings, assembles each space as `build_library.py` describes, and
writes the measured decay and size into `library.json`. It needs numpy and
ffmpeg (built with soxr). `--only <id>` (repeatable) rebuilds just those spaces.

The St Paul's Hall files come from the MAIR repository on GitHub. The OpenAIR
and AIR files come from audEERING's public copies of those databases
(`audb-public` on Amazon S3: `openair` 1.0.0 and `air` 1.4.x), because the
original servers were not reachable from the build machine; each file is
checked against the MD5 sum in the database's own file table. The Detmold,
ARVERIR, ChurchIR, WDR, St Nicholas Chapel, Maida Vale, Sant Climent de Taüll,
Motus, TH Köln and RSoANU files, and St Paul's Hall's B-format ones, come from their
Zenodo records: the script
reads only the files it needs out of each zip, using HTTP range requests (TH Köln's
are single files, fetched whole), and checks each against the MD5 sum recorded
when it was first fetched. The TH Köln spheres are SOFA files, read with h5py. The
Chatham Historic Dockyard ones are read the same way, out of the zip on Google Drive
that the Sonic Palimpsest library's page links to, the Musical Theatre in Gdynia
ones out of the zip in Gdańsk University of Technology's repository, and the University of
Rochester ones out of the zip in its own.

What the script does to each kind of source:

- OpenAIR stereo files: used as recorded.
- OpenAIR B-format files (W, X, Y, Z): decoded to a coincident pair of virtual
  supercardioids 110 degrees apart. W is matched to X, Y and Z from the diffuse
  part of each file's tail, since the captures differ in how W is scaled.
- OpenAIR B-format pairs: Genesis 6 Studio (the ride's and the hi-hat's
  positions in the drum kit) and York Guildhall (sources 2 and 3, either side
  of the council pews, heard from receiver 1 in the public pews) are each two
  B-format responses, decoded as above, with the source to the microphone's
  left and to its right (from the direct sound's direction), made into one
  true-stereo file.
- OpenAIR open-air and underground spaces: where a site has a response made
  with one loudspeaker and one made with an array of two or four loudspeakers
  pointing different ways, the array's is used.
- AIR: two dummy-head responses from one position, with the head turned so the
  source is 45 degrees to its left and to its right, make one true-stereo file.
  The 16-bit copies end in digital silence, so the last 30 % of the kept tail is
  faded out. The office and lecture room are one dummy-head response each,
  with the source straight ahead, faded the same way.
- Detmold: dummy-head responses. The Konzerthaus spaces (set C, measured with
  the hall's enhancement system off) pair two sources of the loudspeaker
  orchestra into true stereo: S2 and S3 (4 m apart) for the front stalls (seat
  126), S1 and S4 (8 m apart) for mid hall (seat 285). Brahmssaal (row 9) and
  Sommertheater (row 6) use the one stage source. The set A responses with the
  enhancement system's artificial reverberation switched on are left out.
- ARVERIR: each 8-capsule response is encoded to first-order B-format by a
  least-squares fit over its cardioid capsules, at the positions in
  `pos_receivers.csv`, then decoded as for OpenAIR, facing the centre of the
  stage. Seat 10 of row 4, with the first violin's source (S1) on the left and
  the cello's (S4) on the right, makes one true-stereo file. The B-format of both
  (eight channels, X facing the centre of the stage, Z up) is kept as its captured
  spot, so the hall has spot mics.
- ChurchIR: four omni responses in row 5, at the left and right microphone
  positions (about 5 m apart, from the arrival times) with the left and right
  sources, make one true-stereo file. The 32-capsule spherical microphone at the
  centre of that row, with the same two sources, is encoded to first-order B-format
  (a constant and a dipole fitted over the capsules, each order equalised for the
  rigid sphere, lift limited to 20 dB), its reverberant tone matched in third
  octaves to the omni at the same spot, and kept as its captured spot (eight
  channels, X facing the centre of the stage), so the church has spot mics.
- WDR: the ORTF and large AB pairs, with the omni source at the centre of the
  stage, used as recorded.
- St Nicholas Chapel, Aachen: the first-order B-format response at receiver 3 in
  the main hall, 6.5 m from source 1, turned 110 degrees so the pair faces the
  source (the microphone faced away from it), then decoded as for OpenAIR.
- Maida Vale: the first four channels (the first order) of a third-order AmbiX
  response from the studios' VR grids, with the loudspeaker facing north (the
  dataset's ISO 3382 sets are not meant for listening), turned to face the
  source and decoded as for OpenAIR. Studio 4: receiver OA-03 in front of the
  performance area, source PA-19 4 m away. Studio 5: receiver PA-01, source
  PA-7B 4.2 m away. The file names carry the make of the array, so the script
  matches them with a wildcard in its place.
- Sant Climent de Taüll: the first-order B-format response measured in the church
  (not the dataset's computer models) at receiver 4, the farthest from source 1,
  the microphone already facing the source, decoded as for OpenAIR.
- Motus: the first four channels (the first order) of a fourth-order AmbiX response
  from source 1, 1.6 m in front of the array, decoded as for OpenAIR: configuration
  1 (the bare room) and configuration 20 (carpet, shelves, containers and
  absorbers).
- RSoANU (a recording studio at the Australian National University): first-order
  B-format (FuMa) from source 2 at receiver 06x03y, 2.5 m away, with the variable
  walls set to felt and to wood, decoded as for OpenAIR and turned to face the
  source (the microphone's front pointed about 90 degrees from it). The zip and
  folder names carry the make of the microphone, so they are matched with `*`.
- OK5 (Aalto University, Otakaari 5; published after a release, in `newer.json`):
  a probe of six omnis in opposed pairs on three axes, about 25 mm apart. W is
  their mean and X, Y and Z the pairs' differences, integrated (divided by
  2j sin(pi f d / c), floored at 100 Hz); above about 6 kHz the differences alias.
  In the late tail the differences' noise is held to the reverberant field (each
  third octave scaled to the ratio to W seen from 80 to 500 ms). The main stair
  hall, loudspeaker 3 m ahead on the first axis, cut at 1.5 s where the tail meets
  the noise floor. The make of the probe is never named.
  The stairwell, corridor, lecture hall (loudspeaker 8 m ahead), lecture room and
  washroom are made the same way, but instead of being cut at the noise floor, each
  third octave of the tail is turned down from where it nears the background noise so
  it dies away at the rate it had before (`outlast_noise`).
- Ancient theatre of Tyndaris (published after a release, in `newer.json`): mono
  omnis in the seats, so there is no spatial original. Two front-row seats about 9 m
  apart (R6 on the left facing the stage, R9 on the right), the omnidirectional source
  in the orchestra. The noise is 44 to 46 dB down, so each side goes through
  `outlast_noise` on its own. The paper gives 0.59 and 0.52 s at mid frequencies for
  these seats; the finished space measures 0.56 s.
- IOT-SRIR (TU Ilmenau; published after a release, in `newer.json`): six omnis on a
  5 cm radius around a seventh, moved along a line from a hallway out through its open
  door. The array is too wide for B-format above about 1.7 kHz, so there is no spatial
  original: the centre omnis of two positions a metre apart make a spaced pair
  (`omni_pair`), lined up on the direct sound and matched in level.
- AIRCHIVE (Salzburg; published after a release, in `newer.json`): a recorder's own
  coincident pair, so there is no spatial original. Such a pair is narrow (in the
  reverberation of the crypt and the hall its side lies 12 dB under its middle, against
  3 dB for the supercardioid pairs above), so the side is raised by 9 dB, the same for
  every file: the tunnel, narrower than the rooms, stays so. Two recordings of a room
  with the source in different places make true stereo, each brought to one level of
  reverberation (`coincident`). Crypt: sweeps 1 and 2 in the main room, sweep 5 in the
  room beside it, burst 5 at the entrance. Hall: sweeps 5 and 2, which the notes call
  one set-up although their first reflections differ, and bursts 1 and 3 at the far
  end. Tunnel: bursts 2 and 3. A bursting balloon is duller than a loudspeaker's sweep
  (8 dB down at 4 kHz, measured in the crypt and the hall, which have both), so its
  colour is taken out (`AIRCHIVE_BURST`), and what else was heard after a burst (a piece
  of the balloon landing) is turned down to the reverberation around it
  (`without_strays`). Middle and side each go through `outlast_noise`. The sizes are
  estimated from the photographs that come with the recordings. The makes of the
  recorder and the loudspeaker are never named.
- Sonic Palimpsest (Chatham Historic Dockyard; published after a release, in
  `newer.json`): stereo files, so there is no spatial original. The library's page also
  offers a set made for another reverb product, which is not used and was never fetched.
  The ropery, the yarn store and the covered slip were measured with sweeps. The ropery's
  stereo is its makers' own decode of a first-order microphone, and as the file ends
  mid-tail, its end is faded. (At the yarn store and the slip the two sides of that
  decode are partly opposite in the late reverberation, so there the pair of omnis or of
  cardioids is used.) The slip's files were faded out by their makers from 1.5 to 2 s on,
  while its low notes still rang: the hiss over 15 kHz shows how far they were turned
  down, so the fade is undone (`without_fade`) before the tail is carried on
  (`outlast_noise`). The house, the shelter and the ships were measured with bursts,
  whose colour is taken out (`PALIMPSEST_CARDIOIDS`, `PALIMPSEST_OMNIS`, measured
  against the library's other recordings); a burst has next to nothing under 100 Hz, so
  the decay there is the one at 100 Hz (`lowest`). In the ships only the omnis were
  used, and their recorder's limiter held the start of each burst down. How far is
  worked out from the decay after it (`without_limiter`), so the direct sound and first
  reflections may be a few dB out: done to the omnis in the house and the shelter,
  it brings their first 100 ms to within about 3 dB of the cardioids, which heard the
  same bursts cleanly. The house's two sets of files give the same bursts different
  names. The omnis' names are used, because the photographs agree with them, but the
  cardioids' sound. The two bursts in each of the destroyer's messes, and those at the
  shelter's front and rear, make true stereo. The slip's length and width are the
  Dockyard's own figures and the submarine's width is estimated from its published beam; the
  other sizes are estimated from the photographs that come with the recordings. The
  makes of the microphones are never named.
- Musical Theatre in Gdynia (published after a release, in `newer.json`): fifth-order
  AmbiX, the first four channels used. The files hold what the microphone heard of a
  sweep, not the response, and the sweep isn't among them, so `sweeps.py` rebuilds it
  from two numbers and works the response out. Every seat's file is clipped in the
  sweep's low notes; the clipped tops are filled in from what the rest of the recording
  says, until the two agree. The loudspeaker is dull and full in the low middle, which a
  room this dry doesn't hide, so its colour is taken out (`GDYNIA_SPEAKER`, from the
  energy and the decay time of the reverberation at 17 seats). X, Y and Z are held to the
  pressure's decay under 200 Hz, where a rumble the pressure doesn't have hides it
  (`follow_pressure`), and their highs, which lean to the right at every seat, are brought
  to where the middle notes come from (`straightened`). The decay comes out a little longer
  than the 0.75 to 0.85 s its makers give (0.9 to 1.05 s in the middle notes): theirs is of
  the first 30 dB or so, and the hall's decay slows down later on. The size is an estimate
  that matches the published volume. The makes of the microphone and the loudspeaker are
  never named.
- University of Rochester (published after a release, in `newer.json`): fourteen rooms,
  each heard by one measurement microphone at three places for each of two loudspeakers,
  a mono file for each, so there is no spatial original. Two places for each loudspeaker
  make true stereo (`one_microphone`), brought to one level of reverberation, since each
  file is normalised to its direct sound. How loud a room's reverberation starts, by
  frequency, gives the loudspeaker's colour: the five largest rooms agree within 0.8 dB
  from 500 Hz to 6 kHz, and with the maker's chart. It is taken out, with the 9 dB of low
  notes that a corner adds (`ROCHESTER_SPEAKER`). Room 3 and most of room 8 were recorded
  with something duller (`ROCHESTER_DULL`). The files end two seconds after the direct
  sound, which in the rotunda is before it has died away: `soundsUntil` has the plugin
  carry on from there. Used: rooms 2 (without windows), 4, 6, 8, 9, 11, 12, 13 (whose files
  for its second loudspeaker are those for its first again, so it is plain stereo) and 14.
  Left out: the booth of room 1, too dead for a reverb, rooms 2 with windows, 3, 5, 7 and
  10, much like others here. Sizes are the authors' own but for the theatre's, whose
  figures are too large for its 2,326 seats: that is estimated from its seating plan.
  Some of the photographs in the zip carry others' copyright, so none may be used without
  checking whose it is; those taken with a phone in June 2023 are the authors' own.
- House of Commons, Holywell Music Room, Convocation House and Divinity School (published
  after a release, in `newer.json`): measured by the University of York to compare with its
  model of the Commons of 1820-34, which is not used. The responses are in each zip's
  "w-channel" folder; the files beside it are speech played through the room. The Commons
  and Convocation House have two loudspeakers heard at one place, 50 and 80 degrees apart, so they
  make true stereo with a spatial original for each side. Every file was normalised, so the two
  are brought to one level of reverberation, and start together (`first_orders`). The Commons files
  are six channels, 5.1 with an empty centre and LFE between X and Y. Only W was published of
  Holywell, so two loudspeakers and two places make its true stereo (`one_microphone`), without a
  spatial original. The decays agree with those in the authors' paper, and the sizes are its own.
  The York Guildhall chamber in the same record is the one already bundled. The paper's
  photographs are share-alike, so none may be used.
- A closed car (published after a release, in `newer.json`): a 64-capsule spherical
  microphone in the middle of the cabin, at ear height, the doors and windows shut, and a
  loudspeaker in the open 1.5 m from the car, in eight directions one after another. So
  these are what is heard inside a car of something outside it, not of a voice in it, and
  the spaces' words say so. Two of the directions make true stereo: 45 degrees either side
  of straight ahead, and of straight behind (the listener facing the front in both). The
  loudspeakers at the left and the right make a space each. The layout of the capsules
  wasn't published. It is worked out from the recordings (`CAR_CAPSULES`), then the sphere
  is made into first order as for ChurchIR's, with more lift, as the recordings are quiet.
  Their readme doesn't say which way the angles go round: 90 degrees is taken for the left.
  The size of the cabin is an estimate, and the makes of the car and the microphone are
  never named.
- TH Köln (Audimax and classroom): each loudspeaker measured at 2702 points on a
  rigid sphere 8.75 cm in radius, one point at a time. A constant and a dipole
  fitted over the points give the first order, equalised for the rigid sphere as
  for ChurchIR's; the late tail drifts over the hours the points take, so its first
  order comes out stronger than any sound field's and is scaled down, in third
  octaves, to carry no more energy than W. Toned in third octaves to the omni at
  the same spot, turned to face the front (the Audimax sphere 5 degrees), decoded
  as for OpenAIR, the left and right loudspeakers made into true stereo, and kept
  as the captured spot, so both rooms have spot mics.
- St Paul's Hall in B-format (the 360° BRIR database): first-order AmbiX at
  thirteen places on a grid, facing the stage, with one loudspeaker in the middle
  of the stage near its front. The database calls it a concert hall; its authors'
  poster at the AES 146th Convention names it, and its decay is within 3 per cent
  of the ORTF recording's from 250 Hz to 2 kHz. The tail sinks into the
  recording's noise before it has died away, so each third octave is carried on
  below the noise at its own rate. The place 4 m from the stage, beside the MAIR
  arrays, is bundled and decoded as for OpenAIR; the other twelve are extra spots.
  The recording Drenched opens on (ORTF) stays stereo only: given a B-format
  original, it would start to play the mics saved in old sessions, which are
  silent there, and sound different on Ambisonic tracks.
- Files above 48 kHz are resampled to 48 kHz (soxr). Every space except St
  Paul's Hall's MAIR recordings is cut a quarter of a second after its tail
  sinks into the noise floor (or 100 dB below its loudest). Elveden Hall's Smoking Room and Gill
  Heads Mine, whose noise floors wander too much for that test, are cut at 1.5
  and 2.5 s, where their tails have reached the floor. Every file is
  peak-normalised to -1 dBFS.

## Credits

| Space | Recording | Licence |
| --- | --- | --- |
| St Paul's Hall, Huddersfield (ORTF, spaced omnis, Decca tree, back of stage, in the hall) | Hyunkook Lee and Connor Millns, Applied Psychoacoustics Lab, University of Huddersfield: [MAIR library](https://github.com/APL-Huddersfield/MAIR-Library-and-Renderer) (Lee and Millns, "Microphone Array Impulse Response (MAIR) Library for Spatial Audio Research", AES 143rd Convention, 2017). Changes: mono responses combined into stereo and true-stereo files, the Decca tree's centre folded into both sides, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| St Paul's Hall, Huddersfield (coincident pair, and the hall's spot mics) | Bogdan Bacila and Hyunkook Lee, Applied Psychoacoustics Lab, University of Huddersfield: [360° Binaural Room Impulse Response (BRIR) Database for 6DOF spatial perception research](https://zenodo.org/records/2641166) (Bacila and Lee, AES 146th Convention, e-Brief 513, 2019). Changes: first-order B-format decoded to a coincident pair of virtual supercardioids 110 degrees apart, each third octave's decay carried on below the background noise at its own rate, cut after the tail, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Jack Lyons Concert Hall, University of York | Alex Duffell, Aishwarya Sridhar and Zhong Li, Audiolab, University of York: [OpenAIR library](https://www.openair.hosted.york.ac.uk/?page_id=571) (www.openairlib.net). Changes: B-format decoded to stereo, resampled from 96 to 48 kHz, silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Spokane Woman's Club | James Cadwallader: [OpenAIR library](https://www.openair.hosted.york.ac.uk/?page_id=659). Changes: silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Dixon Studio Theatre, University of York | Ben Lavin, Darren Robinson and Ya-Hsin Chou, University of York: [OpenAIR library](https://www.openair.hosted.york.ac.uk/?page_id=452). Changes: B-format decoded to stereo, resampled from 96 to 48 kHz, silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| York Minster | [OpenAIR library](https://www.openair.hosted.york.ac.uk/?page_id=797) (www.openairlib.net), University of York. Changes: silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Lady Chapel, St Albans Cathedral | Marcin Gorzel, Gavin Kearney, Aglaia Foteinou, Sorrel Hoare and Simon Shelley, Audiolab, University of York: [OpenAIR library](https://www.openair.hosted.york.ac.uk/?page_id=595). Changes: silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| St Patrick's Church, Patrington | Aglaia Foteinou and Damian T. Murphy, University of York: [OpenAIR library](https://www.openair.hosted.york.ac.uk/?page_id=722). Changes: resampled from 96 to 48 kHz, silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| St Margaret's Church, York (National Centre for Early Music) | Aglaia Foteinou and Simon Shelley, Audiolab, University of York: [OpenAIR library](https://www.openair.hosted.york.ac.uk/?page_id=696). Changes: B-format decoded to stereo, resampled from 96 to 48 kHz, silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Heslington Church, York | Marc Ciufo Green, Michael Lovedee-Turner and Yuchen Gong, AudioLab, University of York: [OpenAIR library](https://www.openair.hosted.york.ac.uk/?page_id=508). Changes: B-format decoded to stereo, resampled from 96 to 48 kHz, silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Aula Carolina, Aachen | Marco Jeub, Magnus Schäfer, Hauke Krüger, Christoph M. Nelke, Christophe Beaugeant and Peter Vary, Institute of Communication Systems, RWTH Aachen University: [AIR database](https://www.iks.rwth-aachen.de/en/research/tools-downloads/databases/aachen-impulse-response-database/) (Jeub, Schäfer and Vary, "A Binaural Room Impulse Response Database for the Evaluation of Dereverberation Algorithms", DSP 2009). Changes: two dummy-head responses combined into a true-stereo file, the end of the tail faded where the 16-bit copy runs out of resolution, level normalised. | [MIT](https://opensource.org/licenses/MIT) (see [NOTICE.md](../NOTICE.md)) |
| Spring Lane Stairwell, University of York | Gavin Davies, Ignacio Gomez-Lanzaco, James Geary and Thomas Wood, Audiolab, University of York: [OpenAIR library](https://www.openair.hosted.york.ac.uk/?page_id=670). Changes: silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Genesis 6 Studio, Live Room, University of York | Daniel Johnston and Panagiotis Kompotis, University of York: [OpenAIR library](https://www.openair.hosted.york.ac.uk/?page_id=483). Changes: B-format decoded to stereo, two responses (sources on the left and right) combined into a true-stereo file, resampled from 96 to 48 kHz, silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Office and Lecture Room, Aachen | Marco Jeub, Magnus Schäfer, Hauke Krüger, Christoph M. Nelke, Christophe Beaugeant and Peter Vary, Institute of Communication Systems, RWTH Aachen University: [AIR database](https://www.iks.rwth-aachen.de/en/research/tools-downloads/databases/aachen-impulse-response-database/) (Jeub, Schäfer and Vary, 2009). Changes: silence after the tail removed, the end of the tail faded where the 16-bit copy runs out of resolution, level normalised. | [MIT](https://opensource.org/licenses/MIT) (see [NOTICE.md](../NOTICE.md)) |
| Elveden Hall, Smoking Room, Suffolk | Matt Rogalsky: [OpenAIR library](https://www.openair.hosted.york.ac.uk/?page_id=459). Changes: silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| York Guildhall, Council Chamber | Benjamin Tsui, Oliver McIntyre and Elizabeth Wilson, Audiolab, University of York: [OpenAIR library](https://www.openair.hosted.york.ac.uk/?page_id=790). Changes: B-format decoded to stereo, two responses (sources on the left and right) combined into a true-stereo file, resampled from 96 to 48 kHz, silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Hamilton Mausoleum | Damian T. Murphy, Audiolab, University of York: [OpenAIR library](https://www.openair.hosted.york.ac.uk/?page_id=502). Changes: silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Tyndall Bruce Monument | Damian T. Murphy, Audiolab, University of York: [OpenAIR library](https://www.openair.hosted.york.ac.uk/?page_id=764). Changes: silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Terry's Factory Warehouse, York | Damian T. Murphy, Audiolab, University of York: [OpenAIR library](https://www.openair.hosted.york.ac.uk/?page_id=735). Changes: level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Terry's Typing Room, York | Damian T. Murphy, Audiolab, University of York: [OpenAIR library](https://www.openair.hosted.york.ac.uk/?page_id=740). Changes: resampled from 96 to 48 kHz, silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| R1 Reactor Hall | [OpenAIR library](https://www.openair.hosted.york.ac.uk/?page_id=626) (www.openairlib.net). Changes: silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Innocent Railway Tunnel, Edinburgh | Andrew Chadwick and Simon Shelley: [OpenAIR library](https://www.openair.hosted.york.ac.uk/?page_id=525). Changes: B-format decoded to stereo, resampled from 96 to 48 kHz, silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Gill Heads Mine, Yorkshire Dales | Andrew Chadwick and Simon Shelley: [OpenAIR library](https://www.openair.hosted.york.ac.uk/?page_id=494). Changes: B-format decoded to stereo, resampled from 96 to 48 kHz, silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Hoffmann Lime Kiln, Langcliffe | Jack Smith, Juan García, Hashim Riaz and Pau Rosell, Audiolab, University of York: [OpenAIR library](https://www.openair.hosted.york.ac.uk/?page_id=518). Changes: B-format decoded to stereo, resampled from 96 to 48 kHz, silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Newgrange, County Meath | Francis Stevens: [OpenAIR library](https://www.openair.hosted.york.ac.uk/?page_id=611). Changes: B-format decoded to stereo, resampled from 96 to 48 kHz, silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Sports Hall, University of York | Aglaia Foteinou and Simon Shelley, Audiolab, University of York: [OpenAIR library](https://www.openair.hosted.york.ac.uk/?page_id=665). Changes: resampled from 96 to 48 kHz, silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Falkland Palace Royal Tennis Court | Damian T. Murphy, Audiolab, University of York: [OpenAIR library](https://www.openair.hosted.york.ac.uk/?page_id=476). Changes: silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Alcuin College Courtyard, University of York | Francis Stevens and Simon Shelley: [OpenAIR library](https://www.openair.hosted.york.ac.uk/?page_id=416). Changes: B-format decoded to stereo, resampled from 96 to 48 kHz, silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Troller's Gill, Yorkshire Dales | Andrew Chadwick and Simon Shelley: [OpenAIR library](https://www.openair.hosted.york.ac.uk/?page_id=745). Changes: B-format decoded to stereo, resampled from 96 to 48 kHz, silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Detmold Konzerthaus (front stalls, mid hall) | Sebastia Vicenc Amengual Gari, Banu Sahin, Dusty Eddy and Malte Kob, Detmold University of Music: [Detmold SRIR database](https://zenodo.org/records/4116247) (Amengual Gari, Sahin, Eddy and Kob, "Open Database of Spatial Room Impulse Responses at Detmold University of Music", AES 149th Convention, 2020). Changes: two dummy-head responses (a source on the left and on the right) combined into a true-stereo file, silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Brahmssaal, Detmold | As above: [Detmold SRIR database](https://zenodo.org/records/4116247). Changes: silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Detmold Sommertheater | As above: [Detmold SRIR database](https://zenodo.org/records/4116247). Changes: silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Arvedi Auditorium, Cremona | Federico Miotello, Gioele Greco, Paolo Ostan, Francesca Del Gaudio, Luca Comanducci, Raffaele Malvermi, Mirco Pezzoli and Fabio Antonacci, Politecnico di Milano: [ARVERIR dataset](https://zenodo.org/records/20098848) ("The Sound of the Violin's Home: A Higher-Order Room Impulse Response Dataset of the Arvedi Auditorium in Cremona", IWAENC 2026). Changes: capsule responses encoded to first-order B-format and decoded to a pair of virtual supercardioids, two sources (left and right) combined into a true-stereo file, silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Ss. Marcellino e Pietro, Cremona | Riccardo Giampiccolo, Sofia Parrinelli and Fabio Antonacci, Politecnico di Milano: [ChurchIR dataset](https://zenodo.org/records/14901751) (2025). Changes: four omni responses (left and right microphone positions, sources on the left and right) combined into a true-stereo file, silence after the tail removed, level normalised; for the spot mics, the spherical microphone's 32 capsule responses encoded to first-order B-format and toned to match the omni at the same spot. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| WDR Großer Sendesaal (ORTF, spaced omnis) and Kleiner Sendesaal, Cologne | P. Stade, B. Bernschütz and M. Rühl, TH Köln: [WDR broadcast studios compilation](https://zenodo.org/records/3930833) (Stade, Bernschütz and Rühl, "A Spatial Audio Impulse Response Compilation Captured at the WDR Broadcast Studios", 27th Tonmeistertagung, 2012). Changes: silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| St Nicholas Chapel, Aachen Cathedral | Martin Zerwas and Selin Kayku: [room acoustic measurement and decay analysis data of the St. Nicholas Chapel, Aachen Cathedral](https://zenodo.org/records/23312556) (Zerwas and Kayku, "Room acoustic characterisation of the St. Nicholas Chapel in Aachen Cathedral", Acta Acustica, 2026). Changes: B-format turned to face the source and decoded to a pair of virtual supercardioids, silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Sant Climent de Taüll, Vall de Boí | Adrià M. Cassorla, Gavin Kearney and Damian T. Murphy, University of York: [Model of Sant Climent de Taüll: impulse responses and auralisations](https://zenodo.org/records/3558319) (2019). Only the measurements taken in the church are used. Changes: B-format decoded to a pair of virtual supercardioids, resampled to 48 kHz, silence after the tail removed, level normalised. | [CC BY 2.0](https://creativecommons.org/licenses/by/2.0/) |
| ANU Recording Studio, Felt and Wood Walls | Grace Chesworth, Amy Bastine and Thushara Abhayapala, Australian National University: [RSoANU room impulse response dataset](https://zenodo.org/records/10720345) (Applied Sciences 2024). Changes: first-order B-format decoded to a pair of virtual supercardioids turned to face the source, silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Audimax and Classroom, TH Köln | Tim Lübeck, Johannes M. Arend and Christoph Pörschmann, TH Köln: [A High-Resolution Spatial Room Impulse Response Database](https://zenodo.org/records/5031335) (DAGA 2021). Changes: responses measured at 2702 points on a rigid sphere encoded to first-order B-format (the tail's first order scaled to what a sound field can carry), toned to match the omni at the same spot, decoded to a pair of virtual supercardioids, two sources (left and right) combined into a true-stereo file, silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Motus Room, Bare and Furnished (Aalto Acoustics Lab) | Georg Götz, Sebastian J. Schlecht and Ville Pulkki, Aalto University: [Motus: a dataset of higher-order Ambisonic room impulse responses and 3D models measured in a room with varying furniture](https://zenodo.org/records/4923187) (2021). Changes: first order of the fourth-order response decoded to a pair of virtual supercardioids, silence after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Stair Hall, Otakaari 5, Espoo (published after a release: `newer.json`) | Sergio de las Heras, Nils Meyer-Kahlen, Tapio Lokki and Johannes M. Arend, Aalto University: [OK5, spatial room impulse responses from 25 spaces in our work environment](https://zenodo.org/records/18622201) (2026). Changes: six omnis in opposed pairs made into first-order B-format (their mean and the pairs' integrated differences, the differences' noise in the late tail held to the reverberant field), decoded to a coincident pair of virtual supercardioids 110 degrees apart, cut where the tail meets the noise floor, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Stairwell, Corridor, Lecture Hall, Lecture Room and Washroom, Otakaari 5, Espoo (published after a release: `newer.json`) | Sergio de las Heras, Nils Meyer-Kahlen, Tapio Lokki and Johannes M. Arend, Aalto University: [OK5, spatial room impulse responses from 25 spaces in our work environment](https://zenodo.org/records/18622201) (2026). Changes: six omnis in opposed pairs made into first-order B-format (their mean and the pairs' integrated differences, the differences' noise in the late tail held to the reverberant field), decoded to a coincident pair of virtual supercardioids 110 degrees apart, each third octave's decay carried on below the background noise at its own rate, cut after the tail, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Ancient Theatre of Tyndaris, Sicily (published after a release: `newer.json`) | Arianna Astolfi, Elena Bo and Louena Shtrepi, Politecnico di Torino: [Acoustic measurements in the ancient open-air theatre of Tyndaris](https://zenodo.org/records/7928804) (Astolfi, Bo, Aletta and Shtrepi, "Measurements of Acoustical Parameters in the Ancient Open-Air Theatre of Tyndaris (Sicily, Italy)", Applied Sciences 10(16), 5680, 2020). Changes: mono responses from two seats combined into stereo, each third octave's decay carried on below the background noise at its own rate, cut after the tail, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| University Hallway and Outside the Hallway Door, Ilmenau (published after a release: `newer.json`) | Paul Popp, Lukas Treybig, Georg Stolz, Johannes Fried, Florian Klein and Stephan Werner, Technische Universität Ilmenau: [IOT-SRIR: A Dataset of Spatial Room Impulse Responses Across an Indoor-Outdoor Transition](https://zenodo.org/records/24275634) (2026). Changes: one omni of the array at two positions combined into stereo, lined up in time and level, each third octave's decay carried on below the background noise at its own rate, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Salzburg Cathedral Crypt (main room, side room, entrance), Frohnburg Palace Hall (near, far end) and Scharfling Railway Tunnel (published after a release: `newer.json`) | Noh Seung Ju: [AIRCHIVE IR library](https://zenodo.org/records/23091674) (2026), https://doi.org/10.5281/zenodo.23066420. The crypt was measured and recorded with kind permission of the Dom zu Salzburg. Changes: the recorder's coincident stereo pair made wider (the difference of its two sides raised by 9 dB), two sources of a room combined into a true-stereo file at one level of reverberation, a balloon's colour and the stray sounds after its burst taken out, each third octave's decay carried on below the background noise at its own rate, cut after the tail, level normalised. Their pictures are photographs from the same collection, cropped and toned. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Chatham Historic Dockyard: Ropery, Tarred Yarn Store, Covered Slip (ground floor, upper floor near and far), HMS Cavalier (rear and front mess), HM Submarine Ocelot (front, rear), Commissioner's House (landing, drawing room, billiard room, cellar) and Air Raid Shelter (centre, ends) (published after a release: `newer.json`) | Sonic Palimpsest team, University of Kent: [Sonic Palimpsest Impulse Response library](https://research.kent.ac.uk/sonic-palimpsest/impulse-responses/) (2022). Changes: a burst's colour taken out, stray sounds after it turned down, what the recorder's limiter held down in the ships given back, the makers' fade undone at the slip, two sources of a room combined into a true-stereo file at one level of reverberation, each third octave's decay carried on below the background noise at its own rate, cut after the tail, level normalised; each space's own changes are listed in the plugin. Their pictures are photographs from the same library, cropped, enlarged and toned, but the submarine's is by another author (see NOTICE.md). | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Gdynia Musical Theatre: amphitheatre, stalls and balcony (published after a release: `newer.json`) | Bartłomiej Mróz, Marek Swarcewicz and Bartosz Repiński, Gdańsk University of Technology: [Spatial Acoustic Impulse Response Dataset of the Main Auditorium, Musical Theatre in Gdynia](https://doi.org/10.34808/xchx-nq11) (2026). Changes: response worked out from the published recording of a sweep, with its clipped low notes put right, the loudspeaker's colour taken out, a rumble under 200 Hz turned down and the highs brought in line with the middle notes; each third octave's decay carried on below the background noise at its own rate, first order decoded to a pair of virtual supercardioids, cut after the tail, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Mixing Room, Studio Control Room, Studio Live Room, Tall Live Room, Lecture and Concert Hall, Eastman Theatre, University Chapel, Glass Atrium and Tower Rotunda, Rochester (published after a release: `newer.json`) | Jenna Rutowski, Tre DiPassio, Benjamin R. Thompson, Michael C. Heilemann and Mark F. Bocko, University of Rochester: [University of Rochester room impulse response dataset](https://doi.org/10.60593/ur.d.26801089.v2) (2024). Changes: mono responses put together as true stereo, two for each of two loudspeakers (the atrium: two side by side as stereo), the colour of the loudspeaker and of the corners it stood in taken out, the responses brought to one level of reverberation, cut before the direct sound and (but for the rotunda) after the tail, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| House of Commons Chamber, London, and Holywell Music Room, Convocation House and Divinity School, Oxford (published after a release: `newer.json`) | Aglaia Foteinou, Damian Murphy and John P. D. Cooper, University of York: [House of Commons - Acoustic Reconstruction 1820-34](https://doi.org/10.5281/zenodo.7560885) (2023), described in "An Acoustic Reconstruction of the House of Commons, c. 1820-1834" (Acoustics 5, 2023). Changes: B-format turned to face between two loudspeakers, brought to one level of reverberation and decoded to true stereo (Commons, Convocation House), or decoded to a stereo pair (Divinity School), the decay carried on below the background noise; four pressure responses put together as true stereo (Holywell); silence removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Closed Car: from ahead, from behind, from the left, from the right (published after a release: `newer.json`) | Jesus Lopez-Ballester, Gioele Greco, Sandra Roger, Jose J. Lopez, Francesc J. Ferri and Maximo Cobos: [IR64-CAR](https://doi.org/10.5281/zenodo.15168578) (2025), "IR64-CAR: A Dataset of Impulse Responses Captured with a Spherical Microphone Array for Automotive Acoustic Research", 11th Convention of the European Acoustics Association, Málaga. Changes: the microphone's 64 capsules encoded to first-order B-format, each third octave's decay carried on below the background noise at its own rate, decoded to a pair of virtual supercardioids, two loudspeakers combined into a true-stereo file for ahead and for behind, silence before the direct sound and after the tail removed, level normalised. | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| Maida Vale Studio 4 and Studio 5, London | Gavin Kearney, Helena Daffern, Patrick Cairns, Anthony Hunt, Ben Lee, Jacob Cooper, Panos Tsagkarakis, Tomasz Rudzki and Daniel Johnston, University of York, with BBC R&D: [BBC Maida Vale impulse response dataset](https://zenodo.org/records/10020866) (Kearney et al., "Measuring the Acoustical Properties of the BBC Maida Vale Recording Studios for Virtual Reality", Acoustics 4(3), 2022). Changes: first order taken from third-order Ambisonic responses, turned to face the source and decoded to a pair of virtual supercardioids, silence after the tail removed, level normalised. | [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/) |

## Test sounds (sounds/)

Six short dry sounds, mono at 48 kHz and 16 bits, about 640 KB in all, let a space be
heard while the host is stopped. `tools/library/build_sounds.py --download SOURCE_DIR`
makes them again, byte for byte, from the published recordings, each checked against its
MD5 (the two opera files have to be taken out of their 4 GB archive by hand; the script
says which). The makers and licences are in [NOTICE.md](../NOTICE.md) and, in the plugin,
under Recording credits (`DRY` in `source/ui/js/app.js`); a test holds the two lists and
the sounds together.

| Sound | From | Changes |
| --- | --- | --- |
| `drums`, `snare` | [Anechoic Pop-Rock Recordings](https://zenodo.org/records/24696828), the kit | single hits, the drums in a beat of our own |
| `guitar` | [GuitarSet](https://zenodo.org/records/3371780), an improvised solo | one phrase |
| `voice` | [Anechoic recordings of Italian opera](https://zenodo.org/records/3628247), Verdi, the soprano alone | one phrase |
| `orchestra` | the same, the orchestra's mix | four bars |
| `speech` | [TSP Speech Database](https://www.mmsp.ece.mcgill.ca/Documents/Data/) | one sentence |

Each is faded at both ends, freed of what lies under 35 Hz and brought to a common level.
The kit's recording is of someone else's song: take nothing from it but single hits. The
opera set's Puccini excerpt is still in copyright in the EU and the UK: don't use it.

To add a sound: its file here, its id in `source/plugin/DrySounds.h` and in `SOUNDS`
(`source/ui/js/engine.js`), its row in `DRY`, in NOTICE.md and in the user guide. Its
licence must be one the spaces could have. The chosen sound's id is kept in people's
settings, so don't change one.

## Extra captured spots (spots.json)

Most of the rooms with a captured spot were recorded at more spots than the one bundled. `tools/library/build_spots.py OUT_DIR` builds each of the others from the same OpenAIR copy (CC BY 4.0, credited as the room is) or, for St Nicholas, Maida Vale, Sant Climent de Taüll, Motus, the Arvedi Auditorium, Ss. Marcellino e Pietro, the ANU studio and St Paul's Hall, from the same Zenodo zip as the bundled spot (each in the room's own frame: the recipe's channel order and turn; each Arvedi seat facing the stage, with the same two sources as the bundled seat, as is each church spot), made as `ir/<id>.foa.flac` is, into `OUT_DIR/<room>.<spot>.foa.flac`, and writes `spots.json`: each spot's name, file, size and SHA-256, and the source files it came from. The plugin offers them in the Mics window and downloads a spot when it is chosen, from the address in `spots.json`'s `base`, checking its size and SHA-256 before it plays. They are hosted as the assets of the GitHub prerelease `spots-1`: the Publish extra spots workflow (`.github/workflows/spots.yml`, run by hand from the Actions tab) builds them on GitHub and uploads them with their `spots.json`; commit that `spots.json` here (its `base` points at the release), so the sizes and SHA-256 match what is served. 166 OpenAIR spots, about 181 MB, and 591 from Zenodo (63 of them Arvedi seats, about 53 MB, 29 church spots, about 65 MB, and 388 in the ANU studio, about 96 MB); `--only` builds just the rooms it names and leaves the others' entries alone (the workflow's `rooms` input passes it, so files already served keep their SHA-256), `--relabel` renames them without building, `--list` shows what would be built.

## Newer spaces (newer.json, spaces.json)

A space added after a release does not have to wait for the next one. Give it a recipe in `tools/library/build_library.py` as for a bundled space, but its entry goes in `newer.json` (the same fields as `library.json`), not `library.json`. Its licence must be CC0 1.0, CC BY, MIT or BSD (the builder and the plugin both refuse others), with an https `licenceUrl`, and its id must not be one already bundled; credit it here and in `NOTICE.md` as any space. The Publish newer spaces workflow (`.github/workflows/spaces.yml`, run by hand from the Actions tab, optionally with the ids to build) runs `build_library.py --newer`, which builds and measures the spaces of `newer.json` and writes `spaces.json`: `library/spaces.json` with those spaces added, each with its files' sizes and SHA-256. It uploads the files and that `spaces.json` as the assets of the GitHub prerelease `spaces-1`, the address in `spaces.json`'s `base`. Commit the run's `spaces.json` and `newer.json` (its measured decay and size) here afterwards, so the next run keeps the spaces published before. Builds look at that list once a day when Spaces opens, list the spaces they have not got under the Spaces list with a Download button, check each file's size and SHA-256, and keep it, after which it plays offline like a bundled space. Never change or reuse a published id: sessions name it.

To change only the words or the picture of a published space, edit its entry in both `newer.json` and `spaces.json` and, once that is on main, run Publish the list of spaces (`.github/workflows/list.yml`). It builds nothing: it checks `library/spaces.json` against the list there now (`tools/library/check_listing.py`) and puts it in its place. The same list can name the newest Drenched, `"latest": {"version": "0.2.0", "build": 600}`, which What's new shows in every older build. Add that only once the installers are out.
