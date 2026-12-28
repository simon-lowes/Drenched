# Drenched user guide (friends beta)

Thank you for testing Drenched. It is a convolution and hybrid reverb: it plays real recorded rooms, lets you reshape them, and can hand the tail over to a "living" reverb that moves and never repeats. This beta is the full product. There is no trial and no licence check, so nothing needs activating.

This guide covers every control and window so you can find everything and, ideally, break it. Please tell us when you do (see [Reporting bugs](#reporting-bugs)).

## Installing

Drenched comes as VST3, Audio Unit (macOS only), CLAP and a standalone app. There is no AAX (Pro Tools) version in this beta, and no VST2.

You need macOS 11 or later (Apple Silicon or Intel), or Windows 10 or 11 (32 or 64-bit).

### macOS

1. Open the disk image (.dmg), then the .pkg installer inside it. The installer is unsigned, so macOS won't open it with a double-click at first:
   - On macOS 15 (Sequoia) or later, double-click it once and click **Done** when macOS refuses. Then go to System Settings > Privacy & Security, scroll down to the message about Drenched, click **Open Anyway** and confirm with your password.
   - On macOS 11 to 14, right-click it and choose **Open**, then **Open** again. If macOS still refuses, use **Open Anyway** in System Settings > Privacy & Security as above.
2. Choose **Customise** if you want to leave out any of the Audio Unit, VST3, CLAP or the app.

The plug-ins go in `/Library/Audio/Plug-Ins` (Components, VST3 and CLAP), the app in `/Applications`, and this guide in `/Library/Application Support/Drenched`.

The recorded spaces and their pictures go beside this guide, in the folder **Content**. The plug-ins and the app all read them from there, so leave it where it is. If any of it goes missing, Drenched says so when you open it and has fewer spaces to offer: run the installer again to get them back.

If you were sent a plug-in on its own rather than the installer, clear the quarantine flag before loading it, for example:

```sh
xattr -dr com.apple.quarantine /Library/Audio/Plug-Ins/VST3/Drenched.vst3
```

### Windows

Run the setup program (.exe). It is unsigned, so when Windows warns you, choose **More info > Run anyway**. You can install everything or pick the VST3, CLAP and app.

If Windows instead says **Smart App Control** blocked it, there is no way past that for an unsigned program. Please tell us: this beta can't install on that PC until Drenched is signed.

Drenched's window runs in Microsoft's WebView2 runtime, which most Windows 10 and 11 PCs already have. If yours doesn't, the last page of the installer offers Microsoft's download, and the Drenched window says so too, with a button to get it. Install it, then close the Drenched window and open it again.

On 64-bit Windows it installs both the 64-bit and 32-bit plug-ins, each where its kind of host looks (`C:\Program Files\Common Files` and `C:\Program Files (x86)\Common Files`). The app and this guide go in `C:\Program Files\Drenched`, and the Start menu has a shortcut to the guide.

On Windows on Arm, Drenched works in hosts running as x64 (emulated), but hosts built for Arm can't load it yet.

Installing a newer build over an older one replaces it. A format you leave unticked that time is taken away.

### Removing Drenched

On Windows, use Settings > Apps > Drenched > Uninstall.

On macOS, drag these to the Bin (macOS asks for your password), then run `sudo pkgutil --forget` for each part so the installer forgets them:

- `/Library/Audio/Plug-Ins/Components/Drenched.component`
- `/Library/Audio/Plug-Ins/VST3/Drenched.vst3`
- `/Library/Audio/Plug-Ins/CLAP/Drenched.clap`
- `/Applications/Drenched.app`
- `/Library/Application Support/Drenched`

```sh
for p in au vst3 clap app content docs; do sudo pkgutil --forget com.drenched.drenched.$p; done
```

Either way, your own files stay: captures and dropped impulse responses in Documents/Drenched, and your settings in `~/Library/Application Support/Drenched` (macOS) or `%APPDATA%\Drenched` (Windows). Delete those folders too to remove everything.

### Finding it in your host

If Drenched doesn't appear, rescan plug-ins in your host. Logic Pro lists it under Audio Units > Drenched.

### Using the app without a DAW

The app is Drenched in a window of its own, which opens where you left it. Drag an edge or a corner for another size; on a Mac the green button makes it as large as the screen has room for. A strip along the bottom of it sees to what a DAW would:

- **Input** plays your computer's audio input through the space: a microphone, or whatever is plugged into an audio interface. It is off when you first open the app, so that your speakers can't feed back into a microphone. Use headphones before you switch it on. The strip then shows which input it hears and how loud that is.
- **Test sound** repeats a short dry recording through the space until you press it again, and the menu beside it chooses the recording (see [Hearing a space without your DAW playing](#hearing-a-space-without-your-daw-playing)).
- **The tempo** is the one that notes for the [pre-delay](#pre-delay-in-time-with-the-song), the gate and the echo are counted at, from 20 to 400 BPM. Type it, or press **Tap** on the beat, four times or more. In its field the up and down arrow keys and the mouse wheel change it by one, or by a tenth with Shift. It belongs to the session. One that was saved before the app had a tempo shows **No tempo** and plays as it did until you set one.
- **New session** starts afresh, with your own [preset](#presets) if you have chosen one to start with. **Save...** keeps all your settings in a file, and **Open...** brings them back. You are never asked whether to keep what you had: **Go back** returns to the settings from before you started or opened a session, and pressed again, to the later ones. If you just close the app, it opens again with the settings you left.
- **The output** Drenched plays through.
- **Audio settings** opens a window where you pick the output, the input, their channels, the sample rate and the buffer size. Leave the output and the input on **The system's own** and Drenched follows your computer, for example when you plug in headphones. One you pick yourself is used again whenever it is connected. On Windows there is **Driver** too.

From the keyboard, the space bar starts and stops the test sound, and T taps the tempo. Ctrl+N, Ctrl+O and Ctrl+S start, open and save a session, and Ctrl and the comma open Audio settings (Cmd on a Mac).

While the input is off, the app doesn't open it at all. So macOS asks whether Drenched may use the microphone only when you first switch the input on (to macOS, every audio input is a microphone). Choose **Allow**, or the app hears nothing. You can change it later in System Settings > Privacy & Security > Microphone, and macOS may ask again after you install a newer build. Bluetooth headphones also keep their full sound this way, which most lose while their own microphone is in use.

## First look

A new instance opens on the first recorded space, St Paul's Hall, with the decay graph showing that room's measured decay. You can have new instances open with a [preset](#presets) of your choice instead. The default look is **Aperture**; there are eleven others (see [Looks](#looks)), and every one has the same controls.

The first time Drenched opens on a computer it offers the **Tips**: twelve short cards, one at a time, each lighting the control it is about (the space, the decay graph, typing a value, Freeze, Bypass, A and B, locks, All parameters, the windows, the strip and the look), in the look you have open. **Show me** starts them, **Not now** skips them, and they are not offered again. Next, Back, the arrow keys and Escape move through them. To see them again at any time, press **?** or click **Tips** in the Spaces window's tools; in Stage view the tips are about Stage.

The screen has four parts:

- **The space**: its name and a picture or drawing. Click its description to open the Spaces browser; the arrows beside it step through spaces, and the play button next to them lets you hear one [without your DAW playing](#hearing-a-space-without-your-daw-playing). A few recorded rooms have an eye there as well, which lets you [look around](#look-around) in them.
- **The decay graph**: decay time in eight octave bands, 63 Hz to 8 kHz. **EQ** beside it puts the wet EQ on the display instead (see [Wet EQ](#wet-eq)); **Decay** brings the graph back.
- **The main controls**: Mix, Decay, Pre-delay, Size, Brightness, Early/Late and Distance, plus **Freeze**, **Match a room**, **All parameters**, **Wet EQ**, **Waterfall**, **Mics** and **Through** (some looks say More, Match or EQ).
- **The top bar**: **Studio** and **Stage**, **A** and **B**, and **Bypass** (see [Bypass](#bypass)).
- **The strip along the bottom**: a line about the control under the pointer, the **In** and **Out** meters and a **Beta** label.

Rest the pointer on any control, or give it the keyboard, and after a moment a small **help tag** appears beside it: the control's name, its value and one sentence on what it does. Moving on to another control brings its tag at once. While you drag, scroll or type, the tag shrinks to the name and the value. Escape puts a tag away for the moment. Under its sentence each tag has two small links: **Hide this tip** stops that one tag from showing, and **Hide all tips** turns help tags off. The strip still says the same sentence either way. To bring them back, see [Help tags](#help-tags); both choices are kept on this computer.

The line describes whatever the pointer or the keyboard is on, with its value and the captured space's, and is empty otherwise. A message about what just happened (a space loaded, a value locked) shows there for a few seconds. A small dot beside a control means it differs from the captured space. When a message is too long for the line, **More** beside it opens the whole message; **Less** or Escape closes it. Each meter shows both sides, with a mark that holds the recent peak and a lamp that lights when a side reaches full scale.

### Working the controls

- Drag a knob up or down, or a slider sideways. Hold Shift for fine steps.
- Scroll over a control with the mouse wheel or trackpad to change it: up or right raises it, and Shift gives fine steps. This works on the knobs and sliders, the decay graph's points, and every value, including those in All parameters and Stage view. Your host is told the control is being moved until the wheel stops, so automation being written records the move as one change.
- Click a value, or double-click its knob or slider, to type one. You can type "off" where a control has an Off, "centre" or "20% left" for the positions, and "12k" for frequencies. A decimal comma ("1,5") works as well as a point, and you can type in another unit: "0.1 s" for Pre-delay, "800 ms" for Decay.
- With a control focused, the arrow keys nudge it, Page Up and Page Down take bigger steps, and Home and End go to the ends. Press Tab to reach the controls from the keyboard. On a Mac, Tab passes over the buttons unless **Keyboard navigation** is on in the Mac's own Keyboard settings; Option and Tab together reach them either way. A control you click or drag doesn't keep the keyboard, so your host's own keys, such as Space for play and Home for return to zero, still reach the host. A value you clicked to type gives the keyboard back when you press Enter or Escape. Keys with Ctrl, Alt or Cmd held go to the host too, except while you type. Delete and Backspace stay in the window, so they can't delete anything in your session.
- Escape closes any window. While a window is open, Tab and Shift+Tab move round its controls only; when it closes, the keyboard goes back to the control that opened it, or to the host if you opened it with the mouse.
- Drag the bottom right corner to resize the window. It keeps its shape, and the size is saved with the session. Double-click the corner for the usual size. On a small screen it opens only as large as there is room for.

### Studio and Stage

The **Studio** and **Stage** buttons at the top switch views (the Catalogue look calls them Day and Night). Studio leads with the space and its decay. Stage is for post: large readouts for RT60, Pre-delay, Early, Tail and Mix, a peak meter for each output channel (named with the track's layout, such as 5.1, 7.1.4 or Ambisonics, and its channel count), and the main controls in a list. Stage has no Spaces browser button; step through spaces with the arrows, or switch back to Studio.

## Choosing a space

### The Spaces browser

Click the space's name. In Aperture, click the line under the name (its place and volume); some looks have a button such as **All spaces** or **Browse the collection**. There are 62 spaces: 53 recorded, 4 modelled and 5 algorithms.

| Kind | Count | For example |
| --- | --- | --- |
| Halls | 18 | St Paul's Hall |
| Churches | 11 | York Minster |
| Rooms | 12 | Genesis 6 Studio, Live Room |
| Industrial | 4 | Spring Lane Stairwell |
| Outdoors | 3 | Troller's Gill |
| Underground | 5 | Gill Heads Mine |
| Modelled | 4 | Grand Hall, Stone Chapel, Car Park Level 2, Live Room B |
| Algorithms | 5 | Hall, Room, Chamber, Plate, Ambience |

Modelled spaces are synthesised from a room's size and decay rather than recorded.

**Vehicles** are downloads (see **New spaces** below): the inside of a closed car, and the mess rooms of a submarine and of a destroyer. The car was measured with the loudspeaker outside it and its doors and windows shut, so it plays what someone sitting in it hears of a sound in the street: from ahead, from behind, from the left or from the right.

**Algorithms** are classic reverb types, not places. Each plays early reflections worked out from its shape, then a smooth, slowly moving tail built to its decay, band by band. Their pictures are drawings of the type, not rooms. Two controls belong to algorithms alone, under **All parameters**: **Diffusion** (how quickly the first echoes smear into a smooth wash) and **Density** (how closely the echoes follow one another, grainy to smooth). Each algorithm brings its own settings for both. Movement and Movement rate drift the tail as they do the living tail. A session that plays an algorithm, in the session or any scene, needs this version of Drenched or later; an older one plays the first modelled space instead.

- **Search** by name, place, kind ("church", "tunnel"), sound or material ("dark", "stone") or microphone ("ORTF").
- **Kind buttons** filter the list and show their counts. Where nothing of a kind is installed, an arrow and a number say how many there are to download. **Your IR** appears once you have loaded a file.
- **Words**: under the kinds are words that describe a space: **Short**, **Long**, **Dark**, **Bright**, **Boomy**, **Small**, **Big**, **Stone**, **Wood**, **Brick**, **Concrete**, **Metal** and **Tiled**. Click one to list the spaces it fits, and another to narrow the list; click it again to take it off. The number beside a word is how many spaces a click would leave. A dot marks the words that fit the space you are playing, so one click finds others like it. Rest the pointer on a word to read what it means. The sound and size words are worked out from each space's own decay and volume, so they fit your own IRs too; the materials come from its description, so a space whose materials aren't known has none.
- Each row shows the RT60, the volume and eight small bars of decay by band.
- **Play**: the button on a row's picture chooses that space and plays a short dry recording through it, so you can compare spaces with your DAW stopped (see [Hearing a space without your DAW playing](#hearing-a-space-without-your-daw-playing)).
- Click **RT60** or **Volume** above the list to put the shortest or smallest first; click again for the longest or biggest first, and once more for the usual order.
- **360°** at the end of a name: that room was photographed all the way round, or nearly. Click it to [look around](#look-around) in it.
- **Similar**: the button at the end of a row lists the spaces that sound most like it, closest first, saying how each differs (longer, darker, bigger). **Similar to this space** does it for the current space; **Sounding like ...** returns to the whole list.
- **Favourites**: the star at the end of a row keeps that space under **Favourites**, beside **All**; click it again to take it off. Ctrl+D (Cmd+D on a Mac) stars the highlighted space. Favourites are kept on this computer, for every session. Your own IR and a described room have no star.
- **Recent**: the last 20 spaces you used on this computer, in any session, the latest first. A space counts once it has been chosen for five seconds with the window open, or when you close the window on it, so those you only step past are left out. Your own IRs and described rooms aren't listed.
- **Morph to**: the two-circle button beside a space makes it the morph space (see [Morphing to a second space](#morphing-to-a-second-space)); pressed again, it clears it. The current space, your own IR and a described room have none.
- Keys: arrows move, Enter picks, Ctrl+Enter (Cmd+Enter on a Mac) picks and plays, Shift+Enter lists the spaces like the highlighted one.
- **New spaces**: recorded spaces published after your copy of Drenched are listed under the list, free, with their size and a **Download** button; no update to install. The kind buttons, the search and the words choose among them as well. Once one arrives it joins the list like any other, is credited under Recording credits and plays offline from then on. Opening Spaces looks for them once a day (it fetches only the list, and sends nothing about you). A session that uses one you haven't got fetches it by itself, and plays it when it arrives.

Along the bottom of the browser are the tools: **Presets...**, **Your own IRs...**, **Describe a room...**, **Capture a space...**, **Reverb speakers...**, **Wet EQ...**, **Waterfall...**, **Scenes...**, **Look around...**, **Recording credits...** and **What's new...**.

### Look around

Six of the recorded rooms can be seen from inside, in photographs published with their recordings: the two broadcast halls in Cologne, the Motus room bare and furnished, and the ANU studio with felt walls and with wood walls. Open it with the eye beside the arrows when one of them plays, with **360°** in its row in Spaces, or with **Look around...** at the bottom of Spaces.

- **Drag** the picture to turn it, up and down as well. Let go while it moves and it glides to a stop.
- **Scroll**, or pinch on a trackpad, to zoom. The **+** and **−** buttons do the same.
- **Keys**: the arrows turn, with Shift in small steps; **+** and **-** zoom; Home faces the front again, as does the button that names it, such as **Face the stage**.
- The dial in the corner shows the room from above: the dot is the stage or the loudspeaker, the wedge is what you see.
- The names along the top go to the other rooms. **Hear it** plays the [test sound](#hearing-a-space-without-your-daw-playing) through the room you are looking at; when another space plays, the button says **Choose and hear it** and changes to that room first.

It only looks. Turning the view doesn't turn the sound: the microphones stay where they stood. In Cologne and in the Motus room the pictures were taken where the microphones were, facing the stage or the loudspeaker. The two ANU pictures stop short of all the way round, and it isn't recorded where they were taken from.

### Hearing a space without your DAW playing

You can listen to spaces with your DAW stopped, before there is anything on the track. A play button puts a short dry recording through the reverb:

- **On a row of the Spaces browser** it chooses that space and plays the recording once, then lets the room ring out. **Your own IRs** has the same button on each file.
- **Beside the arrows**, in Studio and in Stage, and beside the search in **Presets**, it repeats the recording until you press it again, with a pause of up to four seconds for the room to ring. Step through spaces, load presets, turn a control or move a mic while it goes on. A space you change to is heard once it has loaded. In the standalone app, **Test sound** at the bottom of the window and the space bar do the same.

**Test sound**, at the top of the Spaces browser, chooses what plays, and the choice is kept on this computer:

| Sound | What it is |
| --- | --- |
| Drums | One bar of a plain beat, ending on the snare |
| Snare | One hit |
| Guitar | A phrase on an acoustic guitar |
| Voice | A soprano's phrase from an opera by Verdi |
| Speech | One spoken sentence |
| Orchestra | Four bars from the same opera |

They are real recordings with little or no room of their own, so the room you hear is the one you chose. The sound goes in where your track does and through everything you have set, Mix included. [Reverb only](#hearing-the-reverb-alone) takes the dry sound away, and [Level match](#level-match) makes comparing spaces fair. While **Bypass** is on you hear only the dry sound.

It is only for listening. It stops when your DAW starts to play and when you close Drenched's window, it is left out when your DAW bounces offline, and it isn't saved with the project. Some DAWs run no audio through plug-ins while they are stopped, or stop after a while: nothing can be heard then, and Drenched says **Your DAW is resting**. Press play in the DAW, then press the button again.

### Level match

Spaces differ in how loud they play music, by up to 15 dB, because some keep far more bass than others. Louder usually sounds better, so that makes a fair choice hard. Turn on **Level match** at the top of the Spaces browser and each plays at about the level of the sound going in. Every space then sits within about 2 dB of the others. It goes by the room and how you have shaped it, not by what is playing, so it never pumps. It is off to begin with, so your projects sound as they did, and it belongs to the project: presets and scenes leave it as it is. Your own files are matched too.

### What changes when you change space

The new room brings its own decay curve and pre-delay, and Size goes back to 100%. Everything else stays. To keep yours, use the lock buttons beside the controls (Mix has one in every look; Stage view and the Section, Contact and Folio looks show more). A locked Decay keeps the overall length by scaling the new room's curve to match, and locked Pre-delay and Size keep your values.

### Morphing to a second space

**Morph** moves the reverberation from the space you chose to a second one, smoothly, so a sound can walk from a chapel into a hall, or a plate can open out into a room. Pick the second space with the two-circle **Morph to** button beside it in the Spaces browser; the button beside Morph in **All parameters** names it and opens the browser. Then turn up **Morph**: at 0% you hear only the chosen space, at 100% only the morph space, and in between both at equal power, so the level holds steady all the way. Morph can be automated, and it never clicks, however fast it moves.

**Tail**, the small button beside Morph's value, moves the tail alone. The space you chose keeps its early reflections, the first echoes from its walls that say how big it is and how near you stand, and only the long part after them moves to the other space. So a voice can stay in its small room while a cathedral opens behind it. At 100% you hear this space's early reflections and the other's tail. Press it again and Morph moves the whole room.

The morph space can be any recorded space (its stereo recording), any modelled space or any algorithm. It follows your decay: if you made the chosen space's decay twice as long, the morph space plays twice its own length too, band by band. An algorithm as morph space keeps its own diffusion and density unless the chosen space is an algorithm as well. Everything else (pre-delay, size, envelope, direct sound, EQ, width, output) is shared by both. Mics placed in the Mics window belong to the chosen space and fade out with it as Morph goes up; with **Tail** on, their early reflections stay.

Sessions and scenes keep the morph space. A scene saved before Morph existed leaves the morph space as it is. With no morph space chosen, Morph does nothing. The second space costs CPU only while Morph is above 0%.

### Captured positions

Three rooms were recorded from several places or with several microphone setups: St Paul's Hall (six recordings), Detmold Konzerthaus (two) and WDR Großer Sendesaal (two). One control beside the space names where the current recording was made, the distance from the stage where known, and the microphones used. Click it to see the others and choose one to move there; the old position rings out as the new one takes over. A recording marked **Spot mics** in that list takes your own mics (see [Mics](#mics)). Some of the downloads in Spaces have positions too: Chatham Covered Slip and Gdynia Musical Theatre have three each, and Salzburg Cathedral Crypt, Frohnburg Palace Hall and Chatham Air Raid Shelter have two each.

### Your own impulse responses

Choose **Your own IRs...** in the browser. It lists the impulse response files in a folder of yours, and in the folders inside it: **Choose a folder...** once, and Drenched remembers it on this computer. Files you captured or dropped on the window are listed too. Search by file or folder name, then click a file to play it; the arrow keys move through the list and Enter plays. The button at the start of a row plays the file and a short dry recording through it, so you can go through a folder with your DAW stopped (Ctrl+Enter on a row does the same, Cmd+Enter on a Mac; see [Hearing a space without your DAW playing](#hearing-a-space-without-your-daw-playing)). Beside each file is how long it rings at about 1 kHz, measured from the sound, and whether it is mono, stereo, true stereo, true surround or B-format; these fill in as you look. **By length** lists the shortest first: Drenched measures every file found, which takes a while the first time for a big folder, then puts them in order; a file it can't measure comes last. Click the star at the end of a file (or press Ctrl+D on it, Cmd+D on a Mac) to keep it, and **Favourites** to see only those. A star belongs to the file where it is: move or rename the file and it needs starring again. **Undo** brings back the space and settings you had. Up to 3,000 files are listed.

**Its picture.** An impulse response of your own can have a picture, as Drenched's spaces do. Put a JPEG, PNG or GIF beside the file, under the same name: Hall far.jpg for Hall far.wav, or Hall.jpg for Hall L and Hall R. Or, while the file plays, choose **Add a picture...** in this window or drop a picture on it, and Drenched saves a copy there under that name; a picture dropped together with the file is used for it too. **Remove** puts it in the bin. If there is none with the file's own name, Drenched shows one named after the first words of it (Hall.jpg for Hall far.wav), or the only picture in the file's folder. The picture is shown darker, so that the controls can be read over it; your file isn't changed. It can be up to 64 MB.

To take the reverb you have shaped elsewhere, choose **Stereo** or **True stereo** beside **Save the reverb you hear as a file**. Drenched writes it as a 32-bit WAV impulse response in Documents/Drenched/Exports, at your project's sample rate, for a sampler, another convolution reverb or someone without Drenched. Stereo opens almost anywhere; true stereo has four channels (left to left, left to right, right to left, right to right) and keeps how each side of the sound reaches both speakers. The file holds the reverb alone, pre-delay included, up to 30 seconds. Mix, Output, Ducking, De-ess, Drive and Freeze are left out, echoes are kept, and movement is caught as it is at one moment. A loudspeaker chosen in [Through](#through-a-radio-or-a-closed-door) is left out too; a door, a wall or anything else in the way is kept. A recorded space's credit is written in the file's details: give it if you share the file.

To play one file from somewhere else, choose **Load a file...** there, or drop the file anywhere on the window. Drenched reads WAV, AIFF, FLAC, SOFA and .amb files: mono, stereo, true stereo (four channels), surround up to 9.1.6, or B-format.

- The file is resampled to the session rate and its decay is measured into the graph, so you can reshape it, and use Size, like any other space. It plays at the same level at any session rate, the level it has at its own. Anything past 30 seconds is cut.
- **It dies away as the room did.** Every recording has some hiss, and a room sinks into it before the file ends, the high notes first. Drenched plays each octave for as long as it stands clear of the hiss, then carries on at the rate the room was dying away, so the reverb fades to nothing instead of stopping, also when you make the decay longer or the file was cut short. A late echo, such as a quarry wall's, plays too. The recorded spaces play the same way. A file that is gated, or faded out before its hiss, ends where it does.
- **B-format** (first-order ambisonics) is recognised by its metadata, the .amb type, or "AmbiX", "B-format" or "FuMa" in the name. Higher-order AmbiX plays at first order. Your mics play at the spot it was captured (see Mics). Any other four-channel file is true stereo.
- **Surround files** play their own channels on a surround track and fold down on a stereo one.
- **True surround** is two surround or B-format files, one recorded from a source on the left and one from a source on the right. The left side of your sound is then heard by every microphone as it was from the left source, and the right side as it was from the right. Name them Hall L and Hall R, as below.
- **SOFA** files play a pair of sources about 30 degrees either side of the listener as true stereo, or else the source closest to straight ahead. Ambisonic SOFA plays as B-format. The limit is 512 MB.
- **An impulse response split over several files**, one for each microphone, speaker or ambisonic channel, plays as one. Drop all its files on the window together, or select them all in **Load a file...**. In the list they are one row, such as Hall L+R.wav. If you load only one of them, Drenched says which others belong with it.

Drenched puts split files together by their names, which have to be alike but for the channel:

| Names | What they are |
| --- | --- |
| Hall L, Hall R (or Left, Right) | Stereo. If each is itself a stereo file, true stereo: the room as heard from the left source, then from the right. If each is a surround or B-format file, true surround. Four channels in each are the front and rear pairs, unless the names say AmbiX, B-format or FuMa |
| Hall LL, Hall LR, Hall RL, Hall RR | True stereo: left to left, left to right, right to left, right to right |
| Hall W, Hall X, Hall Y, Hall Z | B-format: FuMa, or AmbiX if the names say so |
| Hall L, Hall R, Hall C, Hall LFE, Hall Ls, Hall Rs and so on | Surround, for the speakers named. It needs at least the left and right |
| Hall 1, Hall 2 and so on | The channels of one file, in that order. The list keeps these apart, as they may be different places in the room, so select or drop them yourself |

Keep the files of one impulse response in one folder, all at the same sample rate.

The session remembers where the file is, not the audio. A dropped file is copied to **Documents/Drenched/Imported** first, since the window can't tell where it came from, and the session names the copy; files up to 512 MB can be dropped. If you move a file, Drenched looks for it where it most likely went; if it can't find it, the space says "File not found": choose **Find** *name*... in the browser, or drop the file on the window, and your settings stay as they were.

## Shaping the sound

### Main controls

| Control | What it does | Range | Default |
| --- | --- | --- | --- |
| Mix | Balance of dry and wet | 0 to 100% | 30% |
| Decay | Scales the whole decay curve; reads the average of 500 Hz and 1 kHz. Not a host parameter: hosts see the eight bands | 0.1 to 20 s, as the bands | The space's |
| Pre-delay | Gap before the first reflection, or a note value when synced to tempo | 0 to 250 ms, or 1/64 to 1/2 note | The space's |
| Size | Makes the room bigger or smaller by moving its reflections later or sooner, keeping its decay and tone | 50 to 150% | 100% |
| Brightness | Tilts the wet tone darker or brighter | -12 to +12 dB | 0 dB |
| Early/Late | Balances first reflections against the tail; shown as early / late | 0 to 100 | 55 (45 / 55) |
| Distance | Moves the listener away from the source, shown in metres. Where a recording says where its microphones stood, the default lands there | 0 to 100% | 40% |
| Freeze | Holds the tail until you release it | On, Off | Off |

### Hearing the reverb alone

The **headphones** button beside Mix, and after the groups in All parameters, is **Reverb only**: it mutes the dry sound so you can hear what the reverb is doing while you set it. The reverb plays at the level the mix gives it, or as loud as a 50% mix if that is lower. It is for listening only. It is never saved with the session, a bounce always plays your mix as it is set, and closing the window turns it off.

### Pre-delay in time with the song

The small **note button** beside Pre-delay, in every look and in Stage, locks the pre-delay to your host's tempo. Lit, Pre-delay reads as a note instead of milliseconds, and turning it (dragging, the wheel or the arrow keys) steps through the note values, shortest to longest:

1/64, 1/32T, 1/32, 1/16T, 1/32D, 1/16, 1/8T, 1/16D, 1/8, 1/4T, 1/8D, 1/4, 1/2T, 1/4D, 1/2

T is a triplet (two thirds of the note) and D dotted (one and a half times it). Sync starts on the note nearest the milliseconds you had, and you can type a note into the value ("1/8", "1/8 dotted", "1/8.", "1/4T", "1/16 triplet"), or milliseconds to get the note nearest them. Hover over the value to see how long the note is at the current tempo. It follows tempo changes as the song plays, and in an offline bounce; a synced pre-delay can be up to 2 seconds, longer than the 250 ms you can set by hand. Click the note button again to go back to the milliseconds you had.

With no tempo from the host, Pre-delay plays the milliseconds set. The app that needs no DAW has [a tempo of its own](#using-the-app-without-a-daw) for this and for the notes of the decay, the gate and the echo. Sessions from before note values, saved with sync on, show "≈1/64" and play as they did: the milliseconds rounded to the nearest 64th note. Turn the control to choose a note.

### Decay in time with the song

The **note button** beside **Decay**, in All parameters, sets the tail to ring for a whole number of beats at your host's tempo, so it dies away as the next chord or the next bar arrives. The first click takes the length nearest the decay you have; each click after that takes the next longer one (1, 2, 3, 4, 6, 8, 12, 16 beats and so on, up to 12 seconds or as far as every band of the curve can go), then starts again from the shortest. The whole decay curve is scaled, so the balance between low and high stays as it was. It sets the decay once: unlike the pre-delay's note, it doesn't follow later tempo changes, so click again if the song's tempo changes. The length is the decay time, the time the sound takes to fall by 60 dB.

### Gate in time with the song

The **note button** beside **Gate**, in All parameters, does the same for the gate: it lasts a note at your host's tempo, from 1/64 to 1/2, and never more than 2 seconds. Use it for a gated drum room that stops on the beat. With **Reverse** on as well, the swell lasts exactly that note.

It starts on the note nearest the gate you had, or 1/4 if Gate was off. Type a note into the value to change it, or Off to turn the gate off. A new tempo rebuilds the room, so a tempo that slides is followed in small steps. With no tempo from the host, Gate plays the milliseconds set.

### All parameters

Click **All parameters** (or **More**) to open every control in place, with the space and graph still in view. The buttons along its top (**Room**, **Tail**, **Envelope**, **Direct**, **Stereo** and **Output**) show one group at a time, the groups below, so nothing has to be scrolled for; **All** shows everything. The panel also has a **Look** button for the skin picker. Its last row, Early pattern, only reports that the early reflections are as captured; while an algorithm plays, that row is Density instead.

**Room and position** (with the main controls Decay, Pre-delay, Size, Brightness, Early/Late and Distance)

| Control | What it does | Range | Default |
| --- | --- | --- | --- |
| Listener position | Moves you across the room, left wall to right | 50% left to 50% right | Centre |
| Source position | Moves the sound across the stage | 50% left to 50% right | Centre |

In the **Section** look, the plan is a room map: drag R1 (you) up and down for Distance and sideways for Listener position, and drag S1 (the sound) sideways for Source position. The **PLAN** and **SECTION** buttons switch drawings.

**Tail and living tail**

| Control | What it does | Range | Default |
| --- | --- | --- | --- |
| Living tail | Hands the late reverb to a living one fitted to the same room, at the same level, keeping the early reflections | Off to 100% | Off |
| Movement | Lets the living tail drift slowly, like air moving. Turn up Living tail to hear it | Still to 100% | 20% |
| Movement rate | How fast it drifts | 0.05 to 5 Hz | 0.70 Hz |
| Shimmer | Feeds the living tail back a pitch higher (or lower) each time round, so it glows upward as it rings, the octave-up sound known from algorithmic reverbs. You hear it in the algorithms, and in any other space with Living tail turned up. The button beside the value picks the interval: an octave down, a fourth, a fifth, an octave (the default), an octave and a fifth, or two octaves up; each click steps to the next. Shimmer never makes the tail ring longer: what it moves to the new pitch fades from the note itself. While Freeze holds, shimmer holds still with it | Off to 100% | Off |
| Morph | Moves the reverberation from this space to the morph space, at equal power. The button beside the value names the morph space and opens the Spaces browser to choose it (see [Morphing to a second space](#morphing-to-a-second-space)); **Tail** moves the tail alone and keeps this space's early reflections | Off to 100% | Off |
| Diffusion | Algorithms only, in Living tail's place (an algorithm's tail is always living): how quickly the first echoes smear into a smooth wash | 0 to 100% | Set by each algorithm (70% otherwise, where it does nothing) |
| Density | Algorithms only: how closely the echoes follow one another, grainy to smooth | 0 to 100% | Set by each algorithm (50% otherwise, where it does nothing) |
| Crossover | Where Freeze stops holding: below it a frozen room keeps fading, so the bass never builds up | 100 to 1000 Hz | 320 Hz |

**Envelope**

| Control | What it does | Range | Default |
| --- | --- | --- | --- |
| Reverse | Plays the room backwards, so it swells into each sound | On, Off | Off |
| Gate | Cuts the room off after this long, like a gated drum room. The living tail rests while it's on. The note button beside it sets it as a note (see [Gate in time with the song](#gate-in-time-with-the-song)) | Off to 2000 ms | Off |
| Attack | Fades the room in over this long, so it blooms behind the sound | Off to 500 ms | Off |
| Pre-delay sync | Locks Pre-delay to the host tempo as a note value (the note button beside Pre-delay does the same; see Pre-delay in time with the song) | On, Off | Off |

**Direct sound** (the first sound to reach you, before any reflection)

| Control | What it does | Range | Default |
| --- | --- | --- | --- |
| Direct level | Its level; Off leaves only the room | Off (-60 dB) to +6 dB | 0 dB |
| Direct delay | Moves it later than the room | 0 to 50 ms | 0 ms |
| Direct colour | Tilts it darker or brighter, leaving the room alone | -12 to +12 dB | 0 dB |

**Stereo and surround**

| Control | What it does | Range | Default |
| --- | --- | --- | --- |
| Width | Narrows or widens the wet signal | 0 to 200% | 100% |
| Cloud size | Lets the reverb follow where the sound is panned. 100% fills the room; lower gathers it around the sound | 0 to 100% | 100% |
| Cross-feed | How much each input side reaches the opposite side. At 0 the left and right get separate reverbs | 0 to 100% | 100% |
| Mono below | Sums the wet signal to mono under this frequency | Off to 500 Hz | Off |

**Output**

| Control | What it does | Range | Default |
| --- | --- | --- | --- |
| Wet low cut | Removes low end from the wet signal | 20 to 1000 Hz | 80 Hz |
| Wet high cut | Removes top end from the wet signal | 1 to 20 kHz | 14 kHz |
| Ducking | Turns the tail down while the dry signal plays, or while another track does (see [Ducking from another track](#ducking-from-another-track)) | Off to 100% | Off |
| Ducking return | How slowly the tail comes back after ducking: short to fill every gap between words, long to stay out of the way until the phrase ends | 50 to 2000 ms | 250 ms |
| Ducking focus | How far ducking keeps to the frequencies of the sound it follows (see [Ducking only what gets in the way](#ducking-only-what-gets-in-the-way)) | 0 to 100% | 0% |
| De-ess | How far sharp sounds are softened on their way into the reverb (see [Softening sharp sounds](#softening-sharp-sounds)) | 0 to 100% | Off |
| Through | How far the sound goes through what you chose to play it through, such as a radio or a closed door. The button beside the value names it and opens the window to choose (see [Through a radio or a closed door](#through-a-radio-or-a-closed-door)) | Off to 100% | 100%, with nothing chosen |
| Drive | How hard the sound is driven on its way into the reverb (see [Warmth and grit](#warmth-and-grit)) | Off to 100% | Off |
| Echo | Repeats the sound on its way into the reverb (see [Echoes into the reverb](#echoes-into-the-reverb)) | Off to 100% | Off |
| Echo time | The time from one repeat to the next: a note at your host's tempo, or milliseconds with the note button beside it off | 1/64 to 1/2, or 30 to 2000 ms | 1/8D |
| Output | Trims the plug-in's output | -24 to +12 dB | 0 dB |
| Low CPU | See [Low CPU and latency](#low-cpu-and-latency) | On, Off | Off |

### Ducking from another track

Ducking normally follows the track the reverb is on. To make the reverb step back for something else, such as a lead vocal or dialogue:

1. In your DAW, send that track to Drenched's **Sidechain** input.
2. Turn up **Ducking**, then click **Track** beside it so it reads **Side**.

The reverb now drops while the other track plays and returns when it stops. You never hear the sidechain itself. With nothing sent to it, nothing ducks. The standalone app has no sidechain.

### Ducking only what gets in the way

Turn up **Ducking focus** and ducking works by frequency. Drenched listens to the voice, or whatever else ducking follows, in seven bands, and turns the reverb down where that sound is strongest. The rest of the tail carries on, so a voice stays clear without the room seeming to come and go.

At 0% the whole reverb drops, as ducking always has. At 100% only the parts under the voice do. In between is a mix of the two. It follows the sidechain as well, and does nothing while **Ducking** is off.

### Softening sharp sounds

A bright "s" or a cymbal can splash into a plate or a hall and ring on as a hiss. Turn up **De-ess** and Drenched turns the top of those moments down on their way into the reverb. The dry sound is never touched, so the voice itself stays as bright as it was.

It goes by how sharp a sound is and not how loud, so there is no threshold to set. Try 50% on a lead vocal. It works on every space, and on the mics from the Mics window. A reverb [saved as a file](#your-own-impulse-responses) leaves it out, because it follows the sound going in.

### Warmth and grit

Turn up **Drive** and the sound is pushed into a soft curve on its way into the reverb, like a tape machine or a chamber's amplifier worked hard. The room rings with a thicker, warmer sound, and at the top of the range a gritty one. The dry sound stays clean.

An ordinary level stays about as loud however far you turn it. Quiet sounds come up and loud ones are held down, so the reverb of a drum kit or a vocal also gets steadier. Try 30% for warmth and 70% or more for an effect. It comes after **De-ess** and before **Echo**, and a reverb [saved as a file](#your-own-impulse-responses) leaves it out.

### Echoes into the reverb

Turn up **Echo** and the sound repeats on its way into the reverb, as if you had put a delay in front of it. You hear the room answer again and again, each time quieter and a little darker, while the dry sound plays once. Higher keeps the repeats going for longer; they always die out.

**Echo time** starts on a dotted eighth note at your host's tempo. Type another note into the value, or press the **note button** beside it for milliseconds. With no tempo from the host, it plays the milliseconds set, 375 ms to begin with. For short, clear repeats, choose a dry space or a short decay; for a long wash, a hall.

### Through a radio or a closed door

**Through** plays the sound through something small, old or in the way before the space hears it: a telephone, a kitchen radio, the neighbours' wall. The dry sound comes through it too, so at a low Mix you stand beside the radio, and higher up you hear the room it plays in.

Click **Through** and choose from the pictures, or move among them with the arrow keys and press Enter. The line under them says what you chose.

| | |
| --- | --- |
| Loudspeakers | Telephone, Mobile phone, Intercom, Walkie-talkie, Pocket radio, Valve radio, Old television, Laptop, Headphones (somebody else's, from the next seat), Answering machine, Gramophone, Car radio, Jukebox, Guitar amplifier, Megaphone, Station loudspeaker, Cabin loudspeaker (over the seats of a plane, a train or a bus), Old cinema |
| In the way | Closed door, Window, Wall, Floor above, Parked car (from the pavement), Under water |

- **The slider** sets how far through it the sound goes: from a touch to all the way for a loudspeaker, from open to shut for a door or a window, from thin to thick for a wall. Your host lists it as **Through amount**. Automate it, and a radio on a table opens out into the whole score, or a door swings shut.
- Choose the same one again, or click **Off**, to take it away. One fades into the next, so you can automate **Through** as well.
- **Hear it** plays the [test sound](#hearing-a-space-without-your-daw-playing) through it and into your space, with your DAW stopped.
- Loudspeakers squash the sound and rasp a little, as small ones do. That follows the level of your track, so a quiet one is bent as much as a loud one. What stands in the way only filters.
- A stereo sound comes out of the middle, as it would from one loudspeaker. A laptop, a car, headphones and whatever stands in the way keep some of its width. In surround, each channel keeps its own place.

Drenched works these out from how such things behave; they aren't recordings. The [presets](#presets) under **Played through something** put them in a room that suits them: an announcement in a station, an old film at the cinema, a club heard from the street.

Through comes before **De-ess**, **Drive** and **Echo**. A reverb [saved as a file](#your-own-impulse-responses) leaves loudspeakers out, because they bend loud sounds more than quiet ones, and keeps headphones and whatever stands in the way.

## The decay graph

Each point is one octave band's decay time, from 0.1 to 20 seconds.

- Drag a point up or down, or type a value in the box for its band.
- With a point focused, Left and Right move between bands, Up and Down change it by 0.1 s (0.01 s with Shift), Page Up and Page Down by 1 s, and Home and End go to 0.1 s and 20 s. The keys are the same in every look, including Strata and Rotunda, where the graph is drawn sideways or round.
- The Decay control scales all eight at once.

### Left and right unlinked

Click **Link** to unlink the two sides. Each side then keeps its own curve: choose **Left** or **Right** to pick the one you edit, and the other is drawn faintly behind it. Unlinking starts the right side on the curve it was already playing, so nothing changes until you drag. On surround, side and rear speakers follow their side and centre speakers play the average. Click **Link** again and both sides go back to the left curve.

## Windows

### Wet EQ

Up to twelve bands on the reverb alone, after the wet low and high cuts. Each band is a low shelf, a bell or a high shelf. The dry sound is not touched, and a band at 0 dB does nothing, so it starts flat: a low shelf at 100 Hz, bells at 250 Hz, 700 Hz, 2 kHz and 5 kHz, and a high shelf at 10 kHz. When any band is in use, the Wet EQ button shows a small marker.

The EQ is worked in two places with the same points: on the main display, where **EQ** beside the decay graph puts it in the graph's place (every look draws it its own way; **Decay** brings the graph back), and in the **Wet EQ** window, which adds a table for typing values.

- Drag a point sideways for frequency and up or down for gain. Scroll over a bell, or drag it with Alt held, to change its Q. Shift gives fine steps.
- Double-click a point to return it to 0 dB. Double-click an empty part of the graph to add a bell there; **Add band** adds one at 1 kHz. There are twelve bands in all.
- Click a point and the buttons on the graph act on it: **Shape** (a low shelf, a bell or a high shelf), **Solo**, and **Remove**, which takes the band off the graph and sets its gain to 0 dB.
- **Solo** plays that band's part of the reverb alone, with the dry sound muted, for as long as it is on. It is a thing of the window, not the session: closing the window, loading the session again or bouncing plays everything.
- From the keyboard, a point takes the arrow keys (frequency and gain), Page Up and Page Down (a bell's Q), Backspace (0 dB), S (solo), Delete (remove) and Home and End (the first and last band).
- The table in the Wet EQ window lets you type Frequency, Gain and Q for each band, and choose its shape.
- **Tame ringing**, in the Wet EQ window, finds up to four notes that ring on longer than the rest of the reverb, and sets a narrow cut at each in a band of its own. It listens to the reverb as it plays, with your mics, the Morph space and the living tail, but before the EQ, and leaves alone what the wet low cut and high cut already take away. If nothing stands out, it says so and changes nothing. It suits small rooms and impulse responses you have made or found. About half the recorded spaces have a note or two of their own, mostly low ones: they are part of how the place sounds, so cut them only if they get in the way. The cuts are ordinary bands: move, ease or remove them, or press **Undo**. They stay when you change space, so remove them or choose **Reset to flat** for a new one.
- **Reset to flat** zeroes every band and puts the first six back where they started.
- The live spectrum of the reverb is drawn faintly behind the curve.

### Waterfall

The response you are hearing, measured. The large panel shows it one of three ways: **Energy over time** (a ridge per moment in third-octave bands, 0 to -72 dB), **Waveform** (the whole response, left above right, 0 to -80 dB below its loudest moment) and **Early reflections** (its first 0.2 seconds the same way, 0 to -50 dB, where the direct sound and the first reflections stand apart). Beside it are the broadband **Decay**, **RT60 by octave** (a dash means a band couldn't be measured) and the **Live spectrum** of the reverb alone, whatever the mix. Drenched only analyses while one of these windows or the Wet EQ is open. After a change it shows "Measuring the new response" until the new one is ready.

**Keep open in its own window** moves it to a small window beside Drenched's, which stays in front of your DAW while you go on working. Drag its edges for another size. It follows the space and the look, hides and closes with Drenched's own window, and isn't saved with the session.

### Mics

**Mics** opens a plan of the room, seen from above with the stage on the left, and lets you place your own mics in it. They play in the modelled rooms, in the recorded rooms marked **Spot mics** in Spaces, and in your own B-format files. Those were captured in B-format, a recording of the sound arriving from every direction at one spot, so there every mic stands at that spot: you can't move it, but you can turn and tilt it and choose any pattern, and it sounds as that mic would have at the recording. Many of these rooms were recorded at more spots, or with the sound played from more places: **Spot** at the top of the window lists them. Choosing one downloads it (most are under 2 MB; it is kept for next time, and checked before it plays), and your mics then stand there. The built-in spot plays until it arrives, and a session remembers the spot it used. New spots are added to the list as they are recorded, with no update to install: while the Mics window is open, Drenched looks for a newer list of spots once a day (it fetches only that list, from the same place as the spots, and sends nothing about you), and keeps it so the new spots are there offline too. In the other recorded rooms, an algorithm or your own impulse response in any other format the plan is greyed and says why, and your mics come back when you choose a room they play in. Where another recording of the same room has spot mics, a button switches to it: St Paul's Hall opens on its ORTF pair, and its **Coincident pair** recording is the one your mics play in.

- **Add mic** puts a cardioid where the main pair stands, facing the stage. Drag it on the plan, or type where it stands (From stage, Across, Height, in metres; not shown at a captured spot, where it can't move), where it points (Aim and Tilt, in degrees), its Pattern (Omni, Wide cardioid, Cardioid, Supercardioid, Figure-eight), Pan, Delay and Invert.
- **Add array** adds a ready-made set of mics in a group of its own, centred where the main pair stands: **Spaced pair** (two omnis 60 cm apart), **Near-coincident pair** (two cardioids 17 cm apart, angled 110 degrees), **Coincident pair** (two cardioids at one point, 90 degrees), **Crossed figure-eights**, **Tree** (three omnis, the centre one nearer the stage) and **Room four** (a front pair, plus a pair 3 m behind facing the back of the room). The group plays in the Main mix, so it costs no extra CPU until you give it a lane. Move, turn or change any of its mics afterwards. At a captured spot all its mics stand together, so the arrays made only of omnis, Spaced pair and Tree, wait for a modelled room: there they would be one mic.
- With a mic focused (Tab to it), the arrow keys move it half a metre (Shift: 10 cm), **[** and **]** turn it 15 degrees (Shift: 5) and Delete removes it.
- Removed a mic or a group by mistake? **Undo** above the list brings back the last one you removed, exactly as it was, with a group's mics and its lane. It's there until you change the mics some other way or close the window.
- **Add group** makes a group of mics. Each group plays in the Main mix or through one of four lanes, Group 1 to 4, whose level and mute are host parameters you can automate. A group in a lane can be marked Close or Far for the **Close/Far** control in the window's footer. **Solo** (S) beside a mic hears it alone.
- **Moving a group while it plays.** A group in a lane has a row of three fields under its name, **Across**, **Along** and **Turn**, which are also host parameters you can automate: **Mic group 1 across** moves the whole group sideways (positive is to the right as you face the stage), **Mic group 1 along** moves it towards the back of the room (positive) or towards the stage (negative), both in metres, and **Mic group 1 turn** turns it round its own middle, mics and aims together, in degrees (positive turns right). They add to where the mics stand in the window, keep the group inside the room, and are 0 until you move them, so nothing changes until you do. Each change rebuilds the room for that moment, with a short crossfade, so a fast sweep moves in small steps rather than gliding; a bounce follows the automation at the same place every time. In a room with **Spot mics** the mics can't leave the spot, so only **turn** is heard there and Across and Along are greyed. Type a side with the number if you like ("2 left", "3 back", "30 right"). While a group is moved, the plan also draws each of its mics, dashed, where the automation has taken it, joined to where you put it; drag or type the mic itself as usual.
- **Own output** under a group in a lane sends that group to its own output, a separate track in your DAW, instead of the main mix, so you can mix close and far mics on their own channels. Drenched has four extra outputs, **Mic group 1** to **Mic group 4**, one for each lane; they stay off until your DAW turns them on, and the window says which channels a group plays on. Until the DAW turns its output on, the group stays in the main mix, so nothing goes silent. The group keeps its level, mute, Close/Far and the Mix knob's share of reverberation, so the main output and the group outputs added together sound the same as the group in the main mix. The dry sound stays on the main output. A group output can have its own speaker layout: a 5.1 group on a stereo output, say, folds down to it. How you turn them on and route them to tracks depends on the DAW: look for the plugin's extra outputs in the track's routing. In Ardour, leave **Strict I/O** ticked on the track unless you want these outputs: without it, Ardour turns them all on and its own panner spreads them around, so the sound can seem to vanish. The VST3 and CLAP versions have these outputs. The Audio Unit (Logic, GarageBand) and the standalone app don't, because those play only an effect's first output, so they don't offer **Own output**.
- Mics cost CPU only through the reverbs they play in. Mics in the Main mix share the main reverb, and each of Group 1 to 4 runs one reverb of its own, however many mics it holds. Under **Add mic**, the window says what the next mic will cost before you add it: nothing, or about how much more CPU when it starts a group's own reverb. Near the limit it warns you, but it always lets you add the mic. The CPU readout shows the total.

### Presets

A preset keeps a sound you can load in any project: every setting, the space and your mics (with the spot they stand at). Open **Presets** from the Spaces window's tools.

- **Save new** saves the current settings. Type a name first, or leave it empty to use the space's name. If the name is taken, the new one is numbered, so saving never replaces a preset.
- **Yours** lists your own presets, and **Ready-made** the ones Drenched comes with: starting points for vocals, drums, instruments, orchestra and choir, film and dialogue, sounds [played through something](#through-a-radio-or-a-closed-door), and effects. Those named after a note, or **in time**, follow your host's tempo. A ready-made one can't be changed; load it, adjust it and save it as your own.
- **Search** finds a preset in either list by its name, its space or its group: "plate", "vocal hall", "drums". While you search, each list's button shows how many it has.
- **Load** plays it. The preset last loaded or saved is marked in the list. **Go back** returns to the settings you had just before the last one you loaded.
- **Start** makes new instances of Drenched open with that preset, from either list, on this computer. Click it again to have them open as Drenched comes. Projects you have saved open as you saved them. If you change the preset, new instances open with the change.
- Anything you have [locked](#ab-locks-freeze-and-bypass) keeps its value. If Drenched is on a send, set Mix to 100% and lock it, and presets won't touch it.
- A ready-made preset leaves Output, the speaker settings and **Side** as they are, and plays without mics from the Mics window. Your own presets set all of these to what you saved.
- **Update** replaces what a preset holds with the current settings, and **Delete** removes it. Both ask **Sure?** first. A deleted preset goes to your computer's bin where there is one.
- Type in a name in the list to rename that preset.
- Freeze, Bypass, Low CPU and Level match aren't kept, and the Scene parameter and the project's scenes stay as they are.
- **Show the folder** opens Documents/Drenched/Presets, where each preset is one file. Copy them to back them up, move them to another computer or send them to someone; put a preset file there and it's in the list the next time you open the window.
- **Drop a preset file on Drenched's window** to add it to your presets and load it. If it plays someone's own impulse response, drop that file with it, or all its files if it is split; one **Undo** takes back both. If the name is taken, the new one is numbered. Drop several presets and they are all added, but none is loaded, and an impulse response dropped with them isn't used.
- A preset that plays your own impulse response keeps a copy of that file in the **Impulse responses** folder beside it, and plays the copy when the original has moved or changed. To take your presets to another computer, copy the whole Presets folder. To send one to someone, send its impulse response too, and they can drop both on Drenched's window, then choose **Update** to keep the two together. If you have another file with the same name, Drenched tells it from theirs by its size, and asks for theirs rather than playing yours. Deleting a preset leaves the copy, because a project may still play it. A preset saved before this version has no copy until you **Update** it.

A project never depends on a preset: it saves its own settings, so changing or deleting the preset later doesn't change it. For different settings within one project, or to automate them, use [Scenes](#scenes).

### Scenes

A scene stores every setting, the space and your mics (with the spot they stand at) under a name, up to 32 per session: one per shot or location. Scenes stored before Drenched kept mics in scenes leave your mics as they are.

- **Store as scene N** saves the current settings. Type in a name field to rename.
- **Recall** loads it, **Update** overwrites it with the current settings, and **Delete** removes it (the others keep their numbers, so their automation still works).
- Automate the **Scene** parameter to change rooms on the cut. **Off** leaves the settings alone.
- Freeze, Bypass, Low CPU and Level match are not stored; they stay as they are.
- Playing, scenes follow automation within about a twentieth of a second, plus the moment a recorded space or your own file takes to load, the first time; the room plays on as it was until then. A scene whose file can't be found shows it as missing, as a session does, so you can find it in Spaces. An offline bounce changes the scene, room and all, at the point the automation moves, the same in every bounce.

### Help tags

**Help tags** in the Spaces window's tools turns the tags that appear beside each control on or off. Off, nothing appears beside a control, but the strip still describes the control under the pointer or with the keyboard, and screen readers still read each control's sentence. The setting is kept per computer, not in the session, so every instance and every session follows it.

- **Hide one tag.** Click **Hide this tip** at the bottom of the tag. From then on, resting on that control shows only a small **Show tip** in place of the tag; click it to bring that one tag back.
- **Hide them all.** Click **Hide all tips** on any tag, or click **Help tags** in the Spaces window's tools.
- **Bring them back.** Click **Help tags** again to turn them on. When you have hidden any one at a time, **Show hidden tips** appears beside it and brings back every one of them (and turns help tags on).

Tags you hide one at a time are kept per computer too.

### Tips

The short tour of the screen from [First look](#first-look): press **?** (with no value field focused) or click **Tips** in the Spaces window's tools. Each tip lights one control and says what it does; a control the look or view doesn't have is left out.

### Reverb speakers

Sets the reverb's level (Off to +12 dB) and delay (up to 100 ms) in each output speaker, with a meter for each: push the rears later and quieter for depth, or line up speakers at different distances. The dry sound is unchanged, and the LFE gets no reverb.

- **Mute** silences the reverb in a speaker and keeps its level for when you turn it off again.
- **Solo** plays the reverb in that speaker alone, even a muted one, with the dry sound muted. Solo others too to hear them together. Closing the window ends it, and a bounce ignores it.
- **Reset all** clears everything here.

Levels, delays and mutes are saved with the session and its scenes, but can't be automated. On an [Ambisonic output](#ambisonic-output) there are no speakers to set, and the window says so.

### Capture a space

Records a real room as an impulse response. It is saved as a dated WAV in **Documents/Drenched/Captures** and plays straight away. Beside **Record with**, choose between:

- **This track** (**This computer** in the standalone app), when Drenched is in the room: it plays the sweep and records the microphones itself.
- **A recorder or phone**, when it isn't: you take the sweep there as a sound file and bring back a recording.

| Option | Choices | Notes |
| --- | --- | --- |
| Method | Sine sweep, Hand clap | A sweep is cleanest; a clap needs no speakers |
| Listen for (clap, this track) | 5, 10, 20 s | Clap again if one goes wrong; the best clap is kept |
| Speakers (sweep) | Left only, or One speaker; Left, then right | Left, then right gives true stereo with two microphones, and true surround with more |
| Sweep length | 5, 10, 20 s | Longer rises further above background noise |
| Ring-out | 3, 6, 12 s | Make it longer than the room takes to fall silent |
| Sweep level (this track) | -24, -18, -12, -6 dB | Start low; aim for a mic peak around -12 dB |

#### On this track

Put Drenched on a track whose input is the room microphone. One or two microphones are used. For a sweep, turn input monitoring on and set the speakers to a comfortable level; while it runs, the outputs play only the sweep. For a clap, clap once sharply where the sound should come from, then keep still while the room rings out.

Click **Start capture**; **Stop capture** cancels. Drenched tells you if the mic heard almost nothing or a sweep clipped. Changing audio settings mid-capture drops the take.

In the standalone app the window shows which microphone it will record, and **Audio settings** beside it picks another. Drenched switches the input on for the capture and off again afterwards.

#### With a recorder or phone

1. Click **Save the sweep**. Drenched saves it as a WAV in **Documents/Drenched/Sweeps** and shows you the folder. Copy it to whatever will play it in the room.
2. In the room, stand the speaker where the sound should come from and the microphones where you would listen. Start recording, play the sweep as loud as the speaker stays clean, and stop once the last chirp has died away. If something interrupts it, just play it again: the best one is used.
3. Back at Drenched, click **Load the recording...**, or drop the file on the Capture window. If the recorder wrote a file for each microphone, choose or drop them all together. The window's settings needn't match the sweep's, as Drenched can tell which one it hears.

For a clap there is nothing to save: record a few, then load the recording. The loudest clap in the first three minutes that didn't clip is used, so cut out anything louder, such as the recorder being put down.

A few things make a better capture:

- **Turn off** the recorder's automatic level, noise reduction and voice processing, which change how the room fades. A phone's own voice recorder often can't; a recording app that can is worth having.
- **Record a WAV at 48 kHz** if you can. WAV, AIFF and FLAC recordings load everywhere; on a Mac, so do a phone's .m4a files.
- **One speaker**'s sweep is a mono file, so play it from a single speaker, or switch the other one off. **Left, then right** is a stereo file for a pair.
- **More than two microphones** play in a surround file's order: front left and right, centre, LFE, then the surrounds. Three, five and seven leave out the LFE, and four are the front and rear pairs. With a sweep from two speakers they make two files, one for each speaker, which play as one: true surround.
- **A file for each microphone** works when the names differ only by a number or a side: "Nave_Tr1" and "Nave_Tr2", in the order of their numbers, or "Nave L" and "Nave R". Use the files of one take, at their full length.
- **An Ambisonic microphone**'s recording needs to be B-format, with "AmbiX" or "FuMa" in its name.

If the space could be better, because the recording was noisy, clipped or changed level by itself, the window stays open to say so and what to try.

### Match a room

Hear a room's decay in an ordinary recording. Click **Match a room** and choose a recording made in the room: a voice, a band or a drum kit, with pauses where the sound stops and the room rings on. Use WAV, AIFF or FLAC, at least five seconds long (only the first ten minutes are used).

Drenched sets the decay graph to what it heard, switches to the closest space, and tells you which bands it had to estimate. Then drag the graph to adjust.

### Describe a room

Make a room from a few words, or from a photograph of it. Choose **Describe a room...** in the Spaces browser.

**Words.** Type what the room is like: "small tiled bathroom", "stone cathedral, long and narrow", "carpeted living room with curtains, 5 by 4 metres". As you type, the window says what it understood: the kind of room, its size in metres, its surfaces, how long it rings at 1 kHz and the first reflection, with the words it used underlined. Press Enter or click **Hear it** to play it. Drenched knows 90 kinds of room by more than a thousand names (bathroom, church, cathedral, concert hall, car park, cave, forest...), 13 of them the insides of vehicles (car, van, caravan, bus, train, plane, submarine...), sizes (tiny, small, large, huge, long, narrow, high, low), measurements ("5 by 4 metres", "20 by 30 feet", "12' x 15'", "12 m long", "3 m high", "40 square metres", "seats 800"; a number with no unit counts as a size only when it says which side it is or is one of the sides written in a row, so "Studio 2" or "a 2 second reverb" doesn't change the size, and for the decay itself use the graph), surfaces (tiled, stone, concrete, brick, glass, wood, carpet, curtains, plaster, marble, metal, foam, books), what is in it (empty, furnished, cluttered, full of people), how it sounds (reverberant, dead, bright, dark, boomy) and where you are (close, far, at the back). The same words always give the same room; words it doesn't know are ignored, and with no kind of room named you get a plain room of the size and surfaces given.

**Photograph.** Click **Photograph...** and choose a JPEG, PNG or GIF of the room, or drop the picture anywhere on the window (but not on **Your own IRs**, where it becomes the picture of the file that plays). Drenched looks at it for a second or two and says what it took the room for ("Looked like church/indoor (93%)") and what it is made of, then plays that room. The picture is read on your computer; nothing is sent anywhere. The looking uses the Places scene recognition model from MIT (see Recording credits for its licence), which knows 365 kinds of place and a hundred surfaces and qualities. It judges the whole picture, so a photograph that shows the room rather than the people in it works best; if it guesses wrong, describe the room in words instead.

The described room is a modelled space: its decay is worked out from its size and surfaces (Eyring's formula, with air absorption at the top), and then it is yours to shape like any other space, with the graph, Size, Pre-delay and the rest. It is named for your words or the picture, and shows in the browser under **Modelled**. Sessions and scenes keep the room as described, so it comes back exactly, and describing another room replaces it.

### Recording credits

Lists who made each recorded space, its licence, and any changes made to it (such as resampling or trimming), and the same for the recordings behind the [test sounds](#hearing-a-space-without-your-daw-playing). It also says where the pictures come from: most are photorealistic illustrations made with AI, not photographs. A recorded space's picture is an impression of that room, made from a description of it, unless the credits name it as a photograph of the place itself; the modelled spaces show a kind of space. The pictures in [Look around](#look-around) are photographs of the rooms themselves, and have a list of their own there.

### What's new

Lists what recent versions of Drenched brought, each with a button that opens the window it is about. After you install a newer version, the button in Spaces says how many things there are to see, and those are marked **New** in the list until you close Drenched's window. Nothing pops up by itself.

When a newer Drenched than yours is out, the button and the window say so. Get it where you got this one. Drenched reads that with the list of new spaces, which it fetches once a day when you open Spaces, and sends nothing about you.

## Looks

Click the **Drenched** name in any look to open **Choose a look**. Every value stays where it is. The look is saved with the instance and becomes the default for new ones.

| Look | Tag |
| --- | --- |
| Anodised | The slab |
| Section | The drawing sheet (plan and section drawings, with the room map) |
| Catalogue | The plate |
| Field | The plot is the screen |
| Vitrine | The photograph |
| Signal | The poster grid (a pixel room and bar graph) |
| Aperture | The light (the default) |
| Contact | The print |
| Strata | The landscape (decay drawn as ridges) |
| Rotunda | The round (decay drawn as a circle) |
| Material | The surface (colours follow the room's surface) |
| Folio | The spread |

## A/B, locks, Freeze and Bypass

- **Undo** and **Redo**, beside A and B, take back what you changed in Drenched's window and make it again: controls, the space, mics, presets and scenes, up to 100 steps. One drag is one step. Point at a button to see what it does; when it has nothing to do it is dimmed. Ctrl+Z and Shift+Ctrl+Z do the same (Cmd on a Mac) after you have clicked in the window. An undo changes only what that step changed, so your host's automation is left alone. Freeze, Bypass, Low CPU, Level match, locks and the look aren't steps, nor is switching between A and B. The steps last while the plugin is open and aren't saved with the session.
- **A** and **B** are two snapshots of every setting and the space. B starts as a copy of A; changes go to whichever is selected, so switch back and forth to compare. Freeze and Bypass are left out. When they differ, **Copy A to B** (or **Copy B to A**, from the one in use to the other) at the foot of the Presets window makes them the same again, so you can keep the one you prefer and try something new; **Put B back** takes that back, until you change something or switch. The snapshots are not saved with the session.
- **Locks** hold a value when you change space or load a preset (see [What changes when you change space](#what-changes-when-you-change-space)). They are saved with the session.
- **Freeze** holds the tail indefinitely while it's on; a ring breathes around the button while it holds. Crossover sets the frequency below which a frozen room keeps fading. Freeze is not stored in scenes.

### Bypass

**Bypass**, beside A and B in every look and in Stage view, plays only the dry sound, still in time, so you can hear what the reverb adds. While it is on, the button lights and the space's picture and decay graph lose their colour. It is the same switch as your host's bypass: turning either on turns the other on, and the reverb fades out and back in rather than clicking. It is saved with the session and can be automated, but scenes and A/B leave it alone.

## Ambisonic output

Drenched can play its reverb as Ambisonics (B-format), for VR, 360 video and Atmos beds: put it on a track or bus whose layout is Ambisonics of first, second or third order (4, 9 or 16 channels) in AmbiX order and scaling (ACN with SN3D: W, Y, Z, X first). Your Ambisonic decoder or binaural renderer then turns the sound field into speakers or headphones, and can turn it with the listener's head. A higher order places sounds more sharply; the first four channels are the same at every order.

- **Recorded rooms marked Spot mics in Spaces**, and your own B-format files, play their B-format recording as it was captured: the reflections arrive from where they arrived in the room. Size, decay, the decay graph, Living, the direct sound and the other controls shape it as they shape the stereo recording, and it plays at the same level. These recordings are first order, so on a second or third order track they fill the first four channels and leave the rest silent, as any first-order recording does in a higher-order mix.
- **Modelled rooms and algorithms** are rendered as a sound field from the room itself: each early reflection arrives from the wall, floor or ceiling that sent it, and the late reverb comes from all round you. The controls shape them as they shape the stereo sound, at the same level, and they are rendered at the track's order.
- **Every other room** (the recorded rooms without spot mics, and your own stereo or surround files) plays its stereo reverb as a sound field, at the track's order: the early reflections from the left and right front, where the stereo pair heard them, and the late reverb from all round you, above and below too. A room with mics of your own plays the mics' stereo mix in the same way.
- The dry sound plays from where it comes in, at the track's order: a mono input from the front, a stereo input from the left and right front, and an Ambisonic input of the same order as it is.
- **Width** narrows the reverb towards W, the part that has no direction: at 0 only W is left. **Mono below** does the same below its frequency.
- **Reverb speakers** has nothing to set, since a sound field has no speakers until it is decoded. Speaker levels and delays you set for a speaker layout are kept for when you go back to it.
- A **Mic group** output plays Ambisonics of the same order when the main output does; a host can't give one a speaker layout or another order then, nor the other way round.
- **Ambisonics beside stereo.** To make an Ambisonic mix and a stereo (or surround) one at the same time, keep the track as it is and turn on Drenched's extra output **Ambisonic**, after the four Mic group outputs, at first, second or third order. It plays what the main output would if you set it to that Ambisonic layout, the morph space, your mic groups and the dry sound included (a group on its own output too, so it is always the whole mix), while the main output plays on exactly as before. It runs a second copy of the room for its own channels, so it adds to the CPU readout while it is on (more at higher orders), and costs nothing while it is off, as it is until your DAW turns it on. **Morph** fades it to the morph space just as it fades the main output. Like the group outputs, it is in the VST3 version; on the Audio Unit, set the track itself to Ambisonics instead.
- The Stage view's meters are named W, Y, Z and X, then V, T, R, S, U at second order and Q, O, M, K, L, N, P at third, and the output reads, for example, **Ambisonics (AmbiX), 4 channels** or **Ambisonics (AmbiX), 3rd order, 16 channels**.
- The VST3 version plays Ambisonics in hosts with Ambisonic tracks, such as Cubase and Nuendo. The Audio Unit plays it in hosts that offer an Ambisonic layout to effects. The CLAP version doesn't yet, as CLAP has no Ambisonic layout that Drenched can read. Orders above third are refused, so the host offers another layout.

## Low CPU and latency

Drenched normally runs with no latency. **Low CPU** runs the reverb on about a third of the processing by playing everything about 21 ms late. Your host makes up the delay, so tracks stay in time, but leave it off when you play live through the reverb. It can't be automated, and scenes leave it alone. Bypassing Drenched in your host keeps the same delay, so the dry sound stays in time, and the reverb fades out rather than cutting off.

On a track with nothing playing, Drenched rests once the room has died away, so it takes next to no processing. It wakes the moment sound arrives, with nothing lost.

### The CPU readout

Beside the meters, **CPU** shows how much of each audio block this Drenched takes, as an average over the last ten seconds. It times its own work only, not your host's or other plug-ins'.

- **Near limit, 62%**, with a dashed outline and a triangle, means the slowest block in a thousand took more than half its time, or a block ran late in the last ten seconds. It goes back to the plain figure after five seconds under 35%.
- **Ran late 3 times. Clear**, a solid block, means blocks did not finish in time: you may have heard a click or dropout. It stays until you click it, so you see it even if you missed the moment. Clearing it changes nothing else.
- **Paused for bounce** shows while your host renders offline, which can take as long as it needs.

The readout only warns; Drenched never turns anything down by itself. If it runs late, try **Low CPU**, a larger buffer in your host, or fewer instances.

## Sessions and automation

- Every setting, the space, locks, the view, the look, the speaker settings, the scenes and the window size are saved with the session.
- Changing any of them tells your host the project has changed, so it asks you to save before closing. Resizing the window doesn't, and neither do scenes recalled by automation as it plays.
- Sessions from earlier betas load and sound the same. New controls start at the setting that matches how older versions played.
- A session saved by a newer Drenched than yours still opens, with a note that this version plays it differently. Saving it again keeps what the newer version asked for, so it plays right when it goes back.
- Sessions saved before this version play your own files and the recorded spaces at the level they always did, saved again or not: louder when the session runs above the file's own rate (a 44.1 kHz file 3.4 dB louder at 96 kHz, 6.5 dB at 192 kHz), and usually quieter below it (a 96 kHz file about 3 dB quieter at 48 kHz). New sessions play each at the level it has at its own rate, at any session rate.
- Sessions saved before this version also stop those recordings where they always did, just above their hiss, saved again or not. New sessions let them die away (see [Your own impulse responses](#your-own-impulse-responses)).
- Bouncing offline, changes to the room (decay, size and the other settings that reshape it) take effect at the moment they are automated, so a bounce sounds the same every time. Rebuilding the room makes a bounce with a lot of room automation take a little longer.
- Mic groups (see Mics under Windows): your host also lists **Close/Far** and four mic groups, each with a level and a mute (**Mic group 1 level**, **Mic group 1 mute** and so on). Each group also has **across**, **along** and **turn** (**Mic group 1 across** and so on), which move and turn its mics while the song plays. They do nothing until a modelled space has mics placed in groups, so older sessions sound as they did. The plugin also has four extra outputs, **Mic group 1** to **Mic group 4**, for groups set to **Own output**; they are silent otherwise. After them comes one more, **Ambisonic**, off until your DAW turns it on (see [Ambisonic output](#ambisonic-output)). Moving Close/Far towards far turns the close groups down, and towards close turns the far ones down; groups set to neither, and the Main mix, stay as they are. A session with mics placed needs this version of Drenched or later.
- Every parameter can be automated except Low CPU. Decay is shaped through its eight bands, as hosts see them; the positions, the wet EQ and Scene are all automatable.
- In a DAW that groups a plugin's parameters, most of Drenched's are in folders, such as **Decay**, **EQ bands 1 to 6**, **Mic groups** and **Into the reverb**. The main controls, Scene and Bypass stand beside them.
- The CLAP version hands a controller its eight knobs in ready-made pages, from **Main** and **Decay** to the wet EQ, two bands to a page, and the mic groups. Bitwig Studio 5 and later show them under the device's **Remote Controls**; other DAWs that load CLAP may not.
- Values you type into your host's own fields (an automation lane or its parameter list) read as they do in Drenched: "12k", "0.1 s", "1,5", "off" and "20% left" all work. Hosts and control surfaces with room for only a few characters show short names, such as "Dcy 1k" and "RDcy 1k", so no two controls look the same.
- Your own IR files and captures are files on disk, and a session remembers where. If a file has moved, or the session came from another computer, Drenched looks for it in the same place under your home folder, in the folder you last loaded an IR from, and in your captures. If it still can't find it, open **Spaces** and choose **Find** with the file's name: your decay and other settings stay as the session saved them.

## 32-bit notes

Every feature is in both the 32-bit and 64-bit versions, and sessions move freely between them. The strip says **Beta · 32-bit** when the 32-bit version is loaded.

- There is no 32-bit Mac version, and no AAX.
- A 32-bit host has little memory, so long surround reverbs at high sample rates are shortened, and Drenched tells you how far. For example, 7.1.4 plays 27.8 s at 48 kHz and 6.9 s at 192 kHz. Stereo keeps 41.7 s at 192 kHz and mono twice that, which only a long file stretched by Size, or a long reverb above 192 kHz, goes past.
- Use the version that matches your host. Bridge only if you must, for example to keep an old 32-bit session working in a 64-bit host; REAPER bridges by itself. Many other hosts' bridges only handle VST2, which Drenched doesn't offer.

## Reporting bugs

Click **Report a bug** (on the Beta chip at the top, or in the Spaces
window's tools), say what you did, what you expected and what happened,
and press **Send report**. It goes straight to the developer with your
setup added: Drenched's version and build, format, host, system, sample
rate, buffer size, channels, space and look, and the last few things
Drenched did. **What's sent with it** shows all of it before you send. Add
your email if you'd like a reply.

If Drenched crashes, it saves a short crash report. The next time it
opens, it offers to send it: say what you were doing if you remember, and
press **Send crash report**, or **Don't send** to throw it away. Nothing is
sent unless you press Send.

Without an internet connection, **Copy instead** copies the whole report:
paste it into an email to whoever sent you Drenched, with the session, any
IR file you loaded, and a screenshot or recording if you can.

## Parameter reference

Names as your host shows them. 148 parameters.

| Parameter | Range | Default |
| --- | --- | --- |
| Mix | 0 to 100% | 30% |
| Output | -24 to +12 dB | 0 dB |
| Pre-delay | 0 to 250 ms | 18 ms (each space sets its own) |
| Size | 50 to 150% | 100% |
| Brightness | -12 to +12 dB | 0 dB |
| Early/Late | 0 to 100% | 55% |
| Distance | 0 to 100% | 40% |
| Freeze | Off, On | Off |
| Pre-delay sync | Off, On | Off |
| Crossover | 100 to 1000 Hz | 320 Hz |
| Wet low cut | 20 to 1000 Hz | 80 Hz |
| Wet high cut | 1000 to 20000 Hz | 14000 Hz |
| Width | 0 to 200% | 100% |
| Ducking | 0 to 100% | 0% |
| Mono below | 0 to 500 Hz | 0 Hz (off) |
| Decay 63 Hz, Decay 125 Hz, Decay 250 Hz, Decay 500 Hz, Decay 1 kHz, Decay 2 kHz, Decay 4 kHz, Decay 8 kHz | 0.1 to 20 s | The space's measured decay |
| Living tail | 0 to 100% | 0% |
| Movement | 0 to 100% | 20% |
| Movement rate | 0.05 to 5 Hz | 0.7 Hz |
| Reverse | Off, On | Off |
| Gate | 0 to 2000 ms (0 is off) | 0 ms |
| Attack | 0 to 500 ms (0 is off) | 0 ms |
| Direct level | -60 to +6 dB (-60 is off) | 0 dB |
| Direct delay | 0 to 50 ms | 0 ms |
| Direct colour | -12 to +12 dB | 0 dB |
| Cross-feed | 0 to 100% | 100% |
| Low CPU | Off, On (not automatable) | Off |
| Level match | Off, On | Off |
| Cloud size | 0 to 100% | 100% |
| Listener position | 50% left to 50% right | Centre |
| Source position | 50% left to 50% right | Centre |
| Scene | Off, Scene 1 to Scene 32 | Off |
| EQ low frequency, EQ low gain, EQ low Q | 20 to 20000 Hz; -18 to +18 dB; 0.1 to 10 | 100 Hz; 0 dB; 0.71 |
| EQ 2 frequency, EQ 2 gain, EQ 2 Q | as EQ low | 250 Hz; 0 dB; 0.9 |
| EQ 3 frequency, EQ 3 gain, EQ 3 Q | as EQ low | 700 Hz; 0 dB; 0.9 |
| EQ 4 frequency, EQ 4 gain, EQ 4 Q | as EQ low | 2000 Hz; 0 dB; 0.9 |
| EQ 5 frequency, EQ 5 gain, EQ 5 Q | as EQ low | 5000 Hz; 0 dB; 0.9 |
| EQ high frequency, EQ high gain, EQ high Q | as EQ low | 10000 Hz; 0 dB; 0.71 |
| EQ 7 to EQ 12 frequency, gain and Q | as EQ low | 150 Hz, 400 Hz, 1200 Hz, 3000 Hz, 7000 Hz, 14000 Hz; 0 dB; 0.9 |
| EQ low shape, EQ 2 shape ... EQ 12 shape | Low shelf, Bell, High shelf | Low shelf; Bell for EQ 2 to EQ 5 and EQ 7 to EQ 12; High shelf for EQ high |
| EQ low on, EQ 2 on ... EQ 12 on | Off, On | On for EQ low to EQ high; Off for EQ 7 to EQ 12 |
| Decay linked | Off, On | On |
| Right decay 63 Hz, Right decay 125 Hz, Right decay 250 Hz, Right decay 500 Hz, Right decay 1 kHz, Right decay 2 kHz, Right decay 4 kHz, Right decay 8 kHz | 0.1 to 20 s | The space's measured decay (heard only while Decay linked is off) |
| Bypass | Off, On (your host's bypass switch) | Off |
| Pre-delay note | Nearest 1/64, then 1/64 to 1/2 (as listed under Pre-delay in time with the song) | Nearest 1/64 (how sync played before note values) |
| Diffusion | 0 to 100% (heard only while an algorithm plays) | 70% |
| Density | 0 to 100% (heard only while an algorithm plays) | 50% |
| Close/Far | 100% close to 100% far (heard only with mics placed in groups) | 0% (centre) |
| Mic group 1 to 4 level | -60 to +12 dB (heard only with mics in that group) | 0 dB |
| Mic group 1 to 4 mute | Off, On | Off |
| Mic group 1 to 4 across | -25 to +25 m (positive to the right; heard only with mics in that group) | 0 m |
| Mic group 1 to 4 along | -50 to +50 m (positive away from the stage; heard only with mics in that group) | 0 m |
| Mic group 1 to 4 turn | -180 to +180 degrees (positive turns right; heard only with mics in that group) | 0 degrees |
| Shimmer | 0 to 100% (0 is off) | 0% |
| Ducking from sidechain | On, Off | Off |
| Ducking return | 50 to 2000 ms | 250 ms |
| De-ess | 0 to 100% (0 is off) | 0% |
| Drive | 0 to 100% (0 is off) | 0% |
| Echo | 0 to 100% (0 is off) | 0% |
| Echo time | 30 to 2000 ms | 375 ms |
| Echo note | In ms (the Echo time set), then 1/64 to 1/2 with triplets and dotted notes, as for Pre-delay note | 1/8D |
| Gate note | In ms (the Gate set), then 1/64 to 1/2 with triplets and dotted notes, as for Pre-delay note | In ms |
| Ducking focus | 0 to 100% (0 ducks the whole reverb) | 0% |
| Shimmer interval | Octave down, Fourth up, Fifth up, Octave up, Octave and fifth up, Two octaves up | Octave up |
| Morph | 0 to 100% (0 is the chosen space alone; heard only with a morph space chosen) | 0% |
| Morph the tail only | Off, On (on, the chosen space keeps its early reflections) | Off |
| Through | Off, Telephone, Mobile phone, Intercom, Walkie-talkie, Pocket radio, Valve radio, Old television, Laptop, Headphones, Answering machine, Gramophone, Car radio, Jukebox, Guitar amplifier, Megaphone, Station loudspeaker, Cabin loudspeaker, Old cinema, Closed door, Window, Wall, Floor above, Parked car, Under water | Off |
| Through amount | 0 to 100% (0 is off; heard only with something chosen in Through) | 100% |

On the graph and in the Wet EQ window the bands are Band 1 to Band 12: EQ low is Band 1 and EQ high is Band 6. A band that is off is flat whatever its gain; a shelf's Q is heard once it is made a bell. Solo is not a parameter.
