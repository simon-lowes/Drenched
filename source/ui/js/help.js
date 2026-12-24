/* Drenched help catalogue: one sentence for every control, read by the help tag beside the
   control, the strip along the bottom and each control's aria-describedby (app.js). Plain
   data, no code, so tests/ui/help.test.mjs can read it in Node without a browser.

   Keys are parameter ids (P in engine.js) or act:<data-act> for a button. An entry holds
     tip   one sentence of 75 characters or fewer, third person, no control name: it sits
           beside the name in the tag and in the strip
     on    the sentence instead while the control's aria-pressed is true (what turning it
           off does)
     v     sentences by data-v for a button that stands for one of several values
     more  what the strip adds after the tip (not shown in the tag)
     n     the name, for buttons (parameters are named by P)
   Keep it ASCII (\u escapes for anything else), one sentence, no brand names. */
'use strict';
var HELP={
 mix:{tip:'Sets how much reverb you hear against the dry sound, from none to all.',more:'Lock it to keep it when you change space.'},
 decay:{tip:'Scales the whole tail longer or shorter; drag the graph for one band.'},
 pre:{tip:'Delays the first reflection so the dry sound stays clear of the room.'},
 preSync:{tip:'Locks the gap to your host tempo as a straight, dotted or triplet note.',on:'Returns the gap to milliseconds; it follows your host tempo for now.'},
 preNote:{tip:'Picks the note the gap lasts at your host tempo: plain, dotted or triplet.',more:'The note button beside it goes back to milliseconds.'},
 size:{tip:'Stretches or shrinks the room, moving its reflections further apart.'},
 bright:{tip:'Tilts the reverb darker or brighter without touching the dry sound.'},
 el:{tip:'Balances the first reflections against the tail that follows them.'},
 dist:{tip:'Moves the listener away from the source and deeper into the room.'},
 output:{tip:'Trims the level leaving the plugin, after dry and wet are mixed.'},
 rev:{tip:'Plays the room backwards, so it swells up into each sound you play.',on:'Plays the room forwards again, ringing on after each sound.'},
 gateNote:{tip:'Picks the note the room lasts before it is cut, at your host tempo.',more:'With Reverse on, it is how long the swell takes.'},
 gate:{tip:'Cuts the room off after the time you set, like a gated drum room.',more:'The living tail rests while it is on.'},
 attack:{tip:'Fades the room in so that it blooms behind the sound, not with it.'},
 dLvl:{tip:'Sets how loud the sound is that reaches the listener before any echo.',more:'Off leaves only the room.'},
 dDel:{tip:'Moves the direct sound later than the room, for timing or distance.'},
 dCol:{tip:'Tilts the direct sound darker or brighter, leaving the room as it is.'},
 xover:{tip:'Sets the frequency below which a frozen room carries on fading away.',more:'So the bass never builds up while Freeze is on.'},
 locut:{tip:'Removes low end from the reverb only, keeping rumble out of the mix.'},
 hicut:{tip:'Removes top end from the reverb only, for a darker and softer tail.'},
 width:{tip:'Narrows the reverb toward mono or widens it past the stereo image.'},
 lx:{tip:'Moves the listener across the room, from the left wall to the right.',more:'On the room map you can drag it.'},
 sx:{tip:'Moves the sound across the stage, from the left wall to the right.',more:'On the room map you can drag it.'},
 cloud:{tip:'Gathers the reverb around wherever each sound is panned in surround.',more:'At 100 it fills the room; lower keeps a voice panned left rear reverberating there.'},
 xfeed:{tip:'Sends each side of the input into the opposite side of the room too.',more:'At 0 the left and right get separate reverbs.'},
 duckRet:{tip:'Sets how slowly the tail comes back once ducking lets go of it.'},
 deEss:{tip:'Softens sharp s sounds and cymbals before they reach the reverb.',more:'The dry sound keeps them; only what the room rings with is smoother.'},
 duckFoc:{tip:'Keeps ducking to the pitches of the sound it is making room for.',more:'At 0 the whole tail drops; at 100 only the part that would cover a voice does.'},
 lvl:{tip:'Plays every space about equally loud, so you can compare them fairly.',more:'Off, each plays at the level it always had.'},
 duckSc:{tip:'Makes the tail drop when another track, sent to the sidechain, plays.'},
 duck:{tip:'Turns the tail down while the dry signal plays, then lets it return.',more:'It can follow a sidechain instead, where the host routes one in.'},
 mono:{tip:'Sums the reverb to mono below this frequency to keep the bass centred.'},
 diff:{tip:'Sets how quickly the first echoes smear into a smooth wash.',more:'Only algorithms have it.'},
 dens:{tip:'Sets how closely the echoes follow one another, grainy to smooth.',more:'Only algorithms have it.'},
 living:{tip:'Blends in a tail that keeps moving and never repeats the same way.',more:'It is fitted to the same room.'},
 move:{tip:'Lets the living tail drift slowly, like air moving through the room.',more:'Turn up Living tail to hear it.'},
 moveRate:{tip:'Sets how fast the living tail drifts, from a slow swell to a flutter.'},
 shim:{tip:'Feeds the tail back a pitch higher each time round, so it glows upward.',more:'Heard in the algorithms, and in a room with Living tail turned up. The button beside it picks the interval.'},
 shimInt:{tip:'Picks how far shimmer climbs or falls, from an octave down to two up.'},
 morph:{tip:'Moves the reverberation from this space to a second one you choose.',more:'The button beside it names the morph space and opens Spaces, where the two-circle button beside a space picks it.'},
 cpu:{tip:'Plays everything 21 ms late to run the reverb on a third of the power.',on:'Returns to full power with no added delay, as you need to play live.',more:'Your DAW makes up the delay, so it stays in time; leave it off when you play live through the reverb.'},
 cf:{tip:'Leans the mix towards close groups or far ones by turning the other down.',more:'Groups in Main mix are not changed.'},
 g1l:{tip:'Sets how loud the mics playing through group 1 are, after the room.'},
 g2l:{tip:'Sets how loud the mics playing through group 2 are, after the room.'},
 g3l:{tip:'Sets how loud the mics playing through group 3 are, after the room.'},
 g4l:{tip:'Sets how loud the mics playing through group 4 are, after the room.'},
 g1m:{tip:'Silences the mics playing through group 1, keeping them in the room.',on:'Lets the mics playing through group 1 be heard again.'},
 g2m:{tip:'Silences the mics playing through group 2, keeping them in the room.',on:'Lets the mics playing through group 2 be heard again.'},
 g3m:{tip:'Silences the mics playing through group 3, keeping them in the room.',on:'Lets the mics playing through group 3 be heard again.'},
 g4m:{tip:'Silences the mics playing through group 4, keeping them in the room.',on:'Lets the mics playing through group 4 be heard again.'},
 g1x:{tip:'Moves the mics of group 1 sideways in the room, all of them together.'},
 g2x:{tip:'Moves the mics of group 2 sideways in the room, all of them together.'},
 g3x:{tip:'Moves the mics of group 3 sideways in the room, all of them together.'},
 g4x:{tip:'Moves the mics of group 4 sideways in the room, all of them together.'},
 g1y:{tip:'Moves the mics of group 1 towards the stage or away from it, together.'},
 g2y:{tip:'Moves the mics of group 2 towards the stage or away from it, together.'},
 g3y:{tip:'Moves the mics of group 3 towards the stage or away from it, together.'},
 g4y:{tip:'Moves the mics of group 4 towards the stage or away from it, together.'},
 g1t:{tip:'Turns the mics of group 1 about their middle, where they point too.'},
 g2t:{tip:'Turns the mics of group 2 about their middle, where they point too.'},
 g3t:{tip:'Turns the mics of group 3 about their middle, where they point too.'},
 g4t:{tip:'Turns the mics of group 4 about their middle, where they point too.'},
 'act:bypass':{n:'Bypass',tip:'Plays only the dry sound, still in time, to compare with the reverb.',on:'Brings the reverb back; only the dry sound is playing right now.',more:'It is the host\u2019s bypass switch too, so either one turns it on and off.'},
 'act:freeze':{n:'Freeze',tip:'Holds the tail as it sounds now for as long as you leave this on.',on:'Releases the held tail so the room decays normally from here on.',more:'Below the crossover it keeps fading, so the bass never builds up.'},
 'act:match':{n:'Match a room',tip:'Listens to a recording made in a room and sets the decay to match it.'},
 'act:describe':{n:'Describe a room',tip:'Builds a space from a few words you type, or from a photograph of a room.'},
 'act:photo':{n:'Photograph',tip:'Chooses a picture of a room; Drenched works out the place and builds it.',more:'The picture is read on this computer.'},
 'act:describego':{n:'Hear it',tip:'Makes the described room the space, ready to shape like any other.'},
 'act:brwget':{n:'Download space',tip:'Downloads this space; once it arrives it joins the list and plays.'},
 'act:brwmorph':{n:'Morph to',tip:'Makes this space the one Morph moves to, or clears it if it is already.'},
 'act:gatesync':{n:'Sync gate to tempo',tip:'Makes the gate last a note at your host tempo, not milliseconds.',on:'Goes back to a gate in milliseconds, as you last had it set.'},
 'act:ducksc':{n:'Duck from the sidechain',tip:'Makes the tail drop when another track, sent to the sidechain, plays.',on:'Goes back to the tail dropping when this track itself plays.'},
 'act:shimint':{n:'Shimmer interval',tip:'Steps to the next interval shimmer climbs or falls by, up to two octaves.'},
 'act:adv':{n:'All parameters',tip:'Opens the deeper controls in place, from wet cuts to direct sound.',on:'Closes the deeper controls and brings the space back into view.'},
 'act:eq':{n:'Wet EQ',tip:'Shapes the reverb alone with up to twelve bands over its spectrum.',more:'The dry sound is not changed.'},
 'act:graph':{n:'Graph',v:{eq:'Swaps the graph for the wet EQ so you can shape the reverb\u2019s tone.',decay:'Shows how long each octave band rings, as measured in the room.'}},
 'act:eqadd':{n:'Add band',tip:'Adds a new bell to the graph at 1 kHz; double-click an empty spot too.'},
 'act:eqshape':{n:'Shape',tip:'Makes this band a low shelf, a bell or a high shelf on the wet EQ.'},
 'act:eqsolo':{n:'Solo',tip:'Plays this band\u2019s part of the reverb alone, with the dry sound muted.',on:'Lets the dry sound and the other bands play again; Solo is never saved.'},
 'act:eqremove':{n:'Remove',tip:'Takes this band off the graph and returns its gain to 0 dB.'},
 'act:wf':{n:'Waterfall',tip:'Draws the response you are hearing as it decays across frequency.'},
 'act:mics':{n:'Mics',tip:'Places your own mics in the room and shows where they stand on a plan.',more:'They play in modelled rooms.'},
 'act:browse':{n:'Spaces',tip:'Opens every space: recorded rooms, modelled rooms and your own files.'},
 'act:prev':{n:'Previous space',tip:'Loads the space before this one in the list, keeping locked values.'},
 'act:next':{n:'Next space',tip:'Loads the space after this one in the list, keeping locked values.'},
 'act:pick':{n:'Choose this space',tip:'Loads this space, keeping any value you have locked as it is.'},
 'act:mode':{n:'View',v:{studio:'Shows the space and its decay graph: the everyday layout.',stage:'Shows large numbers, every lock and a meter per channel, for post.'}},
 'act:undo':{n:'Undo',tip:'Takes back the last change made here: a control, space, mic or preset.',more:'Ctrl+Z, or Cmd+Z on a Mac, does the same.'},
 'act:redo':{n:'Redo',tip:'Makes the change again that Undo has just taken back for you.',more:'Shift+Ctrl+Z, or Shift+Cmd+Z on a Mac, does the same.'},
 'act:slot':{n:'Snapshot',v:{A:'Switches to snapshot A; the changes you make now go there.',B:'Switches to snapshot B, a copy of A at first, to compare two settings.'}},
 'act:skins':{n:'The look',tip:'Chooses one of twelve looks; every value stays where it is.'},
 'act:view':{n:'Room map',v:{plan:'Looks down on the room from above, with the source and the listener.',section:'Looks across the room from the side, to see its height and depth.'}},
 'act:dlink':{n:'Link',tip:'Joins the left and right sides again under a single decay curve.',on:'Gives the left and right sides their own decay curves to shape.'},
 'act:dside':{n:'Side',v:{L:'Edits the left decay on the graph; the right shows faintly behind it.',R:'Edits the right decay on the graph; the left shows faintly behind it.'}},
 'act:pos':{n:'Captured position',tip:'Moves you to where this recording was made; the old spot rings out.'},
 'act:posmenu':{n:'Captured positions',tip:'Lists the places and mic setups this room was recorded from.'},
 'act:report':{n:'Report a bug',tip:'Sends what went wrong to the developer, with the details it needs.',more:'Version, host, computer, audio settings, space and look.'},
 'act:loadclear':{n:'CPU warning',tip:'Clears the warning that this Drenched ran late; nothing else changes.',more:'Blocks run late when the computer cannot keep up. Low CPU needs about a third of the work.'},
 'act:licence':{n:'Licence',tip:'Activates Drenched with its licence number, or shows the trial left.'},
 'act:lock':{n:'Lock',tip:'Keeps this value when you change space instead of loading the room\u2019s.',on:'Lets the next space bring its own value here again when you change.'},
 'act:helptags':{n:'Help tags',tip:'Shows a short explanation beside each control you rest on.',on:'Hides the explanations beside the controls; the strip still has them.'}
};
/* the wet EQ's twelve bands, five controls each */
(function(){for(var i=1;i<=12;i++){
 HELP['eq'+i+'f']={tip:'Sets where band '+i+' of the wet EQ sits: a bell\u2019s centre or a shelf\u2019s turn.'};
 HELP['eq'+i+'g']={tip:'Lifts or cuts the reverb at band '+i+'; the dry sound is never changed.'};
 HELP['eq'+i+'q']={tip:'Sets how narrow band '+i+' is; higher is narrower, a shelf keeps its slope.'};
 HELP['eq'+i+'s']={tip:'Makes band '+i+' a low shelf, a bell or a high shelf on the wet EQ.'};
 HELP['eq'+i+'o']={tip:'Puts band '+i+' on the graph; off, it does nothing to the reverb.'};}})();
