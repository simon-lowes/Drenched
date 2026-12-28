/* What's new: what changed in Drenched, for the window of that name. Plain data, the most useful
   first in each part. Each entry is [number, title, what it does, window it opens, that window's name];
   the last two may be left out. The number is that of the pull request that brought it, and only goes
   up: entries above the number a person last saw are marked new. An entry stays for a few versions, then goes. */
var NEWS=[
 ['Spaces',[
  [250,'Look around a recorded room','Turn and zoom real photographs of six rooms, four of them all the way round, with the test sound beside them. The eye beside the arrows opens it, and Spaces marks those rooms with 360\u00b0.','look','Look around'],
  [247,'More recorded spaces','Churches, halls, studios, stairwells, a historic dockyard and the House of Commons, listed under the others as free downloads. Later ones turn up there by themselves.','browse','Spaces'],
  [249,'Vehicles','A button of their own in Spaces: the inside of a closed car, with the sound outside on any of four sides, to download beside the mess rooms of a submarine and a destroyer.','browse','Spaces'],
  [249,'Describe a bus, a plane or a van','Describe a room now builds the insides of 13 kinds of vehicle, each at its own size.','describe','Describe a room'],
  [244,'Hear a space without your DAW playing','The play buttons in Spaces, Presets and Your own IRs send a dry recording through the reverb while the DAW is stopped. Choose drums, voice, speech and more.','browse','Spaces'],
  [239,'Words that find a space','Click words such as Dark or Stone in Spaces to narrow the list, order it by decay time or volume, and look again at Favourites and Recent.','browse','Spaces'],
  [254,'A picture for each of twelve more rooms','The House of Commons, three rooms in Oxford and eight in Rochester have an illustration of their own, made from a description of each, instead of one shown for any hall or studio.','browse','Spaces'],
  [207,'Level match','Spaces differ in how loud they play. This button in Spaces brings them close together, so louder no longer sounds better.','browse','Spaces'],
  [242,'More places for your mics','Many recorded spaces have extra measured spots. Choose one in Mics and it downloads.','mics','Mics']]],
 ['Sound',[
  [256,'Through a radio or a closed door','Through plays the sound through one of 24 things before the space hears it: a telephone, a kitchen radio, a megaphone, the wall next door. Each has its picture, and a slider for how much.','thru','Through'],
  [243,'Morph the tail alone','In All parameters, Tail beside Morph keeps this space\u2019s early reflections and moves only the long part after them to the other space.'],
  [236,'Recordings die away naturally','A recorded reverb now fades to nothing instead of stopping at its own hiss. Projects you have saved keep the end they had.'],
  [220,'Echo, Drive and De-ess','In All parameters, for the sound on its way into the reverb: repeats in time with the song, warmth to grit, and softer esses. The dry sound stays as it is.'],
  [209,'Ducking that follows another track','Send a voice to the sidechain and the reverb makes way for it. Ducking focus lowers only the pitches that get in its way, and Ducking return sets how slowly the reverb comes back.'],
  [223,'Tame ringing','Finds up to four notes a room rings on, and sets a narrow cut at each, in Wet EQ.','eq','Wet EQ'],
  [216,'Decay and Gate in time with the song','In All parameters, the note button beside Decay makes the tail last a whole number of beats. The one beside Gate holds a note, and follows the tempo.'],
  [215,'Reverb only','The headphones button beside Mix lets you hear the reverb by itself. A bounce always plays your mix.']]],
 ['Your own recordings',[
  [246,'Capture a space with a recorder or phone','Save the sweep, play it in the room, record it with anything, then load the recording. One file for each microphone works too.','capture','Capture a space'],
  [234,'A window for your own impulse responses','Browse a folder with how long each file rings, star the ones you use, and give each a picture.','irs','Your own IRs'],
  [229,'Surround and split files','A response split over several files loads as one, and a surround recording of a source on each side plays as true surround.','irs','Your own IRs'],
  [206,'Save the reverb you hear','Writes it as an impulse response file for a sampler or another reverb.','irs','Your own IRs']]],
 ['Working in Drenched',[
  [222,'Presets','Save your own, start from the ready-made ones, or have every new Drenched open with one you choose.','presets','Presets'],
  [203,'Undo and Redo','Beside A and B: up to 100 steps back through what you change in this window.'],
  [241,'Waterfall in its own window','Keep it open beside your DAW while you work.','wf','Waterfall'],
  [228,'Mute and Solo for each speaker','In Reverb speakers, to check what each one gets.','speakers','Reverb speakers'],
  [251,'Folders in your DAW\u2019s parameter list','DAWs that group a plugin\u2019s parameters show Drenched\u2019s in folders, such as Decay and Mic groups. In Bitwig Studio, a controller\u2019s eight knobs have pages ready made.'],
  [253,'A quicker window on a Mac','Knobs and graphs follow your hand without the whole window being drawn again. You notice it most in Catalogue, Field and Vitrine. The meters\u2019 peak marks are easier to see too, on every system.'],
  [255,'A window that fits a small screen','On a laptop, or any screen too small for its usual size, Drenched now opens only as large as there is room for, so the corner that resizes it is always in reach. A session keeps the size you chose.'],
  [257,'The app has a window of its own','Drenched also comes as an app that needs no DAW. A strip along the bottom of its window now has your input, a test sound, sessions to save and open, and the output. Audio settings opens in your look too.'],
  [258,'A tempo without a DAW','Notes for the echo, the gate and the pre-delay now work in the app too. Type its tempo in the strip along the bottom of the window, or tap it on the beat, also with the T key. Each session keeps its own.'],
  [255,'Your microphone, only when you want it','The app that needs no DAW now opens your audio input only while you have it switched on. On a Mac its window no longer waits for the question about the microphone, and Bluetooth headphones keep their full sound.'],
  [238,'At home in more DAWs','The space bar and other keys you don\u2019t use here reach your DAW again, the corner drags to resize, and exports keep their first moments.']]]];
var NEWS_LATEST=NEWS.reduce(function(m,g){return g[1].reduce(function(n,x){return Math.max(n,x[0]);},m);},0);
/* how many entries came after the one numbered `seen` */
function newsAfter(seen){return NEWS.reduce(function(m,g){return m+g[1].filter(function(x){return x[0]>seen;}).length;},0);}
