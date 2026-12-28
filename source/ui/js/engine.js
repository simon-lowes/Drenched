/* Drenched interface engine: the shared model, the drawing helpers and the twelve
   compositions. Generated from the design reference by design/v4 gen.py; the plugin bridge
   and the interaction layer live in app.js. Plain script, no module system, so it runs in
   every web view JUCE supports. */
'use strict';
var FREQ=['63','125','250','500','1k','2k','4k','8k'];
/* The third-octave bands of the waterfall and the live spectrum (the engine's analysisBands),
   and which of them carry a label. */
var BANDS31=[20,25,31.5,40,50,63,80,100,125,160,200,250,315,400,500,630,800,1000,1250,1600,2000,2500,3150,4000,5000,6300,8000,10000,12500,16000,20000];
var WF_LAB=[[5,'63'],[8,'125'],[11,'250'],[14,'500'],[17,'1k'],[20,'2k'],[23,'4k'],[26,'8k'],[29,'16k Hz']];
/* The spaces. Recorded ones come from the plugin's bundled library (library/library.json),
   listed first; the modelled ones are synthesised from their size and decay, and keep the
   ids the engine knows them by (source/engine/include/drenched/Spaces.h). Sessions save the
   id, so the list can grow without breaking them. */
var MODELLED=[
 {id:'modelled-hall',name:'Grand Hall',no:'Modelled',kind:'hall',img:'hall',place:'Concert hall, from the balcony',W:28,D:42,H:16,mat:'Oak and plaster',bands:[2.9,2.8,2.6,2.4,2.3,2.0,1.6,1.1],pre:18,rec:'Modelled from the room\u2019s size and decay',date:'synthesised'},
 {id:'modelled-chapel',name:'Stone Chapel',no:'Modelled',kind:'chapel',img:'chapel',place:'Nave, mid aisle',W:13,D:36,H:17,mat:'Limestone',bands:[3.9,4.1,3.9,3.6,3.4,3.0,2.3,1.5],pre:24,rec:'Modelled from the room\u2019s size and decay',date:'synthesised'},
 {id:'modelled-garage',name:'Car Park Level 2',no:'Modelled',kind:'garage',img:'garage',place:'Underground deck',W:44,D:58,H:3.2,mat:'Bare concrete',bands:[1.5,1.8,2.0,1.9,1.8,1.6,1.3,0.9],pre:9,rec:'Modelled from the room\u2019s size and decay',date:'synthesised'},
 {id:'modelled-room',name:'Live Room B',no:'Modelled',kind:'room',img:'room',place:'Studio live room',W:9,D:12,H:4.2,mat:'Timber and diffusers',bands:[0.72,0.66,0.6,0.55,0.52,0.5,0.45,0.38],pre:4,rec:'Modelled from the room\u2019s size and decay',date:'synthesised'}
];
/* The algorithms: reverbs drawn rather than places. Their early reflections come from a small
   shoebox and their whole late field from the living tail's network, shaped by diffusion and
   density, which choosing one sets. Same ids as the engine (Spaces.h, algorithmSpaces). Each
   shows a drawn type plate in the photograph's place, never an invented photograph. */
var ALGORITHMS=[
 {id:'algorithm-hall',name:'Hall',no:'Algorithm',kind:'hall',img:'alg-hall',place:'A wide, smooth hall that blooms slowly',W:30,D:40,H:18,mat:'Drawn, not a place',bands:[2.8,2.7,2.5,2.3,2.1,1.8,1.4,1.0],pre:22,rec:'Early reflections and a living tail',date:'synthesised',algorithm:true,diff:70,dens:55},
 {id:'algorithm-room',name:'Room',no:'Algorithm',kind:'room',img:'alg-room',place:'A tight room, close walls, quick reflections',W:8,D:10,H:3.5,mat:'Drawn, not a place',bands:[0.85,0.8,0.72,0.66,0.6,0.55,0.48,0.4],pre:5,rec:'Early reflections and a living tail',date:'synthesised',algorithm:true,diff:55,dens:50},
 {id:'algorithm-chamber',name:'Chamber',no:'Algorithm',kind:'room',img:'alg-chamber',place:'A hard, bright echo chamber',W:6,D:9,H:5,mat:'Drawn, not a place',bands:[1.6,1.6,1.5,1.4,1.3,1.15,0.95,0.75],pre:10,rec:'Early reflections and a living tail',date:'synthesised',algorithm:true,diff:80,dens:65},
 {id:'algorithm-plate',name:'Plate',no:'Algorithm',kind:'room',img:'alg-plate',place:'A hung metal sheet: dense from the first moment',W:2,D:1.5,H:0.6,mat:'Drawn, not a place',bands:[1.8,2.0,2.2,2.3,2.3,2.2,2.0,1.7],pre:0,rec:'Dense early wash and a living tail',date:'synthesised',algorithm:true,diff:90,dens:90},
 {id:'algorithm-ambience',name:'Ambience',no:'Algorithm',kind:'room',img:'alg-ambience',place:'A short wash of early reflections, little tail',W:5,D:6,H:3,mat:'Drawn, not a place',bands:[0.5,0.48,0.45,0.42,0.4,0.37,0.33,0.28],pre:2,rec:'Early reflections and a short tail',date:'synthesised',algorithm:true,diff:60,dens:45}
];
var LIBRARY=[],SPACES=MODELLED.concat(ALGORITHMS),USER=SPACES.length,DESCRIBED=-1,userRec=null,roomRec=null;
/* The kinds a space can be. They pick the plan and section drawing, the pixel room, the
   Material palette and the photograph: garage is any bare concrete or industrial space,
   outdoor is open to the sky, underground is a tunnel, mine, cave, kiln or buried hall,
   vehicle is the inside of anything that travels: a car, a carriage, an aircraft, a ship.
   Only halls and churches have a stage (stageDepth). An unknown kind draws as a hall. */
var KINDS={hall:1,chapel:1,garage:1,room:1,outdoor:1,underground:1,vehicle:1};
/* A space's picture classes: its kind's picture (ph-), and over it the picture of that
   very room when the library gives one (pp-, from library.json's pic). The pixel-room
   look keeps drawing the kind, since its rules are more specific. */
function phc(x){return 'ph-'+x.img+(x.pic?' pp-'+x.pic:'');}
function picOf(x){return /^[a-z0-9-]+$/.test(x.pic||'')?x.pic:'';}
function setLibrary(list){LIBRARY=(list||[]).filter(function(x){return x&&x.id&&x.name;}).map(function(x){var k=KINDS[x.kind]?x.kind:'hall';
  return {id:String(x.id),name:String(x.name),no:String(x.no||'Recorded'),kind:k,img:KINDS[x.img]?x.img:k,pic:picOf(x),place:String(x.place||''),W:+x.W||14,D:+x.D||20,H:+x.H||8,
   mat:String(x.mat||''),bands:(x.bands||[2,2,2,2,2,2,2,2]).map(function(b){return clamp(+b||1,0.1,20);}),pre:+x.pre||0,rec:String(x.rec||''),date:String(x.date||''),
   credit:String(x.credit||''),licence:String(x.licence||''),source:String(x.source||''),changes:String(x.changes||''),words:String(x.words||''),recorded:true,spatial:!!x.spatial,
   room:x.room?String(x.room):'',position:x.position?String(x.position):'',mics:x.mics?String(x.mics):'',atM:isFinite(+x.atM)&&x.atM!=null?+x.atM:null};});
 composeSpaces();}
/* The list in order: the recorded spaces, the modelled ones, the algorithms, a described room if there is
   one (DESCRIBED is its index, else -1), and a loaded impulse response last (USER is its
   index; SPACES.length>USER says there is one). */
function composeSpaces(){SPACES.length=0;LIBRARY.concat(MODELLED,ALGORITHMS).forEach(function(x){SPACES.push(x);});DESCRIBED=roomRec?SPACES.length:-1;if(roomRec)SPACES.push(roomRec);USER=SPACES.length;if(userRec)SPACES.push(userRec);}
/* Up to four spaces for a row of swatches: the chosen one and those after it, wrapping. */
function swatchWindow(s){var n=Math.min(4,SPACES.length),out=[];for(var j=0;j<n;j++)out.push((s.sp+j)%SPACES.length);return out;}
function spaceIndex(id){for(var i=0;i<SPACES.length;i++)if(SPACES[i].id===id)return i;return -1;}
/* A loaded impulse response joins the end of the list, described by the plugin: its
   measured decay and the room size its echo density implies. A missing file keeps its slot
   so the session still says what it used, and Spaces offers to find it. */
/* Its picture, if there is one beside it: the plugin finds it, darkens it like Drenched's own
   and gives its address (PageMessages::noticePicture), which .pp-own draws. */
function ownPic(p){var u=String(p&&p.src||'');return /^\/own-picture\/[0-9a-f]+\.jpg$|^data:image\/[a-z]+;base64,[A-Za-z0-9+\/=]+$/.test(u)?u:'';}
function setUserSpace(ir){userRec=null;if(ir){var miss=!!ir.missing,pic=miss?'':ownPic(ir.picture);if(pic)document.documentElement.style.setProperty('--own-pic','url("'+pic+'")');
 userRec={id:'user',name:String(ir.name||'Your impulse response'),no:'Your IR',kind:'user',img:'user',pic:pic?'own':'',picName:pic?String(ir.picture.name||'A picture'):'',picOwn:!!pic&&!!ir.picture.own,file:miss?'':String(ir.id||''),place:miss?'File not found':'Your own impulse response',
  W:+ir.W||10,D:+ir.D||14,H:+ir.H||5.5,mat:'Measured from the file',bands:(ir.bands||[1,1,1,1,1,1,1,1]).map(function(b){return clamp(+b||1,0.1,20);}),pre:0,
  rec:miss?'Find it in Spaces to hear it':(ir.bformat?(ir.trueSurround?'True-stereo ':'')+'B-format':ir.layout?(ir.trueSurround?'True ':'')+String(ir.layout)+' surround':+ir.ch===4?'True-stereo':+ir.ch===2?'Stereo':'Mono')+' file, '+Math.round(+ir.rate||48000)+' Hz',date:miss?'file missing':'by you',missing:miss,spatial:!miss&&!!ir.bformat};}
 composeSpaces();}
/* A described room (Describe a room: words, or a photograph) sits between the modelled
   spaces and a loaded file, described by the plugin: the kind of room it took the words
   for, its size, its materials and the decay they give. */
function setDescribedSpace(room){roomRec=null;if(room&&room.bands&&room.bands.length===8){var k=KINDS[room.kind]?room.kind:'room',photo=room.from==='photo';
 roomRec={id:'described',name:String(room.name||'Described room'),no:'Described',kind:k,img:k,place:String(room.place||''),W:+room.W||5,D:+room.D||7,H:+room.H||2.8,
  mat:String(room.mat||''),bands:room.bands.map(function(b){return clamp(+b||1,0.1,20);}),pre:clamp(+room.pre||0,0,250),rec:photo?'From your photograph':'From your words',date:'described',
  described:true,words:String(room.words||''),from:photo?'photo':'words'};}
 composeSpaces();}
/* The twelve skins. Each is a token set plus a composition in COMPOSE; the ids match the
   CSS (.s-<id>) and the value saved in the plugin state. Order is the picker order. */
var SKINS=[
 {id:'anodised',name:'Anodised',tag:'The slab'},
 {id:'section',name:'Section',tag:'The drawing sheet'},
 {id:'catalogue',name:'Catalogue',tag:'The plate'},
 {id:'field',name:'Field',tag:'The plot is the screen'},
 {id:'vitrine',name:'Vitrine',tag:'The photograph'},
 {id:'signal',name:'Signal',tag:'The poster grid'},
 {id:'aperture',name:'Aperture',tag:'The light'},
 {id:'contact',name:'Contact',tag:'The print'},
 {id:'strata',name:'Strata',tag:'The landscape'},
 {id:'rotunda',name:'Rotunda',tag:'The round'},
 {id:'material',name:'Material',tag:'The surface'},
 {id:'folio',name:'Folio',tag:'The spread'}
];
function skinOf(id){for(var i=0;i<SKINS.length;i++)if(SKINS[i].id===id)return SKINS[i];return SKINS[6];}
var P={
 mix:{l:'Mix',min:0,max:100,st:1},
 decay:{l:'Decay',min:0.1,max:20,st:0.1,log:1},
 pre:{l:'Pre-delay',min:0,max:250,st:1},
 size:{l:'Size',min:50,max:150,st:1},
 bright:{l:'Brightness',min:-12,max:12,st:0.5},
 el:{l:'Early/Late',min:0,max:100,st:1},
 dist:{l:'Distance',min:0,max:100,st:1},
 output:{l:'Output',min:-24,max:12,st:0.1},
 preSync:{l:'Pre-delay sync',min:0,max:1,st:1},
 preNote:{l:'Pre-delay',min:1,max:15,st:1},
 rev:{l:'Reverse',min:0,max:1,st:1},
 gate:{l:'Gate',min:0,max:2000,st:1},
 attack:{l:'Attack',min:0,max:500,st:1},
 dLvl:{l:'Direct level',min:-60,max:6,st:0.1},
 dDel:{l:'Direct delay',min:0,max:50,st:0.1},
 dCol:{l:'Direct colour',min:-12,max:12,st:0.5},
 xover:{l:'Crossover',min:100,max:1000,st:1,log:1},
 locut:{l:'Wet low cut',min:20,max:1000,st:1,log:1},
 hicut:{l:'Wet high cut',min:1000,max:20000,st:10,log:1},
 width:{l:'Width',min:0,max:200,st:1},
 lx:{l:'Listener position',min:0,max:100,st:0.1},
 sx:{l:'Source position',min:0,max:100,st:0.1},
 cloud:{l:'Cloud size',min:0,max:100,st:1},
 xfeed:{l:'Cross-feed',min:0,max:100,st:1},
 duck:{l:'Ducking',min:0,max:100,st:1},
 mono:{l:'Mono below',min:0,max:500,st:1},
 living:{l:'Living tail',min:0,max:100,st:1},
 diff:{l:'Diffusion',min:0,max:100,st:1},
 dens:{l:'Density',min:0,max:100,st:1},
 move:{l:'Movement',min:0,max:100,st:1},
 moveRate:{l:'Movement rate',min:0.05,max:5,st:0.01,log:1},
 shim:{l:'Shimmer',min:0,max:100,st:1},
 shimInt:{l:'Shimmer interval',min:0,max:5,st:1},
 duckRet:{l:'Ducking return',min:50,max:2000,st:1,log:1},
 gateNote:{l:'Gate',min:1,max:15,st:1},
 drive:{l:'Drive',min:0,max:100,st:1},
 thing:{l:'Through',min:0,max:24,st:1},
 thingAmt:{l:'Through amount',min:0,max:100,st:1},
 deEss:{l:'De-ess',min:0,max:100,st:1},
 echo:{l:'Echo',min:0,max:100,st:1},
 echoT:{l:'Echo time',min:30,max:2000,st:1,log:1},
 echoNote:{l:'Echo time',min:1,max:15,st:1},
 duckFoc:{l:'Ducking focus',min:0,max:100,st:1},
 duckSc:{l:'Ducking from sidechain',min:0,max:1,st:1},
 lvl:{l:'Level match',min:0,max:1,st:1},
 morph:{l:'Morph',min:0,max:100,st:1},
 morphTail:{l:'Morph the tail only',min:0,max:1,st:1},
 cpu:{l:'Low CPU',min:0,max:1,st:1},
 cf:{l:'Close/Far',min:-100,max:100,st:1},
 g1l:{l:'Mic group 1 level',min:-60,max:12,st:0.1},g2l:{l:'Mic group 2 level',min:-60,max:12,st:0.1},g3l:{l:'Mic group 3 level',min:-60,max:12,st:0.1},g4l:{l:'Mic group 4 level',min:-60,max:12,st:0.1},
 g1m:{l:'Mic group 1 mute',min:0,max:1,st:1},g2m:{l:'Mic group 2 mute',min:0,max:1,st:1},g3m:{l:'Mic group 3 mute',min:0,max:1,st:1},g4m:{l:'Mic group 4 mute',min:0,max:1,st:1},
 g1x:{l:'Mic group 1 across',min:-25,max:25,st:0.01},g2x:{l:'Mic group 2 across',min:-25,max:25,st:0.01},g3x:{l:'Mic group 3 across',min:-25,max:25,st:0.01},g4x:{l:'Mic group 4 across',min:-25,max:25,st:0.01},
 g1y:{l:'Mic group 1 along',min:-50,max:50,st:0.01},g2y:{l:'Mic group 2 along',min:-50,max:50,st:0.01},g3y:{l:'Mic group 3 along',min:-50,max:50,st:0.01},g4y:{l:'Mic group 4 along',min:-50,max:50,st:0.01},
 g1t:{l:'Mic group 1 turn',min:-180,max:180,st:0.1},g2t:{l:'Mic group 2 turn',min:-180,max:180,st:0.1},g3t:{l:'Mic group 3 turn',min:-180,max:180,st:0.1},g4t:{l:'Mic group 4 turn',min:-180,max:180,st:0.1}
};
/* The wet EQ: twelve bands on the reverb alone, each a low shelf, a bell or a high shelf.
   Keys are eq<n>f, eq<n>g, eq<n>q, eq<n>s (shape: 0 low shelf, 1 bell, 2 high shelf) and
   eq<n>o (on); the plugin ids are eq<n>Freq, eq<n>Gain, eq<n>Q, eq<n>Shape, eq<n>On. The
   first six start on, as a low shelf, four bells and a high shelf; the rest wait to be added
   on the graph. A band off, or at 0 dB, does nothing, so the defaults play as the plugin did
   before the EQ. */
var EQ_N=12,EQ_DEF=[[100,0.71,0],[250,0.9,1],[700,0.9,1],[2000,0.9,1],[5000,0.9,1],[10000,0.71,2],[150,0.9,1],[400,0.9,1],[1200,0.9,1],[3000,0.9,1],[7000,0.9,1],[14000,0.9,1]];
var EQ_SHAPES=['Low shelf','Bell','High shelf'];
function eqName(i){return 'Band '+(i+1);}
function eqShape(s,i){return clamp(Math.round(s['eq'+(i+1)+'s']),0,2);}
function eqBell(s,i){return eqShape(s,i)===1;}
function eqOn(s,i){return s['eq'+(i+1)+'o']>=0.5;}
for(var eqi=0;eqi<EQ_N;eqi++){var eqn=eqi+1;
 P['eq'+eqn+'f']={l:'EQ '+eqn+' frequency',min:20,max:20000,st:1,log:1};
 P['eq'+eqn+'g']={l:'EQ '+eqn+' gain',min:-18,max:18,st:0.1};
 P['eq'+eqn+'q']={l:'EQ '+eqn+' Q',min:0.1,max:10,st:0.01,log:1};
 P['eq'+eqn+'s']={l:'EQ '+eqn+' shape',min:0,max:2,st:1};
 P['eq'+eqn+'o']={l:'EQ '+eqn+' on',min:0,max:1,st:1};}
function eqDefaults(o){for(var i=0;i<EQ_N;i++){o['eq'+(i+1)+'f']=EQ_DEF[i][0];o['eq'+(i+1)+'g']=0;o['eq'+(i+1)+'q']=EQ_DEF[i][1];o['eq'+(i+1)+'s']=EQ_DEF[i][2];o['eq'+(i+1)+'o']=i<6?1:0;}return o;}
function eqActive(s,i){return eqOn(s,i)&&Math.abs(s['eq'+(i+1)+'g'])>=0.01;}
function eqFlat(s){for(var i=0;i<EQ_N;i++)if(eqActive(s,i))return false;return true;}
function eqUsed(s){var n=0;for(var i=0;i<EQ_N;i++)if(eqActive(s,i))n++;return n;}
/* the bands on the graph, in order of frequency; and the first band waiting to be added */
function eqShown(s){var out=[];for(var i=0;i<EQ_N;i++)if(eqOn(s,i))out.push(i);return out.sort(function(a,b){return s['eq'+(a+1)+'f']-s['eq'+(b+1)+'f'];});}
function eqFree(s){for(var i=0;i<EQ_N;i++)if(!eqOn(s,i))return i;return -1;}
var DEEP=['lx','sx','output','preSync','rev','gate','attack','dLvl','dDel','dCol','xover','living','move','moveRate','shim','morph','locut','hicut','width','cloud','xfeed','duck','duckRet','duckFoc','thingAmt','deEss','drive','echo','echoT','mono','cpu'];
var TOGGLES=['preSync','rev','cpu'];
var MAIN=['decay','pre','size','bright','el','dist'];
/* Pre-delay synced to the tempo, the host's or the app's own, plays a note value: the same table as tempoSync::notes in
   source/plugin/TempoSync.h, shortest first, as [name, whole notes]. The first is how sync
   played before note values (milliseconds rounded to the nearest 64th note), which old
   sessions keep; the control itself turns through the notes. */
var PRE_NOTES=[['Nearest 1/64',0],['1/64',1/64],['1/32T',1/48],['1/32',1/32],['1/16T',1/24],['1/32D',3/64],['1/16',1/16],['1/8T',1/12],['1/16D',3/32],['1/8',1/8],['1/4T',1/6],['1/8D',3/16],['1/4',1/4],['1/2T',1/3],['1/4D',3/8],['1/2',1/2]];
var PRE_LONGEST=2000;
function preSynced(s){return s.preSync>=0.5;}
/* the control a value key drives: synced, the pre-delay control turns through note values */
function vk(s,k){return k==='pre'&&preSynced(s)?'preNote':k==='gate'&&gateSynced(s)?'gateNote':k==='echoT'&&echoSynced(s)?'echoNote':k;}
/* Gate as a note value: 0 is its own milliseconds, the rest the same notes as the pre-delay's */
function gateSynced(s){return s.gateNote>=0.5;}
/* and so is the time between echoes */
function echoSynced(s){return s.echoNote>=0.5;}
function preNoteIdx(s){return clamp(Math.round(+s.preNote||0),0,PRE_NOTES.length-1);}
function preNoteName(i,short){var n=PRE_NOTES[clamp(Math.round(i),0,PRE_NOTES.length-1)][0];return short&&i<1?'\u22481/64':n;}
/* what a synced pre-delay plays at the tempo, in ms, as the plugin works it out; null
   with no tempo, when it plays the milliseconds set */
function preSyncedMs(s){var b=+s.bpm;if(!(b>1&&b<10000))return null;var i=preNoteIdx(s);
 if(i<1){var step=60000/b/16;return clamp(Math.round(s.pre/step)*step,0,1000);}
 return Math.min(240000/b*PRE_NOTES[i][1],PRE_LONGEST);}
/* the note nearest a length in ms at a tempo, for turning sync on and for typed milliseconds */
function preNearestNote(ms,bpm){var b=bpm>1&&bpm<10000?bpm:120,best=1,bd=1e9;for(var i=1;i<PRE_NOTES.length;i++){var d=Math.abs(Math.log(Math.max(ms,1)/(240000/b*PRE_NOTES[i][1])));if(d<bd){bd=d;best=i;}}return best;}
/* a note value as typed: "1/8", "1/8 dotted", "1/8.", "1/4T", "1/16 triplet" (choiceKey in
   source/plugin/TypedValues.h reads them the same way); -1 when it names none */
function typedNote(raw){var k=String(raw).toLowerCase().replace(/[\s\u00a0]+/g,'').replace(/dotted|dot/g,'d').replace(/triplets|triplet|trip/g,'t');if(/\.$/.test(k))k=k.slice(0,-1)+'d';
 for(var i=1;i<PRE_NOTES.length;i++)if(PRE_NOTES[i][0].toLowerCase()===k)return i;return /nearest|~|\u2248/.test(k)?0:-1;}
/* the synced pre-delay's length in words, for the hint and screen readers */
function preSyncedText(s){var ms=preSyncedMs(s);return ms==null?noTempo()+'plays '+Math.round(s.pre)+' ms':Math.round(ms)+' ms at '+bpmText(s.bpm);}
function noteText(s,i){var b=+s.bpm;return b>1&&b<10000?Math.round(Math.min(240000/b*PRE_NOTES[clamp(Math.round(i),1,PRE_NOTES.length-1)][1],PRE_LONGEST))+' ms at '+bpmText(b):'';}
function echoSyncedText(s){return noteText(s,s.echoNote)||noTempo()+'is '+Math.round(s.echoT)+' ms';}
function gateSyncedText(s){return noteText(s,s.gateNote)||noTempo()+(s.gate>0?'lasts '+Math.round(s.gate)+' ms':'is off');}
function bpmText(bpm){return +(+bpm).toFixed(2)+' BPM';}
function noTempo(){return forApp('no tempo from the host, so it ','no tempo is set, so it ');}
function clamp(v,a,b){return Math.max(a,Math.min(b,v));}
function lerp(a,b,t){return a+(b-a)*t;}
function f1(n){return (Math.round(n*10)/10).toFixed(1);}
/* A thin space sets a unit off from its number ("2.3 s") without the gap of a word space. */
var TS='\u2009';
/* A space's name as the looks write it. The library's are short, but a file's can be as long as a
   folder allows, so past 64 characters its middle gives way: the end often says which take or
   microphone it is. The whole name is in the element's title, in Spaces and in Your own IRs. */
function titleOf(sp,most){var c=Array.from(sp.name),n=most||64,a=Math.round(n*0.62);return c.length>n?c.slice(0,a).join('').trim()+'\u2026'+c.slice(a+1-n).join('').trim():sp.name;}
/* The same, ready for the page: a file's name often has no spaces, so a long word may break after its
   underscores, hyphens and stops, and before a capital, rather than anywhere. */
function nameHTML(n){return n.split(' ').map(function(w){return w.length<16?esc(w):w.replace(/([_\-.+,])(?=.)|([a-z\d])(?=[A-Z])/g,'$1$2\n').split('\n').map(esc).join('<wbr>');}).join(' ');}
function esc(s){return String(s).replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;').replace(/"/g,'&quot;').replace(/'/g,'&#39;');}
var UID=0;function uid(){return 'u'+(++UID);}
/* the page resets the count before each drawing, so the same element gets the same id each time */
function resetIds(){UID=0;}
function vol(sp){var v=sp.W*sp.D*sp.H;v=v>2000?Math.round(v/100)*100:v<10?Math.round(v*10)/10:Math.round(v/10)*10;return v.toLocaleString('en-GB')+' m\u00b3';}
function decayOf(b){return (b[3]+b[4])/2;}
/* The decay curve is one for both sides while linked. Unlinked, bands is the left side's and
   rbands the right's; side says which one the graph, its points and its readouts edit, and the
   other is drawn faintly behind it. */
function curBands(s){return !s.link&&s.side==='R'?s.rbands:s.bands;}
function ghostBands(s){return s.link?null:s.side==='R'?s.bands:s.rbands;}
function sideName(s){return s.side==='R'?'Right':'Left';}
/* the aria label of a point or a typed band value, with its side while unlinked */
function bandLabel(s,i){return (s.link?'':sideName(s)+' ')+(s.link?'Decay':'decay')+' at '+FREQ[i]+'Hz';}
function newState(){var sp=SPACES[0];return eqDefaults({sp:0,bands:sp.bands.slice(),rbands:sp.bands.slice(),link:true,side:'L',mix:30,pre:sp.pre,size:100,bright:0,el:55,dist:40,lx:50,sx:50,output:0,preSync:0,preNote:0,bpm:0,tempo:0,diff:70,dens:50,cf:0,g1l:0,g2l:0,g3l:0,g4l:0,g1m:0,g2m:0,g3m:0,g4m:0,g1x:0,g2x:0,g3x:0,g4x:0,g1y:0,g2y:0,g3y:0,g4y:0,g1t:0,g2t:0,g3t:0,g4t:0,xover:320,locut:80,hicut:14000,width:100,duck:0,duckSc:0,duckRet:250,duckFoc:0,deEss:0,drive:0,thing:0,thingAmt:100,echo:0,echoT:375,echoNote:11,gateNote:0,lvl:0,sidechain:'none',mono:0,living:0,move:20,moveRate:0.7,morphTail:0,shim:0,shimInt:3,morph:0,morphId:'',rev:0,gate:0,attack:0,dLvl:0,dDel:0,dCol:0,xfeed:100,cloud:100,cpu:0,mode:'studio',slot:'A',slots:{A:null,B:null},freeze:false,bypass:false,wetOnly:false,adv:false,advGroup:'all',browse:false,view:'plan',locks:{},hint:null,note:null,peek:null,posOpen:false,fade:null,lastBand:4,skin:'aperture',skins:false,tour:null,tourList:null,helpTags:true,tag:null,tagVal:false,inL:-60,inR:-60,outL:-60,outR:-60,mh:{},clip:{},load:null,loadLog:[],loadNear:0,loadOver:0,mics:false,micSel:null,rig:{version:1,rev:0,groups:[],mics:[],arrays:[]}});}
var st=newState();
function spOf(s){return SPACES[s.sp];}
function getV(s,k){return k==='decay'?decayOf(curBands(s)):s[k];}
function natV(s,k){var sp=spOf(s);return {decay:decayOf(sp.bands),pre:sp.pre,size:100,bright:0,el:55,dist:40}[k];}
function isOver(s,k){if(k==='decay'){var sp=spOf(s);return curBands(s).some(function(b,i){return Math.abs(b-sp.bands[i])>0.004;});}var n=natV(s,k);return n!=null&&Math.abs(getV(s,k)-n)>P[k].st/2;}
/* Distance in metres. The parameter runs 0 to 100 across the room; where the recording says
   how far from the stage it was made (atM), its natural value, 40, lands there, so the readout
   and the room drawings say where the microphones stood until Distance is moved. */
function distRange(s){var sp=spOf(s),ss=s.size/100,D=sp.D*ss,lo=Math.min(1.5,D*0.15),hi=D*0.85;return {lo:lo,hi:hi,at:sp.atM!=null?clamp((stageDepth(sp)+sp.atM)*ss,lo+0.1,hi-0.1):null};}
/* atM is measured from the front of the stage, which the plan and section draw this deep, larger and
   smaller with the room, so the drawing keeps its shape at every Size. In a small room that gives no
   atM it takes about a third of the depth at most, or the listener would stand where the source is. */
function stageDepth(sp){var d=sp.kind==='hall'?6:sp.kind==='chapel'?4:0;return sp.atM!=null?d:Math.min(d,sp.D*0.35);}
function distM(s){var r=distRange(s),d=s.dist;if(r.at==null)return lerp(r.lo,r.hi,d/100);return d<=40?lerp(r.lo,r.at,d/40):lerp(r.at,r.hi,(d-40)/60);}
function distFromM(s,m){var r=distRange(s);if(r.at==null)return clamp((m-r.lo)/(r.hi-r.lo)*100,0,100);return clamp(m<=r.at?(m-r.lo)/(r.at-r.lo)*40:40+(m-r.at)/(r.hi-r.at)*60,0,100);}
/* ---- captured positions: the recordings of one room, grouped by where they were made ---- */
/* Recordings that share a room id are the same hall heard from different places, sometimes
   with different microphones at the same place. A room with one recording has nothing to
   show. Each group: {label, atM, items:[{i, mics, spot, cur}], cur}; atM is the recording's own
   where we are, and spot says it plays mics (Spot mics). */
function roomSpaces(sp){var out=[];if(!sp||!sp.room)return out;for(var i=0;i<SPACES.length;i++)if(SPACES[i].room===sp.room)out.push(i);return out;}
function positionsOf(s){var sp=spOf(s),ids=roomSpaces(sp);if(ids.length<2)return null;var groups=[],by={};
 ids.forEach(function(i){var x=SPACES[i],k=x.position||x.name,g=by[k];if(!g){g=by[k]={label:k,atM:null,items:[],cur:false};groups.push(g);}
  if(g.atM==null&&x.atM!=null)g.atM=x.atM;g.items.push({i:i,mics:x.mics||x.name,spot:atSpot(x),cur:i===s.sp});if(i===s.sp){g.cur=true;if(x.atM!=null)g.atM=x.atM;}});
 return {groups:groups,n:ids.length};}
/* the recording a position stands for: the current one if we are there, else the one made
   with the microphones in use now, else the first */
function posTarget(s,g){if(g.cur)return s.sp;var m=spOf(s).mics;for(var j=0;j<g.items.length;j++)if(g.items[j].mics===m)return g.items[j].i;return g.items[0].i;}
function posM(g){return g.atM!=null?f1(g.atM)+TS+'m':'';}
function posAria(g){return g.label+(g.atM!=null?', '+f1(g.atM)+' m from the stage':'');}
/* One compact control for the room's recordings: where this one was made and with which
   microphones, and a menu of the others. The same markup in every look (.pc, .pc-b the
   button, .pc-menu the list, .pc-g a place, .pc-i a recording); each look styles it. */
function posCtl(s,CP,cls){var cg=null,ci=null;CP.groups.forEach(function(g){if(g.cur){cg=g;g.items.forEach(function(it){if(it.cur)ci=it;});}});
 var lab=cg?esc(cg.label):'Captured position',m=cg&&cg.atM!=null?posM(cg):'',mic=ci&&ci.mics?esc(ci.mics):'';
 var btn='<button class="pc-b" data-act="posmenu" data-fid="pc-b" aria-haspopup="menu" aria-expanded="'+!!s.posOpen+'" aria-label="'+lab+(m?', '+m:'')+(mic?', '+mic:'')+'. Recorded position: choose another of the '+CP.n+' recordings of this room" title="'+CP.n+' recordings of this room">'+
  '<i class="cp-mk"></i><b>'+lab+'</b>'+(m?'<small>'+m+'</small>':'')+(mic?'<span class="pc-mic">'+mic+'</span>':'')+ICON.down+'</button>';
 var micsOf=function(it){return esc(it.mics)+(it.spot?' \u00b7 Spot mics':'');};
 var item=function(g,it,k,head){return '<button class="pc-i'+(head?' pc-gh':'')+'" role="menuitemradio" aria-checked="'+it.cur+'" data-act="pos" data-v="'+it.i+'" data-fid="pos-'+it.i+'"'+(head?'':' aria-label="'+esc(g.label)+(g.atM!=null?', '+f1(g.atM)+' m from the stage':'')+(it.mics?', '+micsOf(it):'')+'"')+'><i class="cp-mk"></i>'+
  (head?'<b>'+esc(g.label)+'</b>'+(g.atM!=null?'<small>'+posM(g)+'</small>':''):'')+(it.mics||!head?'<span class="pc-mic">'+micsOf(it)+'</span>':'')+'</button>';};
 var menu=s.posOpen?'<div class="pc-menu" role="menu" aria-label="Recordings of this room">'+CP.groups.map(function(g,k){
  return g.items.length>1?'<div class="pc-g" aria-current="'+g.cur+'"><span class="pc-gl"><b>'+esc(g.label)+'</b>'+(g.atM!=null?'<small>'+posM(g)+'</small>':'')+'</span>'+g.items.map(function(it){return item(g,it,k,false);}).join('')+'</div>'
   :'<div class="pc-g" aria-current="'+g.cur+'">'+item(g,g.items[0],k,true)+'</div>';}).join('')+'</div>':'';
 return '<div class="cp pc '+cls+(s.posOpen?' open':'')+'" role="group" aria-label="Captured positions in this room">'+btn+menu+'</div>';}
/* where a position sits along the room, 0 at the stage edge, for the drawings; null when the
   recording does not say */
function posDepth(s,g){return (stageDepth(spOf(s))+g.atM)*s.size/100;}
function posFrac(s,g){if(g.atM==null)return null;var r=distRange(s);return clamp((posDepth(s,g)-r.lo)/(r.hi-r.lo),0,1);}
function eqp(el){var a=el/100*Math.PI/2;function d(x){return x<0.001?'\u2212\u221e':(20*Math.log10(x)).toFixed(1).replace('-','\u2212');}return {e:d(Math.cos(a)),t:d(Math.sin(a))};}
function hzText(v){return v<1000?Math.round(v)+TS+'Hz':(+(v/1000).toFixed(2))+TS+'kHz';}
function dbSigned(v){return (v>0?'+':v<0?'\u2212':'')+Math.abs(v).toFixed(1)+TS+'dB';}
function fmt(s,k,v){if(v==null){k=vk(s,k);v=getV(s,k);}
 if(/^eq\d+[fgqso]$/.test(k)){var ek=k.charAt(k.length-1);return ek==='f'?hzText(v):ek==='g'?dbSigned(v):ek==='s'?EQ_SHAPES[clamp(Math.round(v),0,2)]:ek==='o'?(v>=0.5?'On':'Off'):v.toFixed(2);}
 switch(k){
 case 'mix':return Math.round(v)+'%';case 'decay':return f1(v)+TS+'s';case 'pre':return Math.round(v)+TS+'ms';case 'preNote':case 'gateNote':case 'echoNote':return preNoteName(v,true);case 'size':return Math.round(v)+'%';
 case 'bright':return dbSigned(v);case 'el':return (100-Math.round(v))+' / '+Math.round(v);
 case 'dist':var old=s.dist;s.dist=v;var m=distM(s);s.dist=old;return f1(m)+TS+'m';
 case 'output':return dbSigned(v);case 'preSync':case 'rev':case 'cpu':return v>=0.5?'On':'Off';
 case 'xover':case 'locut':return Math.round(v)+TS+'Hz';case 'hicut':return (v/1000).toFixed(1)+TS+'kHz';
 case 'lx':case 'sx':var off=Math.round((v-50)*2);return off===0?'Centre':Math.abs(off)+'% '+(off<0?'left':'right');case 'width':case 'cloud':case 'xfeed':return Math.round(v)+'%';case 'duck':return v>0?Math.round(v)+'%':'Off';case 'mono':return v>0?Math.round(v)+TS+'Hz':'Off';
 case 'living':case 'deEss':case 'drive':case 'thingAmt':case 'echo':return v>0?Math.round(v)+'%':'Off';case 'thing':return THINGS[clamp(Math.round(v),0,THINGS.length-1)][0];case 'diff':case 'dens':case 'duckFoc':return Math.round(v)+'%';case 'move':return v>0?Math.round(v)+'%':'Still';case 'shim':return v>0?Math.round(v)+'%':'Off';case 'morph':return v>0?Math.round(v)+'%':'Off';case 'shimInt':return shimName(v);case 'duckRet':case 'echoT':return Math.round(v)+TS+'ms';case 'duckSc':return v?'Sidechain':forApp('This track','The input');case 'lvl':case 'morphTail':return v>=0.5?'On':'Off';
 case 'moveRate':return (v<1?v.toFixed(2):v.toFixed(1))+TS+'Hz';case 'gate':case 'attack':return v>0?Math.round(v)+TS+'ms':'Off';
 case 'dLvl':return v<=-60?'Off':dbSigned(v);case 'dDel':return f1(v)+TS+'ms';
 case 'dCol':return dbSigned(v);
 case 'cf':return Math.round(v)===0?'Centre':Math.abs(Math.round(v))+'% '+(v<0?'close':'far');
 case 'g1l':case 'g2l':case 'g3l':case 'g4l':return v<=-60?'Off':dbSigned(v);case 'g1m':case 'g2m':case 'g3m':case 'g4m':return v>=0.5?'Muted':'On';
 case 'g1x':case 'g2x':case 'g3x':case 'g4x':return Math.abs(v)<0.005?'0'+TS+'m':f1(Math.abs(v))+TS+'m '+(v<0?'left':'right');
 case 'g1y':case 'g2y':case 'g3y':case 'g4y':return Math.abs(v)<0.005?'0'+TS+'m':f1(Math.abs(v))+TS+'m '+(v<0?'nearer':'back');
 case 'g1t':case 'g2t':case 'g3t':case 'g4t':return Math.abs(v)<0.05?'0\u00b0':Math.round(Math.abs(v))+'\u00b0 '+(v<0?'left':'right');}}
function to01(k,v){var p=P[k];return p.log?Math.log(v/p.min)/Math.log(p.max/p.min):(v-p.min)/(p.max-p.min);}
function from01(k,n){var p=P[k];n=clamp(n,0,1);var v=p.log?p.min*Math.pow(p.max/p.min,n):p.min+n*(p.max-p.min);return Math.round(v/p.st)*p.st;}
function setParam(s,k,v){var p=P[k];v=clamp(Math.round(v/p.st)*p.st,p.min,p.max);
 if(k==='decay'){var cur=decayOf(curBands(s));if(cur>0){var fct=v/cur,sc=function(b){return clamp(b*fct,0.1,20);};s.bands=s.bands.map(sc);if(!s.link)s.rbands=s.rbands.map(sc);}}else s[k]=v;s.hint=k;s.note=null;}

/* ---- drawing helpers ---- */
function arcD(c,r,a0,a1){var p=Math.PI/180,x0=c+r*Math.cos(a0*p),y0=c+r*Math.sin(a0*p),x1=c+r*Math.cos(a1*p),y1=c+r*Math.sin(a1*p);return 'M'+x0.toFixed(1)+' '+y0.toFixed(1)+'A'+r+' '+r+' 0 '+((a1-a0)>180?1:0)+' 1 '+x1.toFixed(1)+' '+y1.toFixed(1);}
function knobSVG(v01,size,sysId){var c=size/2,r=size/2-4,a0=135,a1=135+270*clamp(v01,0,1),pa=a1*Math.PI/180,rv=sysId==='anodised'?r-5:r,s='<svg width="'+size+'" height="'+size+'" viewBox="0 0 '+size+' '+size+'" aria-hidden="true">';
 if(sysId==='anodised'){for(var i=0;i<=20;i++){var a=(135+13.5*i)*Math.PI/180,L=i%2?2:4;s+='<line class="k-tk" x1="'+(c+Math.cos(a)*(r-1)).toFixed(1)+'" y1="'+(c+Math.sin(a)*(r-1)).toFixed(1)+'" x2="'+(c+Math.cos(a)*(r-1+L)).toFixed(1)+'" y2="'+(c+Math.sin(a)*(r-1+L)).toFixed(1)+'"/>';}}
 s+='<path class="k-tr" d="'+arcD(c,rv,135,405)+'"/>';if(v01>0.004)s+='<path class="k-val" d="'+arcD(c,rv,a0,a1)+'"/>';
 s+='<circle class="k-body" cx="'+c+'" cy="'+c+'" r="'+(rv*0.72).toFixed(1)+'"/>';
 /* a machined face: a knurled rim, a domed cap and a highlight where the room light catches it */
 if(sysId==='anodised'){var rb=rv*0.72;s+='<circle class="k-knurl" cx="'+c+'" cy="'+c+'" r="'+(rb-2).toFixed(1)+'"/><circle class="k-cap" cx="'+c+'" cy="'+c+'" r="'+(rb*0.74).toFixed(1)+'"/><path class="k-spec" d="'+arcD(c,rb-0.8,195,290)+'"/>';}
 var i0=sysId==='catalogue'?0.78:sysId==='anodised'?0.3:0.32,i1=sysId==='catalogue'?0.8:0.64;
 s+='<line class="k-ptr" x1="'+(c+Math.cos(pa)*rv*i0).toFixed(1)+'" y1="'+(c+Math.sin(pa)*rv*i0).toFixed(1)+'" x2="'+(c+Math.cos(pa)*rv*i1).toFixed(1)+'" y2="'+(c+Math.sin(pa)*rv*i1).toFixed(1)+'"/>';return s+'</svg>';}
function ariaFor(s,k){k=vk(s,k);var p=P[k];return 'role="slider" tabindex="0" aria-label="'+p.l+'" aria-valuemin="'+p.min+'" aria-valuemax="'+p.max+'" aria-valuenow="'+(+clamp(getV(s,k),p.min,p.max).toFixed(2))+'" aria-valuetext="'+esc(fmt(s,k)+(k==='preNote'?', '+preSyncedText(s):k==='echoNote'?', '+echoSyncedText(s):k==='gateNote'?', '+gateSyncedText(s):''))+'"';}
/* the slider of a block that also holds the value field and a lock: a slider's children are
   presentational, so it lies over the block as a sibling of them, and the block takes the drag */
function knobHit(s,k){return '<div class="kn-hit" data-knob="'+k+'" data-fid="kn-'+k+'" '+ariaFor(s,k)+'></div>';}
function knobEl(s,k,size,sysId){return '<div class="kn" data-knob="'+k+'" data-fid="kn-'+k+'" '+ariaFor(s,k)+'>'+knobSVG(to01(vk(s,k),getV(s,vk(s,k))),size,sysId)+'</div>';}
function slideEl(s,k){var n=(clamp(to01(vk(s,k),getV(s,vk(s,k))),0,1)*100).toFixed(1);return '<div class="sl" data-knob="'+k+'" data-h="1" data-fid="kn-'+k+'" '+ariaFor(s,k)+'><div class="sl-t"></div><div class="sl-f" style="width:'+n+'%"></div><div class="sl-d" style="left:'+n+'%"></div></div>';}
function roEl(s,k,cls,bare){return '<input class="ro '+(cls||'')+'" data-type="'+k+'" data-fid="ro-'+k+'" value="'+esc(fmt(s,k))+'" aria-label="'+P[k].l+' value" spellcheck="false">'+(bare?'':k==='pre'?syncBtn(s):k==='shim'?shimBtn(s):k==='duck'?duckBtn(s):k==='gate'?gateBtn(s):k==='echoT'?echoBtn(s):k==='morph'?morphTailBtn(s)+morphBtn(s):k==='thingAmt'?thingBtn(s):'');}
/* shimmer's interval, beside its amount: each press steps to the next, as the plugin's choice lists them */
var SHIM_INTS=[['\u221212','Octave down'],['+5','Fourth up'],['+7','Fifth up'],['+12','Octave up'],['+19','Octave and fifth up'],['+24','Two octaves up']];
function shimIdx(s){return clamp(Math.round(+s.shimInt),0,SHIM_INTS.length-1);}
function shimName(i){return SHIM_INTS[clamp(Math.round(+i),0,SHIM_INTS.length-1)][1];}
/* Morph moves to a second space: one the plugin has (a recording, a modelled room or an
   algorithm), never an own file, a described room or the space itself */
function canMorphTo(s,i){var x=SPACES[i];return !!x&&i!==s.sp&&i!==USER&&i!==DESCRIBED&&!x.user;}
function morphOf(s){var i=s.morphId?spaceIndex(s.morphId):-1;return i>=0&&canMorphTo(s,i)?i:-1;}
function morphBtn(s){var i=morphOf(s),nm=i>=0?SPACES[i].name:'None';return '<button class="shi mph'+(i>=0&&s.morph>0?'':' off')+'" data-act="browse" aria-label="Morph space: '+esc(nm)+'. Opens Spaces to choose" title="Morph space: '+esc(nm)+'. Click to choose in Spaces">'+esc(nm)+'</button>';}
/* and beside it, whether Morph moves the whole room or its tail alone */
function morphTailBtn(s){var on=s.morphTail>=0.5;return '<button class="shi mpt'+(on?'':' off')+'" data-act="toggle" data-k="morphTail" aria-pressed="'+on+'" aria-label="Morph the tail only" title="'+(on?'Only the tail moves; this space keeps its early reflections. Click to move the whole room':'Click to move only the tail and keep the early reflections of this space')+'">Tail</button>';}
var MORPH_ICON='<svg width="15" height="11" viewBox="0 0 15 11" aria-hidden="true"><circle cx="5" cy="5.5" r="4.2" fill="none" stroke="currentColor" stroke-width="1.3"/><circle cx="10" cy="5.5" r="4.2" fill="none" stroke="currentColor" stroke-width="1.3"/></svg>';
// What ducking listens to: the track the reverb is on, or the sidechain the host routes in.
// Only where there is a sidechain, or a session made where there was one asks for it.
function duckBtn(s){var on=s.duckSc>0,st=s.sidechain;if(!on&&(st==null||st==='none'||s.app))return '';
 var t=s.app?'Ducking follows a sidechain, which only a plug-in has. Click to follow the input':!on?'Ducking follows this track. Click to follow the sidechain':st==='on'?'Ducking follows the sidechain. Click to follow this track':st==='off'?'Ducking follows the sidechain, which is off in your host. Click to follow this track':'Ducking follows the sidechain, which this version of the plug-in has none of. Click to follow this track';
 return '<button class="shi dsc'+(s.duck>0?'':' off')+'" data-act="ducksc" aria-pressed="'+on+'" aria-label="Duck from the sidechain" title="'+t+'">'+(on?'Side':'Track')+'</button>';}
function shimBtn(s){var i=SHIM_INTS[shimIdx(s)];return '<button class="shi'+(s.shim>0?'':' off')+'" data-act="shimint" aria-label="Shimmer interval: '+i[1]+' ('+i[0].replace('\u2212','minus ')+' semitones)" title="Shimmer interval: '+i[1]+'. Click for the next">'+i[0]+'</button>';}
/* the note button on every pre-delay control: on, the pre-delay follows the tempo as a note */
function syncBtn(s,small){var on=preSynced(s);return '<button class="psy'+(small?' in':'')+'" data-act="toggle" data-k="preSync" aria-pressed="'+on+'" aria-label="Sync pre-delay to tempo" title="'+(on?'Synced to tempo: '+esc(preSyncedText(s))+'. Click for milliseconds':forApp('Sync pre-delay to the host tempo','Sync pre-delay to the tempo'))+'">'+ICON.note+'</button>';}
/* what stands beside a control's label where its number has no room beside it */
function labBtns(s,k){return k==='mix'?lockBtn(s,'mix','Mix'):k==='pre'?syncBtn(s,true):'';}
/* and on Gate */
function echoBtn(s){var on=echoSynced(s);return '<button class="shi gsy'+(on?'':' off')+'" data-act="echosync" aria-pressed="'+on+'" aria-label="Sync echo to tempo" title="'+(on?'Synced to tempo: '+esc(echoSyncedText(s))+'. Click for milliseconds':forApp('Sync echo to the host tempo','Sync echo to the tempo'))+'">'+ICON.note+'</button>';}
/* Decay fitted to the song: a number of beats at the tempo. It sets the decay there and
   then, and does not follow the tempo after. The nearest length first; from one of them, the next
   longer, and past the longest that fits, the shortest again. Only lengths that keep every band
   within its 0.1 to 20 s fit: held at a limit, the curve would lose its shape. */
var DECAY_BEATS=[1,2,3,4,6,8,12,16,24,32,48,64];
function decayBeats(s){var b=+s.bpm;if(!(b>1&&b<10000))return 0;var v=getV(s,'decay'),all=s.bands.concat(s.link?[]:s.rbands),hi=Math.max.apply(null,all),lo=Math.min.apply(null,all),fit=DECAY_BEATS.filter(function(n){var t=60/b*n;return t<=12&&hi*t/v<=20&&lo*t/v>=0.1;});if(!fit.length)return 0;
 for(var i=0;i<fit.length;i++)if(Math.abs(v/(60/b*fit[i])-1)<0.005)return fit[(i+1)%fit.length];
 return fit.reduce(function(a,n){return Math.abs(Math.log(v*b/60/n))<Math.abs(Math.log(v*b/60/a))?n:a;});}
function setDecayBeats(s,n){var f=60/s.bpm*n/getV(s,'decay'),sc=function(b){return b*f;};s.bands=s.bands.map(sc);if(!s.link)s.rbands=s.rbands.map(sc);}
function beatsBtn(){return '<button class="shi gsy" data-act="decaybeats" aria-label="Fit decay to the song">'+ICON.note+'</button>';}
function gateBtn(s){var on=gateSynced(s);return '<button class="shi gsy'+(on?'':' off')+'" data-act="gatesync" aria-pressed="'+on+'" aria-label="Sync gate to tempo" title="'+(on?'Synced to tempo: '+esc(gateSyncedText(s))+'. Click for milliseconds':forApp('Sync gate to the host tempo','Sync gate to the tempo'))+'">'+ICON.note+'</button>';}
function ovrEl(s,k){return isOver(s,k)?'<span class="ovr" title="Changed from the captured space" aria-label="changed from captured"></span>':'';}
var ICON={undo:'<svg width="13" height="13" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M5.5 2.5 2.5 5.5l3 3"/><path d="M2.5 5.5h7a4 4 0 0 1 0 8H6"/></svg>',redo:'<svg width="13" height="13" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="m10.5 2.5 3 3-3 3"/><path d="M13.5 5.5h-7a4 4 0 0 0 0 8H10"/></svg>',note:'<svg width="11" height="13" viewBox="0 0 11 13" fill="currentColor" aria-hidden="true"><ellipse cx="3.4" cy="10.4" rx="2.9" ry="2.1" transform="rotate(-20 3.4 10.4)"/><path d="M5.5 10V1h1.2c.3 1.7 1.4 2.6 2.6 3.4.9.6 1.2 1.8.9 3-.4-1.3-1.5-2.2-3.5-2.4V10z"/></svg>',power:'<svg width="13" height="13" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round" aria-hidden="true"><path d="M8 1.8v5.6"/><path d="M4.6 3.9a5.4 5.4 0 1 0 6.8 0"/></svg>',lockOn:'<svg width="13" height="13" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.5" aria-hidden="true"><rect x="3" y="7" width="10" height="7" rx="1.5"/><path d="M5.5 7V5a2.5 2.5 0 015 0v2"/></svg>',
 phones:'<svg width="14" height="14" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.5" aria-hidden="true"><path d="M2.5 11V8a5.5 5.5 0 0111 0v3"/><rect x="2.2" y="9.5" width="2.8" height="4.3" rx="1"/><rect x="11" y="9.5" width="2.8" height="4.3" rx="1"/></svg>',
 lockOff:'<svg width="13" height="13" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.5" aria-hidden="true"><rect x="3" y="7" width="10" height="7" rx="1.5"/><path d="M5.5 7V5a2.5 2.5 0 014.9-.6"/></svg>',
 prev:'<svg width="14" height="14" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M10 3L5 8l5 5"/></svg>',
 next:'<svg width="14" height="14" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M6 3l5 5-5 5"/></svg>',
 play:'<svg width="14" height="14" viewBox="0 0 16 16" fill="currentColor" stroke="currentColor" stroke-width="1.5" stroke-linejoin="round" aria-hidden="true"><path d="M5 3.5v9L12.5 8z"/></svg>',
 stop:'<svg width="14" height="14" viewBox="0 0 16 16" fill="currentColor" stroke="currentColor" stroke-width="1.5" stroke-linejoin="round" aria-hidden="true"><path d="M4.2 4.2h7.6v7.6H4.2z"/></svg>',
 down:'<svg width="12" height="12" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M4 6l4 4 4-4"/></svg>',
 freeze:'<svg width="14" height="14" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" aria-hidden="true"><path d="M8 1.5v13M2.4 4.75l11.2 6.5M2.4 11.25l11.2-6.5"/></svg>',
 look:'<svg width="15" height="15" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M1.4 8C2.9 5.2 5.2 3.7 8 3.7S13.1 5.2 14.6 8C13.1 10.8 10.8 12.3 8 12.3S2.9 10.8 1.4 8Z"/><circle cx="8" cy="8" r="2.1"/></svg>',
 match:'<svg width="14" height="14" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" aria-hidden="true"><path d="M2 8h1.5M5 5v6M8 3v10M11 5.5v5M14 8h-.5"/></svg>',
 more:'<svg width="14" height="14" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" aria-hidden="true"><path d="M2 4h12M2 8h12M2 12h7"/></svg>',
 eq:'<svg width="14" height="14" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" aria-hidden="true"><path d="M1.5 10.5c3 0 3.5-6 6.5-6s3.5 6 6.5 6"/></svg>',
 box:'<svg width="14" height="14" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" aria-hidden="true"><rect x="3.4" y="1.6" width="9.2" height="12.8" rx="1.6"/><circle cx="8" cy="9.8" r="2.5"/><path d="M8 4.5h.01"/></svg>',
 mic:'<svg width="14" height="14" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" aria-hidden="true"><rect x="5.5" y="1.5" width="5" height="8" rx="2.5"/><path d="M3 7.5a5 5 0 0 0 10 0M8 12.5v2"/></svg>',
 wf:'<svg width="14" height="14" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M1.5 13.5c2.5 0 3-6 5-6s2.5 6 8 6"/><path d="M4 10c2 0 2.5-4.5 4-4.5S10.5 10 14 10" opacity=".6"/><path d="M6.5 6.5c1.5 0 1.8-3 3-3s1.5 3 4.5 3" opacity=".35"/></svg>'};
/* the way into the wet EQ window; the diamond shows when the EQ is doing something */
function eqMark(s){return eqFlat(s)?'':'<span class="ovr" title="The wet EQ is in use" aria-label="in use"></span>';}
function eqBtn(s,cls,label,icon){return '<button class="'+cls+'" data-act="eq" aria-haspopup="dialog" aria-expanded="'+!!s.eq+'">'+(icon?ICON.eq:'')+(label||'Wet EQ')+eqMark(s)+'</button>';}
/* the way into the waterfall window: the playing response analysed, and the live spectrum */
function micsBtn(s,cls,label,icon){return '<button class="'+cls+'" data-act="mics" aria-haspopup="dialog" aria-expanded="'+!!s.mics+'">'+(icon?ICON.mic:'')+(label||'Mics')+'</button>';}
/* the way into the Through window; the diamond shows while the sound comes through something */
function thruBtn(s,cls,label,icon){return '<button class="'+cls+'" data-act="thru" aria-haspopup="dialog" aria-expanded="'+!!s.thru+'">'+(icon?ICON.box:'')+(label||'Through')+(thingUsed(s)?'<span class="ovr" title="'+esc(THINGS[thingOf(s)][0])+'" aria-label="in use"></span>':'')+'</button>';}
function wfBtn(s,cls,label,icon){return '<button class="'+cls+'" data-act="wf" aria-haspopup="dialog" aria-expanded="'+!!s.wf+'">'+(icon?ICON.wf:'')+(label||'Waterfall')+'</button>';}
/* hear the reverb without the dry sound: beside Mix in every look, and in All parameters */
function wetBtn(s){return '<button class="lk wet" data-act="wetonly" aria-pressed="'+!!s.wetOnly+'" aria-label="Reverb only">'+ICON.phones+'</button>';}
function lockBtn(s,k,label){var on=!!s.locks[k];return (k==='mix'?wetBtn(s):'')+'<button class="lk" data-act="lock" data-k="'+k+'" aria-pressed="'+on+'" aria-label="Lock '+label+' when changing space" title="Lock '+label+'">'+(on?ICON.lockOn:ICON.lockOff)+'</button>';}
function smooth(pts){var d='M'+pts[0][0].toFixed(1)+' '+pts[0][1].toFixed(1);for(var i=0;i<pts.length-1;i++){var p0=pts[i-1]||pts[i],p1=pts[i],p2=pts[i+1],p3=pts[i+2]||p2;d+='C'+(p1[0]+(p2[0]-p0[0])/6).toFixed(1)+' '+(p1[1]+(p2[1]-p0[1])/6).toFixed(1)+' '+(p2[0]-(p3[0]-p1[0])/6).toFixed(1)+' '+(p2[1]-(p3[1]-p1[1])/6).toFixed(1)+' '+p2[0].toFixed(1)+' '+p2[1].toFixed(1);}return d;}
function niceMax(v){var c=[1,1.5,2,3,4,5,6,8,10,12,16,20];for(var i=0;i<c.length;i++)if(c[i]>=v)return c[i];return 24;}
/* the spacing of a graph's time lines: three or four quiet lines, never a ruled page */
function gridStep(ymax){return ymax<=1.5?0.5:ymax<=4?1:ymax<=8?2:ymax<=16?4:8;}
function rtAt(b,x){var i=Math.floor(x),t=x-i;if(i>=7)return b[7];if(i<0)return b[0];return lerp(b[i],b[i+1],t);}
function hash(a,b){var x=Math.sin(a*12.9898+b*78.233)*43758.5453;return x-Math.floor(x);}
var RAMP=[[0x1B,0x0C,0x41],[0xB5,0x36,0x79],[0xFB,0x9B,0x06],[0xFC,0xFF,0xA4]];
var HEAT_W=88,HEAT_H=44;
/* the heat map as pixels: a column for each slice of frequency, a row for each slice of time, clear where the sound has died away */
function heatPixels(b,ymax){var d=new Uint8ClampedArray(HEAT_W*HEAT_H*4);
 for(var c=0;c<HEAT_W;c++){var x01=(c+0.5)/HEAT_W,rt=rtAt(b,x01*7);for(var r=0;r<HEAT_H;r++){var t=(HEAT_H-r-0.5)/HEAT_H*ymax,dB=-60*t/rt+(hash(c,r)-0.5)*6-x01*4,e=1+dB/60;if(e<=0.02)continue;
  var x=clamp(e,0,1)*3,i=Math.min(2,Math.floor(x)),n=(r*HEAT_W+c)*4;for(var k=0;k<3;k++)d[n+k]=Math.round(lerp(RAMP[i][k],RAMP[i+1][k],x-i));d[n+3]=255;}}
 return d;}

/* Where the words beside a graph's upright line at x go, y their foot: right of it or left of it,
   whichever the curve doesn't cross, or else over the curve. long: how long they are; curve (x):
   how far down the curve is there; right: where the drawing ends; top: the highest they may go. */
function besideLine(x,y,long,curve,right,top){
 var sides=[x+8,x-8-long].filter(function(l){return l>=2&&l+long<=right;}).map(function(l){
  for(var i=0,hi=1e9,lo=-1e9;i<=24;i++){var c=curve(l-4+(long+8)*i/24);hi=Math.min(hi,c);lo=Math.max(lo,c);}
  return {x:l,y:hi>y+8||lo<y-15?y:hi-14>=top?hi-14:null};}),
  free=sides.filter(function(p){return p.y===y;})[0]||sides.filter(function(p){return p.y!=null;})[0];
 return free||{x:sides.length?sides[0].x:x+8,y:y};}
/* decay graph. o: {bars, heat, mist, dims, m:[L,R,T,B], noY, big, frame} */
function decaySVG(sysId,s,w,h,o){o=o||{};var sp=spOf(s),b=curBands(s),g=ghostBands(s),nat=sp.bands,bars=!!o.bars,m=o.m||[bars?14:44,16,bars?30:18,26],L=m[0],R=m[1],T=m[2],B=m[3],pw=w-L-R,ph=h-T-B;
 var ymax=niceMax(Math.max.apply(null,b.concat(nat,g||[]))*1.15);
 function X(i){return bars?L+pw*(i+0.5)/8:L+pw*i/7;}function Y(v){return T+ph*(1-v/ymax);}
 var u=uid(),out='<svg class="dg" width="'+w+'" height="'+h+'" viewBox="0 0 '+w+' '+h+'" data-decay="1" data-l="'+L+'" data-t="'+T+'" data-pw="'+pw+'" data-ph="'+ph+'" data-ymax="'+ymax+'" data-w="'+w+'" data-bars="'+(bars?1:0)+'" role="group" aria-label="'+graphLabel(s)+' Drag to edit a band, or focus a point and use the arrow keys.">';
 if(o.heat){// the squares are one small picture, painted by drawHeat (app.js) and enlarged with hard edges: a shape for each made every redraw slow
  out='<canvas class="heat" width="'+HEAT_W+'" height="'+HEAT_H+'" data-heat="'+b.map(function(x){return x.toFixed(3);}).join(' ')+' '+ymax+'" style="left:'+L+'px;top:'+T+'px;width:'+pw+'px;height:'+ph+'px" aria-hidden="true"></canvas>'+out;
  if(o.frame!==false)out+='<rect class="frm" x="'+L+'" y="'+T+'" width="'+pw+'" height="'+ph+'"/>';
  if(o.cb){out+='<defs><linearGradient id="'+u+'cb" x1="0" y1="1" x2="0" y2="0"><stop offset="0" stop-color="#1B0C41"/><stop offset=".33" stop-color="#B53679"/><stop offset=".66" stop-color="#FB9B06"/><stop offset="1" stop-color="#FCFFA4"/></linearGradient></defs><rect x="'+(w-R+14)+'" y="'+T+'" width="6" height="'+ph+'" fill="url(#'+u+'cb)"/><text x="'+(w-R+26)+'" y="'+(T+8)+'">0 dB</text><text x="'+(w-R+26)+'" y="'+(T+ph/2+4)+'">\u221230</text><text x="'+(w-R+26)+'" y="'+(T+ph)+'">\u221260</text>';}}
 if(o.mist){out+='<defs><filter id="'+u+'mf" x="-20%" y="-20%" width="140%" height="140%"><feGaussianBlur stdDeviation="16"/></filter><linearGradient id="'+u+'mg" x1="0" y1="1" x2="0" y2="0"><stop offset="0" stop-color="#8FD3C8" stop-opacity=".5"/><stop offset="1" stop-color="#8FD3C8" stop-opacity="0"/></linearGradient></defs><g filter="url(#'+u+'mf)">';for(var mm=0;mm<28;mm++){var xm=mm/27,yv=Y(rtAt(b,xm*7));out+='<rect x="'+(L+xm*pw-14).toFixed(1)+'" y="'+yv.toFixed(1)+'" width="28" height="'+(T+ph-yv+10).toFixed(1)+'" fill="url(#'+u+'mg)" opacity="'+(0.5+hash(mm,3)*0.5).toFixed(2)+'"/>';}out+='</g>';}
 var stp=gridStep(ymax);
 for(var v=0;v<=ymax+1e-6;v+=stp){var yy=Y(v).toFixed(1);out+='<line class="gr" x1="'+L+'" x2="'+(L+pw)+'" y1="'+yy+'" y2="'+yy+'"/>';if(!bars&&!o.noY)out+='<text x="'+(L-8)+'" y="'+(+yy+4)+'" text-anchor="end">'+(+v.toFixed(2))+(v===0?'':TS+'s')+'</text>';}
 var xy=o.xy!=null?o.xy:h-8;for(var i=0;i<8;i++){out+='<text x="'+X(i).toFixed(1)+'" y="'+xy+'" text-anchor="middle">'+(bars?FREQ[i].toUpperCase():FREQ[i])+(i===7&&!bars?' Hz':'')+'</text>';}
 if(bars){var bw=o.bw||pw/8-12;for(i=0;i<8;i++){var ed=Math.abs(b[i]-nat[i])>0.004,y0=Y(b[i]);if(o.track)out+='<rect class="trk" x="'+(X(i)-bw/2).toFixed(1)+'" y="'+T+'" width="'+bw.toFixed(1)+'" height="'+ph+'"/>';out+='<rect class="bar'+(ed?' ed':'')+'" data-node="'+i+'" data-fid="nd-'+i+'" x="'+(X(i)-bw/2).toFixed(1)+'" y="'+y0.toFixed(1)+'" width="'+bw.toFixed(1)+'" height="'+(T+ph-y0).toFixed(1)+'" tabindex="0" role="slider" '+nodeAria(s,i,b[i])+'/>';
   if(g){var gy=Y(g[i]);out+='<rect class="gbar" x="'+(X(i)-bw/2+0.5).toFixed(1)+'" y="'+gy.toFixed(1)+'" width="'+(bw-1).toFixed(1)+'" height="'+Math.max(0,T+ph-gy).toFixed(1)+'"/>';}
   out+='<line class="cap-t" x1="'+(X(i)-bw/2-3).toFixed(1)+'" x2="'+(X(i)+bw/2+3).toFixed(1)+'" y1="'+Y(nat[i]).toFixed(1)+'" y2="'+Y(nat[i]).toFixed(1)+'"/>';
   out+='<text class="bv" x="'+X(i).toFixed(1)+'" y="'+(Math.min(y0,Y(nat[i]))-7).toFixed(1)+'" text-anchor="middle">'+b[i].toFixed(b[i]<1?2:1)+(ed?'*':'')+'</text>';}return out+sideCap(s,L+4,12)+'</svg>';}
 /* the tail's energy, a soft fill from the curve down to the floor, in the look's accent */
 var cur=smooth(b.map(function(v,i){return [X(i),Y(v)];}));
 if(o.fill!==false&&!o.heat)out+='<defs><linearGradient id="'+u+'fl" x1="0" y1="0" x2="0" y2="1"><stop offset="0" style="stop-color:var(--ac);stop-opacity:.28"/><stop offset="1" style="stop-color:var(--ac);stop-opacity:0"/></linearGradient></defs><path class="dg-fill" d="'+cur+'L'+(L+pw).toFixed(1)+' '+Y(0).toFixed(1)+'L'+L+' '+Y(0).toFixed(1)+'Z" fill="url(#'+u+'fl)"/>';
 out+='<path class="dg-cap" d="'+smooth(nat.map(function(v,i){return [X(i),Y(v)];}))+'"/>';
 if(g){out+='<path class="dg-gho" d="'+smooth(g.map(function(v,i){return [X(i),Y(v)];}))+'"/>';for(i=0;i<8;i++)out+='<circle class="gnd" cx="'+X(i).toFixed(1)+'" cy="'+Y(g[i]).toFixed(1)+'" r="2.5"/>';}
 out+='<path class="dg-cur" d="'+cur+'"/>';
 if(o.dims){var lb=s.lastBand,dx=X(lb)+16,y1=Y(b[lb]),y2=Y(0);out+='<path class="dim" d="M'+dx+' '+y1.toFixed(1)+'V'+y2+'M'+(dx-4)+' '+(y1+4).toFixed(1)+'l8 -8M'+(dx-4)+' '+(y2+4)+'l8 -8M'+(X(lb)+5)+' '+y1.toFixed(1)+'H'+(dx+6)+'"/>';
  var words=(s.link?'':sideName(s)+', ')+b[lb].toFixed(2)+' s at '+FREQ[lb]+' Hz',at=besideLine(dx,(y1+y2)/2+4,words.length*7,function(x){return Y(rtAt(b,clamp((x-L)/pw*7,0,7)));},w,T+10);
  out+='<text class="dimt" x="'+at.x.toFixed(1)+'" y="'+at.y.toFixed(1)+'">'+words+'</text>';}
 for(i=0;i<8;i++){var e2=Math.abs(b[i]-nat[i])>0.004,cx=X(i).toFixed(1),cy=Y(b[i]).toFixed(1),cl='nd'+(e2?' ed':'')+(i===s.lastBand?' cur':''),ar=' data-node="'+i+'" data-fid="nd-'+i+'" tabindex="0" role="slider" '+nodeAria(s,i,b[i]);
  if(sysId==='section')out+='<rect class="'+cl+'"'+ar+' x="'+(cx-4.5)+'" y="'+(cy-4.5)+'" width="9" height="9"/>';else out+='<circle class="'+cl+'"'+ar+' cx="'+cx+'" cy="'+cy+'" r="'+(o.big?6:sysId==='catalogue'?4.5:5.5)+'"/>';}
 return out+sideCap(s,L+6,T+11)+'</svg>';}
/* the pieces every decay graph shares while the sides are unlinked */
function graphLabel(s){return s.link?'Decay time by frequency.':sideName(s)+' side\u2019s decay time by frequency; the '+(s.side==='R'?'left':'right')+' is drawn faintly.';}
function nodeAria(s,i,v){return 'aria-label="'+bandLabel(s,i)+'" aria-valuemin="0.1" aria-valuemax="20" aria-valuenow="'+v.toFixed(2)+'" aria-valuetext="'+v.toFixed(2)+' seconds" aria-describedby="nd-keys"';}
/* a word in the plot naming the side the solid curve and its values belong to */
function sideCap(s,x,y,anchor){return s.link?'':'<text class="sd" x="'+x+'" y="'+y+'"'+(anchor?' text-anchor="'+anchor+'"':'')+'>'+sideName(s)+'</text>';}
/* the Link control: one curve for both sides, or a side to edit with the other shown faintly */
/* which graph the main display draws: the decay by frequency, or the wet EQ to edit in place */
function graphCtl(s){var eq=s.graph==='eq';return '<span class="dsd gsw" role="group" aria-label="Graph"><button data-act="graph" data-v="decay" aria-pressed="'+!eq+'">Decay</button><button data-act="graph" data-v="eq" aria-pressed="'+eq+'">EQ'+eqMark(s)+'</button></span>';}
function gt(s,decay,eq){return s.graph==='eq'?eq:decay;}
function linkCtl(s,cls){var on=!!s.link;
 if(s.graph==='eq')return '<span class="dlk '+(cls||'')+'">'+graphCtl(s)+'</span>';
 return '<span class="dlk '+(cls||'')+'">'+graphCtl(s)+'<button class="dlb" data-act="dlink" aria-pressed="'+on+'" title="'+(on?'One decay for both sides. Click to give the left and right their own.':'The left and right decay at their own curves. Click to link them again.')+'">Link</button>'+
  (on?'':'<span class="dsd" role="group" aria-label="Side to edit"><button data-act="dside" data-v="L" aria-pressed="'+(s.side!=='R')+'">Left</button><button data-act="dside" data-v="R" aria-pressed="'+(s.side==='R')+'">Right</button></span>')+'</span>';}

/* wet EQ response: the Audio EQ Cookbook shelves (slope 1) and peaking bell, as the engine
   designs them (source/engine/include/drenched/Biquad.h), evaluated at 48 kHz */
var EQ_SR=48000,EQ_MIN=20,EQ_MAX=20000,EQ_DB=18;
function eqCoef(shape,f,g,q){var A=Math.pow(10,g/40),w=2*Math.PI*clamp(f,1,EQ_SR*0.49)/EQ_SR,c=Math.cos(w),sn=Math.sin(w),b0,b1,b2,a0,a1,a2;
 if(shape===1){var al=sn/(2*q);b0=1+al*A;b1=-2*c;b2=1-al*A;a0=1+al/A;a1=-2*c;a2=1-al/A;}
 else{var sh=2*Math.sqrt(A)*(sn/(2*Math.SQRT1_2)),lo=shape===0,p=A+1,m=A-1;
  if(lo){b0=A*(p-m*c+sh);b1=2*A*(m-p*c);b2=A*(p-m*c-sh);a0=p+m*c+sh;a1=-2*(m+p*c);a2=p+m*c-sh;}
  else{b0=A*(p+m*c+sh);b1=-2*A*(m+p*c);b2=A*(p+m*c-sh);a0=p-m*c+sh;a1=2*(m-p*c);a2=p-m*c-sh;}}
 return [b0/a0,b1/a0,b2/a0,a1/a0,a2/a0];}
function eqMagDb(c,f){var w=2*Math.PI*f/EQ_SR,c1=Math.cos(w),s1=Math.sin(w),c2=Math.cos(2*w),s2=Math.sin(2*w);
 var nr=c[0]+c[1]*c1+c[2]*c2,ni=-(c[1]*s1+c[2]*s2),dr=1+c[3]*c1+c[4]*c2,di=-(c[3]*s1+c[4]*s2);return 10*Math.log10((nr*nr+ni*ni)/(dr*dr+di*di));}
function eqBandCoef(s,i){var n=i+1;return eqCoef(eqShape(s,i),s['eq'+n+'f'],s['eq'+n+'g'],eqBell(s,i)?s['eq'+n+'q']:Math.SQRT1_2);}
/* the whole EQ's response at f, in dB; bands off or at 0 dB are skipped as the engine skips them */
function eqResponse(s,f,only){var t=0;for(var i=0;i<EQ_N;i++){if(only!=null&&i!==only)continue;if(!eqActive(s,i))continue;t+=eqMagDb(eqBandCoef(s,i),f);}return t;}
/* The EQ graph: the response curve over the live spectrum, a point per band to drag, and for
   the chosen band its shape, Solo and Remove. In a window (the Wet EQ dialog) and on the main
   display of every look (o.main); Rotunda draws it round the room (o.polar: {cx,cy,r0,r1},
   frequency as angle and gain as radius). o.m are the margins, o.big larger points. */
var EQ_POL_A0=-225,EQ_POL_SPAN=270;
function eqSVG(s,w,h,cur,o){o=o||{};var pol=o.polar,m=o.m||[36,14,14,22],L=m[0],R=m[1],T=m[2],B=m[3],pw=w-L-R,ph=h-T-B,span=Math.log(EQ_MAX/EQ_MIN),nr=o.big?11:o.main?10:9;
 function X(f){return L+pw*Math.log(f/EQ_MIN)/span;}function Y(g){return T+ph*(EQ_DB-g)/(2*EQ_DB);}
 function A(f){return (EQ_POL_A0+EQ_POL_SPAN*Math.log(f/EQ_MIN)/span)*Math.PI/180;}function RD(g){return pol.r0+(pol.r1-pol.r0)*(g+EQ_DB)/(2*EQ_DB);}
 function P2(f,g){if(!pol)return [X(f),Y(g)];var a=A(f),r=RD(clamp(g,-EQ_DB,EQ_DB));return [pol.cx+r*Math.cos(a),pol.cy+r*Math.sin(a)];}
 function cutName(x,side,words){return '<text class="cutt" x="'+(x+5*side).toFixed(1)+'" y="'+(T+ph-6)+'"'+(side<0?' text-anchor="end"':'')+'>'+words+'</text>';}
 function curve(only){var d='';for(var k=0;k<=160;k++){var f=EQ_MIN*Math.exp(span*k/160),g=clamp(eqResponse(s,f,only),-EQ_DB-1,EQ_DB+1),p=P2(f,g);d+=(k?'L':'M')+p[0].toFixed(1)+' '+p[1].toFixed(1);}return d;}
 var shown=eqShown(s),free=eqFree(s),solo=s.eqSolo,onCur=cur!=null&&eqOn(s,cur);
 var out='<svg class="eqg'+(o.main?' main':'')+(pol?' pol':'')+'" width="'+w+'" height="'+h+'" viewBox="0 0 '+w+' '+h+'" data-eqg="1" data-l="'+L+'" data-t="'+T+'" data-pw="'+pw+'" data-ph="'+ph+'" data-w="'+w+'"'+(pol?' data-polar="1" data-cx="'+pol.cx+'" data-cy="'+pol.cy+'" data-r0="'+pol.r0+'" data-r1="'+pol.r1+'"':'')+' role="group" aria-label="Wet EQ, 20 Hz to 20 kHz, plus or minus 18 dB. Drag a point sideways for frequency and up or down for gain, or focus it and use the arrow keys. Double-click an empty spot to add a band.">';
 /* the live spectrum of the reverb, behind everything, a bar per third-octave band; app.js moves the bars in place */
 out+='<g class="spec" data-spec="'+(pol?'pol':'lin')+'" aria-hidden="true">';
 for(var j=0;j<31;j++){var bf=BANDS31[j];if(pol){var ba=A(bf)*180/Math.PI,bw=(pol.r1-pol.r0)*0.04;out+='<rect data-sb="'+j+'" x="'+(-bw/2).toFixed(1)+'" y="'+(-pol.r0).toFixed(1)+'" width="'+bw.toFixed(1)+'" height="0" transform="translate('+pol.cx+' '+pol.cy+') rotate('+(ba+90).toFixed(1)+')"/>';}
  else{var bx=X(bf),ew=pw/30*0.55;out+='<rect data-sb="'+j+'" x="'+(bx-ew/2).toFixed(1)+'" y="'+(T+ph)+'" width="'+ew.toFixed(1)+'" height="0"/>';}}
 out+='</g>';
 if(pol){for(var g=-EQ_DB;g<=EQ_DB;g+=6){var rr=RD(g).toFixed(1);/* the dB scale runs down the gap at the bottom, where no frequency is */out+='<circle class="'+(g===0?'zero':'gr')+'" cx="'+pol.cx+'" cy="'+pol.cy+'" r="'+rr+'"/><text x="'+pol.cx+'" y="'+(pol.cy+(+rr)+4).toFixed(1)+'" text-anchor="middle">'+(g>0?'+':g<0?'\u2212':'')+Math.abs(g)+'</text>';}
  [20,50,100,200,500,1000,2000,5000,10000,20000].forEach(function(f){var a=A(f),p0=P2(f,-EQ_DB),p1=P2(f,EQ_DB),rl=pol.r1+16;out+='<line class="gr" x1="'+p0[0].toFixed(1)+'" y1="'+p0[1].toFixed(1)+'" x2="'+p1[0].toFixed(1)+'" y2="'+p1[1].toFixed(1)+'"/><text x="'+(pol.cx+rl*Math.cos(a)).toFixed(1)+'" y="'+(pol.cy+rl*Math.sin(a)+4).toFixed(1)+'" text-anchor="middle">'+(f>=1000?(f/1000)+'k':f)+(f===20000?' Hz':'')+'</text>';});}
 else{for(var g2=-EQ_DB;g2<=EQ_DB;g2+=6){var yy=Y(g2).toFixed(1);out+='<line class="'+(g2===0?'zero':'gr')+'" x1="'+L+'" x2="'+(L+pw)+'" y1="'+yy+'" y2="'+yy+'"/><text x="'+(L-6)+'" y="'+(+yy+4)+'" text-anchor="end">'+(g2>0?'+':g2<0?'\u2212':'')+Math.abs(g2)+'</text>';}
  /* in a narrow plot the end labels stand on their own lines and the first one says Hz, so 10k and 20k keep apart */
  var tight=pw<540;
  [20,50,100,200,500,1000,2000,5000,10000,20000].forEach(function(f){var xx=X(f).toFixed(1);if(f>20&&f<20000)out+='<line class="gr" x1="'+xx+'" x2="'+xx+'" y1="'+T+'" y2="'+(T+ph)+'"/>';
   out+='<text x="'+xx+'" y="'+(T+ph+Math.min(B-6,20))+'" text-anchor="'+(tight?'middle':f===20?'start':f===20000?'end':'middle')+'">'+(f>=1000?(f/1000)+'k':f)+(f===(tight?20:20000)?' Hz':'')+'</text>';});
  /* the wet low cut and high cut come first, so the EQ has nothing left to shape beyond them; each
     is named on the side it takes away, or inside its line where that side has no room for the words */
  if(s.locut>EQ_MIN){var xl=X(s.locut).toFixed(1);out+='<line class="cut" x1="'+xl+'" x2="'+xl+'" y1="'+T+'" y2="'+(T+ph)+'"/>'+cutName(+xl,+xl-52<L?1:-1,'Low cut');}
  if(s.hicut<EQ_MAX){var xh=X(s.hicut).toFixed(1);out+='<line class="cut" x1="'+xh+'" x2="'+xh+'" y1="'+T+'" y2="'+(T+ph)+'"/>'+cutName(+xh,+xh+56>L+pw?-1:1,'High cut');}}
 var sum=curve(null);
 if(pol){var z=curve(null);/* filled between the curve and the 0 dB ring */var ring='';for(var k=160;k>=0;k--){var pf=EQ_MIN*Math.exp(span*k/160),pz=P2(pf,0);ring+='L'+pz[0].toFixed(1)+' '+pz[1].toFixed(1);}out+='<path class="fill" d="'+z+ring+'Z"/>';}
 else out+='<path class="fill" d="'+sum+'L'+(L+pw)+' '+Y(0).toFixed(1)+'L'+L+' '+Y(0).toFixed(1)+'Z"/>';
 /* always one path here (empty when no band is picked out), so the points after it keep their places in the morph */
 var soloed=solo!=null&&eqOn(s,solo);
 out+='<path class="one'+(soloed?' solo':'')+'" d="'+(soloed?curve(solo):onCur&&eqActive(s,cur)?curve(cur):'')+'"/>';
 out+='<path class="sum" d="'+sum+'"/>';
 shown.forEach(function(i){var n=i+1,f=s['eq'+n+'f'],gn=s['eq'+n+'g'],bell=eqBell(s,i),q=bell?s['eq'+n+'q']:null,p=P2(f,gn),sh=EQ_SHAPES[eqShape(s,i)].toLowerCase();
  out+='<g class="eqn'+(eqActive(s,i)?' on':'')+(i===cur?' cur':'')+(i===solo?' solo':'')+'" data-eqn="'+i+'" data-fid="eqn-'+i+'" tabindex="0" role="slider" aria-label="'+eqName(i)+', '+sh+'. Left and right move the frequency, up and down the gain'+(bell?', Page Up and Page Down the Q':'')+'; S listens to it alone, Delete removes it." aria-valuemin="-18" aria-valuemax="18" aria-valuenow="'+gn.toFixed(1)+'" aria-valuetext="'+dbSigned(gn)+' at '+hzText(f)+(q?', Q '+q.toFixed(2):'')+(i===solo?', solo':'')+'" transform="translate('+p[0].toFixed(1)+' '+p[1].toFixed(1)+')"><circle class="hit" r="'+(nr+6)+'"/><circle r="'+nr+'"/><text y="3.5">'+n+'</text></g>';});
 /* the band's tools, along the top of the plot: shape, Solo, Remove; and Add band while one is free */
 var pills=[],px=pol?pol.cx-pol.r1+8:L+6,py=pol?pol.cy+pol.r1-6:T+6;
 function pill(label,act,v,i,pressed,cls){var wd=Math.round(label.length*6.4)+16;pills.push('<g class="eqp'+(cls?' '+cls:'')+'" role="button" tabindex="0" data-act="'+act+'"'+(v!=null?' data-v="'+v+'"':'')+(i!=null?' data-i="'+i+'"':'')+(pressed!=null?' aria-pressed="'+pressed+'"':'')+' aria-label="'+label+(i!=null?', band '+(i+1):'')+'" transform="translate('+px+' '+py+')"><rect rx="9" width="'+wd+'" height="18"/><text x="'+(wd/2)+'" y="12.5" text-anchor="middle">'+label+'</text></g>');px+=wd+4;}
 if(onCur){EQ_SHAPES.forEach(function(nm,k){pill(nm,'eqshape',k,cur,eqShape(s,cur)===k);});px+=6;pill('Solo','eqsolo',null,cur,solo===cur,'sl');pill('Remove','eqremove',null,cur,null,'rm');px+=6;}
 if(free>=0&&(!onCur||!pol))pill('Add band','eqadd',null,null,null,'ad');
 out+='<g class="eqtb">'+pills.join('')+'</g>';
 if(!shown.length)out+='<text class="empty" x="'+(pol?pol.cx:L+pw/2)+'" y="'+(pol?pol.cy-pol.r0+30:T+ph/2)+'" text-anchor="middle">No bands. Double-click to add one.</text>';
 return out+'</svg>';}
/* the main display's graph: the decay (as each look draws it) or the wet EQ in its place */
function graphSVG(sysId,s,w,h,o){o=o||{};if(s.graph!=='eq')return decaySVG(sysId,s,w,h,o);var m=o.m||[44,16,18,26];
 return eqSVG(s,w,h,s.eqCur,{main:true,big:o.big,m:[Math.max(m[0],36),Math.max(m[1],14),Math.max(m[2],22),Math.max(m[3],22)+(o.xy!=null?24:0)]});}

/* the measured decay of the playing response: the broadband Schroeder curve from 0 dB down to
   -60 dB, drawn from the plugin's analysis (a: {decay, decayStep, seconds}) */
function decayCurveSVG(a,w,h){var L=30,R=12,T=10,B=20,pw=w-L-R,ph=h-T-B;
 var out='<svg class="dcv" width="'+w+'" height="'+h+'" viewBox="0 0 '+w+' '+h+'" role="img" aria-label="'+(a?'Broadband decay, reaching \u221260 dB after '+f1(a.seconds)+' seconds':'Broadband decay, waiting for the response')+'">';
 for(var g=0;g>=-60;g-=20){var y=(T+ph*(-g/60)).toFixed(1);out+='<line class="gr" x1="'+L+'" x2="'+(L+pw)+'" y1="'+y+'" y2="'+y+'"/><text x="'+(L-6)+'" y="'+(+y+3.5)+'" text-anchor="end">'+(g?'\u2212'+(-g):'0')+'</text>';}
 if(!a)return out+'</svg>';
 var n=a.decay.length,secs=a.decayStep*(n-1),stp=timeStep(secs),d='';
 for(var t=0;t<=secs+1e-6;t+=stp){var x=(L+pw*t/secs).toFixed(1);if(t)out+='<line class="gr" x1="'+x+'" x2="'+x+'" y1="'+T+'" y2="'+(T+ph)+'"/>';out+='<text x="'+x+'" y="'+(h-6)+'" text-anchor="'+(t?'middle':'start')+'">'+(t?(+t.toFixed(2))+' s':'0')+'</text>';}
 for(var i=0;i<n;i++){var v=clamp(+a.decay[i]||0,-60,0);d+=(i?'L':'M')+(L+pw*i/(n-1)).toFixed(1)+' '+(T+ph*(-v/60)).toFixed(1);}
 return out+'<path class="fill" d="'+d+'L'+(L+pw)+' '+(T+ph)+'L'+L+' '+(T+ph)+'Z"/><path class="cur" d="'+d+'"/></svg>';}
/* a readable spacing of time labels over secs seconds */
function timeStep(secs){return secs>12?4:secs>6?2:secs>3?1:secs>1.5?0.5:secs>0.6?0.25:0.1;}

/* pictures */
function photoEl(s,w,h,extra){var z=1+(1-s.dist/100)*0.22,st2=w?'width:'+w+'px;height:'+h+'px;':'',tr=' style="transform:scale('+z.toFixed(3)+')"';
 /* after a change of space the old photograph lies over the new one and fades (s.fade, kept
    by the page for a moment); as the page redraws in place, the fade runs on */
 var old=s.fade&&s.fade.cls!==phc(spOf(s))?'<div class="phi ph-old '+s.fade.cls+'"'+tr+'></div>':'';
 return '<div class="phw" style="'+st2+(extra||'')+'" role="img" aria-label="'+esc(spOf(s).name)+'"><div class="phi '+phc(spOf(s))+'"'+tr+'></div>'+old+'</div>';}
/* The spaces' pictures that are photographs of them (NOTICE.md, Images); the others are illustrations. */
var PHOTOS=[
 {credit:'Noh Seung Ju: AIRCHIVE IR library (2026)',licence:'CC BY 4.0',source:'https://zenodo.org/records/23091674',spaces:['Salzburg Cathedral Crypt','Frohnburg Palace Hall','Scharfling Railway Tunnel'],changes:'Cropped, toned.'},
 {credit:'Sonic Palimpsest Impulse Response library \u00a9 2022 by the Sonic Palimpsest team, University of Kent',licence:'CC BY 4.0',source:'https://research.kent.ac.uk/sonic-palimpsest/impulse-responses/',spaces:['Chatham Ropery','Chatham Tarred Yarn Store','Chatham Covered Slip','HMS Cavalier','Commissioner\'s House','Chatham Air Raid Shelter'],changes:'Cropped, enlarged, toned.'},
 {credit:'ClemRutter: Ocelot-Periscopes.JPG (2007), the control room',licence:'CC BY 2.5',source:'https://commons.wikimedia.org/wiki/File:Ocelot-Periscopes.JPG',spaces:['HM Submarine Ocelot'],changes:'Scaled, toned.'},
 {credit:'Sergio de las Heras, Nils Meyer-Kahlen, Tapio Lokki and Johannes M. Arend, Aalto University: OK5 dataset (2026)',licence:'CC BY 4.0',source:'https://zenodo.org/records/18622201',spaces:['Stair Hall, Otakaari 5','Stairwell, Otakaari 5','Corridor, Otakaari 5','Lecture Hall, Otakaari 5','Lecture Room, Otakaari 5','Washroom, Otakaari 5'],changes:'Cropped, toned.'},
 {credit:'Paul Popp, Lukas Treybig, Georg Stolz, Johannes Fried, Florian Klein and Stephan Werner, Technische Universit\u00e4t Ilmenau: IOT-SRIR dataset',licence:'CC BY 4.0',source:'https://zenodo.org/records/24275634',spaces:['University Hallway, Ilmenau','Outside the Hallway Door, Ilmenau'],changes:'Scaled, toned.'},
 {credit:'Grace Chesworth, Amy Bastine and Thushara Abhayapala, Australian National University: RSoANU dataset (2024)',licence:'CC BY 4.0',source:'https://zenodo.org/records/10720345',spaces:['ANU Recording Studio'],changes:'Parts of two panoramas, toned.'},
 {credit:'Georg G\u00f6tz, Sebastian J. Schlecht and Ville Pulkki, Aalto University: Motus dataset (2021)',licence:'CC BY 4.0',source:'https://zenodo.org/records/4923187',spaces:['Motus Room'],changes:'Views out of two 360-degree photographs, toned. The bare room\u2019s shows another of its layouts, with a carpet.'},
 {credit:'Jenna Rutowski, Tre DiPassio, Benjamin R. Thompson, Michael C. Heilemann and Mark F. Bocko, University of Rochester: University of Rochester room impulse response dataset (2024)',licence:'CC BY 4.0',source:'https://doi.org/10.60593/ur.d.26801089.v2',spaces:['Glass Atrium, Rochester'],changes:'Cropped, toned.'}];
/* What the picture of a space is: its owner's, an algorithm's drawn plate, a photograph of it, or an
   illustration. A photograph's space is named in PHOTOS up to the comma. */
function picSays(sp){return sp.pic==='own'?'Your picture':sp.algorithm?'Drawn, not a place':
 sp.pic&&PHOTOS.some(function(p){return p.spaces.some(function(n){return (sp.name+',').indexOf(n+',')===0;});})?'Site photograph':'AI illustration';}
/* ---- Look around: the recorded rooms that can be seen all the way round (the window is in look.js). Each is a
   strip of real photographs in which every degree is as wide as the next, spaces/around/around-<pic>.webp,
   under the name of the room's own picture: `wide` degrees across, from `up` above the horizon to
   `low` below it. `front` is what the sound came from, `at` degrees right of the strip's middle. `stood`
   says that the camera took the microphones' place, where that is known. `by` opens the room's own credit
   in library.json, which has the dataset's name and address; `changes` is what the window says was done to
   the picture, and `did` all of it, for Recording credits. ---- */
var AROUND_WDR='Stitched together from 98 photographs each, cropped, toned.',AROUND_MOTUS='Turned, cropped, colour blotches taken off the walls, toned.',AROUND_ANU='Straightened so that every degree is as wide as the next, a maker\u2019s name painted out, toned.';
var AROUND={
 'wdr-large':{room:'WDR Gro\u00dfer Sendesaal',wide:360,up:90,low:46,front:'stage',at:0,stood:'microphones',by:'P. Stade, B. Bernsch\u00fctz and M. R\u00fchl, TH K\u00f6ln',licence:'CC BY 4.0',changes:'stitched together and toned',did:AROUND_WDR},
 'wdr-small':{room:'WDR Kleiner Sendesaal',wide:360,up:90,low:46,front:'stage',at:0,stood:'microphones',by:'P. Stade, B. Bernsch\u00fctz and M. R\u00fchl, TH K\u00f6ln',licence:'CC BY 4.0',changes:'stitched together and toned',did:AROUND_WDR},
 'motus-bare':{room:'Motus Room, Bare',wide:360,up:90,low:49,front:'loudspeaker',at:0,stood:'microphone',by:'Georg G\u00f6tz, Sebastian J. Schlecht and Ville Pulkki, Aalto University',licence:'CC BY 4.0',changes:'cropped and toned',did:AROUND_MOTUS},
 'motus-furnished':{room:'Motus Room, Furnished',wide:360,up:90,low:49,front:'loudspeaker',at:0,stood:'microphone',by:'Georg G\u00f6tz, Sebastian J. Schlecht and Ville Pulkki, Aalto University',licence:'CC BY 4.0',changes:'cropped and toned',did:AROUND_MOTUS},
 'anu-studio-felt':{room:'ANU Studio, Felt Walls',wide:248.45,up:25.8,low:32,front:'loudspeaker',at:-34,by:'Grace Chesworth, Amy Bastine and Thushara Abhayapala, Australian National University',licence:'CC BY 4.0',changes:'straightened and toned',did:AROUND_ANU},
 'anu-studio-wood':{room:'ANU Studio, Wood Walls',wide:287,up:27.9,low:33.1,front:'loudspeaker',at:-23,by:'Grace Chesworth, Amy Bastine and Thushara Abhayapala, Australian National University',licence:'CC BY 4.0',changes:'straightened and toned',did:AROUND_ANU}};
function aroundOf(sp){var k=sp&&!sp.missing&&sp.pic;return k&&Object.prototype.hasOwnProperty.call(AROUND,k)?AROUND[k]:null;}
/* The rooms with a view, in the list's order: each with its key and one space of it, the one that plays if it is there. */
function aroundRooms(s){var out=[],at={};SPACES.forEach(function(sp,i){var a=aroundOf(sp);if(!a)return;var r=at[sp.pic];if(!r)out.push(at[sp.pic]={k:sp.pic,a:a,i:i});else if(i===s.sp)r.i=i;});return out;}
/* its button beside the arrows, for a room that has one */
function lookBtn(s,cls){return aroundOf(spOf(s))?'<button class="'+cls+'" data-act="look" aria-haspopup="dialog" aria-expanded="'+!!s.look+'" aria-label="Look around">'+ICON.look+'</button>':'';}

/* the captured positions on the drawing: a station mark where each recording was made, the
   current one ringed, labelled unless the drawing is small. at(metres) gives the point. */
function planMarks(s,cp,at,lab){var CP=positionsOf(s);if(!CP)return '';var out='',d=0;CP.groups.forEach(function(g,k){if(g.atM==null)return;var p=at(posDepth(s,g)),x=p[0].toFixed(1),y=p[1].toFixed(1);
 out+='<g class="pl-pos'+(g.cur?' cur':'')+'" data-act="pos" data-v="'+posTarget(s,g)+'" data-fid="posg-'+k+'" tabindex="0" role="button" aria-pressed="'+g.cur+'" aria-label="'+esc(posAria(g))+'"><rect class="pl-hit" x="'+(p[0]-12).toFixed(1)+'" y="'+(p[1]-12).toFixed(1)+'" width="24" height="24"/><rect class="pl-st" x="-4.5" y="-4.5" width="9" height="9" transform="translate('+x+' '+y+') rotate(45)"/>'+(g.cur?'<rect class="pl-st2" x="-8.5" y="-8.5" width="17" height="17" transform="translate('+x+' '+y+') rotate(45)"/>':'')+
  (cp?'':'<text class="pl-t" '+lab(p,d++)+'>'+esc(g.label.toUpperCase())+'</text>')+'</g>';});return out;}
/* rock or earth beyond a line: short ticks every 8px, leaning the way d says */
function hatchLine(x1,y1,x2,y2,d){var out='',L=Math.hypot(x2-x1,y2-y1),ux=(x2-x1)/L,uy=(y2-y1)/L,n=Math.floor(L/8);
 for(var i=1;i<n;i++){var x=x1+ux*i*8,y=y1+uy*i*8;out+='M'+x.toFixed(1)+' '+y.toFixed(1)+'l'+(-uy*d+ux*d*0.6).toFixed(1)+' '+(ux*d+uy*d*0.6).toFixed(1);}return out;}
/* A vehicle's shell. One this short is a car, drawn with its glass and seats; anything longer (a bus, a
   carriage, an aircraft, a ship) is a round-cornered hull on its frames. The sound is always at the drawing's
   top, or its left in section, so a car heard from behind or from a side (its position says so) is turned round. */
var CAR_LENGTH=3.5;
function carTurned(sp){var m=/\b(behind|left|right)\b/.exec(sp.position||'');return m?m[1]:'';}
/* its recordings were made with the loudspeaker outside, so the source stands at the shell */
function fromOutside(sp){return sp.kind==='vehicle'&&sp.D<CAR_LENGTH&&/^From /.test(sp.position||'');}
function framesEvery(sc){return Math.max(1.2,Math.ceil(10/(1.2*sc))*1.2);}
/* P(u,v) is a point of the drawing: u across the car from its left, v back from its nose, both 0 to 1 */
function carPlan(sp,X,Y,W,D,label){var turn=carTurned(sp),
 P=function(u,v){var a=turn==='behind'?[1-u,1-v]:turn==='left'?[1-v,u]:turn==='right'?[v,1-u]:[u,v];return X(a[0]*W).toFixed(1)+' '+Y(a[1]*D).toFixed(1);},
 box=function(u,v,w,d){return 'M'+P(u,v)+'L'+P(u+w,v)+'L'+P(u+w,v+d)+'L'+P(u,v+d)+'Z';},
 seat=function(u,w,v){return box(u,v,w,0.21)+box(u+0.02,v+0.18,w-0.04,0.07);};
 return '<path class="pl-f" d="M'+P(0.05,0.2)+'Q'+P(0.5,0.04)+' '+P(0.95,0.2)+'M'+P(0.07,0.95)+'Q'+P(0.5,0.99)+' '+P(0.93,0.95)+seat(0.1,0.34,0.34)+seat(0.56,0.34,0.34)+seat(0.1,0.8,0.68)+'"/>'+
  (label&&!turn?'<text class="pl-t" x="'+X(W/2).toFixed(1)+'" y="'+(Y(D*0.12)-6).toFixed(1)+'" text-anchor="middle">WINDSCREEN</text>':'');}
/* the same in section: E(e) is the outline, e pixels outside the glass and roof */
function carSection(sp,ox,oy,rt,top){var turn=carTurned(sp),side=turn==='left'||turn==='right',L=rt-ox,T=oy-top,X=function(u){return turn==='behind'?rt-u*L:ox+u*L;},Y=function(v){return oy-v*T;},
 o=turn==='behind'?-1:1,sl=side?[0.14,0.14]:[0.3,0.12],
 E=function(e){return 'M'+(X(0)-o*e).toFixed(1)+' '+(oy+e).toFixed(1)+'V'+Y(0.5).toFixed(1)+'L'+(X(sl[0])-o*e*0.4).toFixed(1)+' '+(top-e).toFixed(1)+'H'+(X(1-sl[1])+o*e*0.4).toFixed(1)+'L'+(X(1)+o*e).toFixed(1)+' '+Y(0.5).toFixed(1)+'V'+(oy+e).toFixed(1)+'Z';},
 seat=function(u){return 'M'+X(u).toFixed(1)+' '+Y(0.3).toFixed(1)+'H'+X(u+0.2).toFixed(1)+'L'+X(u+0.27).toFixed(1)+' '+Y(0.8).toFixed(1);},
 back=function(u){return 'M'+X(u).toFixed(1)+' '+Y(0.14).toFixed(1)+'V'+Y(0.74).toFixed(1)+'H'+X(u+0.32).toFixed(1)+'V'+Y(0.14).toFixed(1);};
 return '<path class="pl-w" d="'+E(0)+'"/><path class="pl-w2" d="'+E(4)+'"/><path class="pl-f" d="M'+X(0).toFixed(1)+' '+Y(0.5).toFixed(1)+'H'+X(1).toFixed(1)+(side?back(0.12)+back(0.56):'M'+X(0.57).toFixed(1)+' '+top.toFixed(1)+'V'+Y(0.5).toFixed(1)+seat(0.32)+seat(0.66))+'"/>';}
/* plan drawing (Section) */
function planView(s,w,h){var sp=spOf(s),ss=s.size/100,W=sp.W*ss,D=sp.D*ss,H=sp.H*ss,cp=w<400,m=cp?16:64;
 var out='<svg width="'+w+'" height="'+h+'" viewBox="0 0 '+w+' '+h+'" style="display:block" data-plan="1" data-w="'+w+'" ';
 var stp=W>30?5:W>12?2:1,body='';
 if(s.view==='section'){var sc=Math.min((w-2*m-(cp?0:60))/D,(h-2*m)/H),ox=(w-D*sc)/2,oy=(h+H*sc)/2+(cp?0:8),sd=stageDepth(sp)*ss,top=oy-H*sc,rt=ox+D*sc;
  out+='data-mode="section" data-ox="'+ox.toFixed(1)+'" data-oy="'+oy.toFixed(1)+'" data-sc="'+sc.toFixed(3)+'">';
  if(sp.kind==='outdoor'){/* no roof: the walls stop at the top and the sky is left open */
   out+='<path class="pl-w" d="M'+ox.toFixed(1)+' '+top.toFixed(1)+'V'+oy.toFixed(1)+'H'+rt.toFixed(1)+'V'+top.toFixed(1)+'"/><path class="pl-w2" d="M'+(ox-4).toFixed(1)+' '+top.toFixed(1)+'V'+(oy+4).toFixed(1)+'H'+(rt+4).toFixed(1)+'V'+top.toFixed(1)+'"/>';
   out+='<path class="pl-w2" d="M'+(ox-4).toFixed(1)+' '+top.toFixed(1)+'h-10M'+(rt+4).toFixed(1)+' '+top.toFixed(1)+'h10"/>';}
  else if(sp.kind==='underground'){/* cut through the ground: rock hatched over the crown and behind the walls, the ends open where it goes on */
   out+='<path class="pl-w" d="M'+ox.toFixed(1)+' '+top.toFixed(1)+'H'+rt.toFixed(1)+'M'+ox.toFixed(1)+' '+oy.toFixed(1)+'H'+rt.toFixed(1)+'"/><path class="pl-op" d="M'+ox.toFixed(1)+' '+top.toFixed(1)+'V'+oy.toFixed(1)+'M'+rt.toFixed(1)+' '+top.toFixed(1)+'V'+oy.toFixed(1)+'"/>';
   out+='<path class="pl-f" d="'+hatchLine(ox,top-2,rt,top-2,-8)+hatchLine(ox,oy+2,rt,oy+2,8)+'"/>';}
  else if(sp.kind==='vehicle'&&sp.D<CAR_LENGTH)out+=carSection(sp,ox,oy,rt,top);
  else{var hr=sp.kind==='vehicle'?Math.min(H*0.4,D*0.2)*sc:0,rx=function(e){return hr?'" rx="'+(hr+e).toFixed(1):'';};
   out+='<rect class="pl-w" x="'+ox.toFixed(1)+'" y="'+top.toFixed(1)+'" width="'+(D*sc).toFixed(1)+'" height="'+(H*sc).toFixed(1)+rx(0)+'"/><rect class="pl-w2" x="'+(ox-4)+'" y="'+(top-4).toFixed(1)+'" width="'+(D*sc+8).toFixed(1)+'" height="'+(H*sc+8).toFixed(1)+rx(4)+'"/>';
   if(hr){var fr='',fe=framesEvery(sc);for(var fz=fe;fz<D-0.1;fz+=fe)if(fz*sc>hr&&(D-fz)*sc>hr)fr+='M'+(ox+fz*sc).toFixed(1)+' '+top.toFixed(1)+'v'+(H*sc*0.16).toFixed(1)+'M'+(ox+fz*sc).toFixed(1)+' '+oy.toFixed(1)+'v'+(-H*sc*0.1).toFixed(1);out+='<path class="pl-f" d="'+(fr||'M0 0')+'"/>';}}
  if(sd)out+='<rect class="pl-f" x="'+ox.toFixed(1)+'" y="'+(oy-1.1*sc).toFixed(1)+'" width="'+(sd*sc).toFixed(1)+'" height="'+(1.1*sc).toFixed(1)+'"/>';
  if(sp.kind==='hall'||sp.kind==='chapel'){var pth='M'+(ox+(sd+1)*sc).toFixed(1)+' '+oy.toFixed(1);for(var zz=sd+1;zz<D-1;zz+=2){var rise=sp.kind==='hall'?(zz-sd)*0.12:0;pth+='V'+(oy-rise*sc).toFixed(1)+'H'+(ox+(zz+2)*sc).toFixed(1);}out+='<path class="pl-f" d="'+pth+'"/>';}
  /* in a room smaller than a person or a stage (the Plate) both still stand inside it */
  var sx=ox+(sd?sd/2:fromOutside(sp)?0:Math.min(2,D*0.4))*sc,sy=oy-Math.min(sd?2.6:1.6,H*0.6)*sc,lh=Math.min(1.2,H*0.45),lxm=distM(s),lx=ox+lxm*sc,ly=oy-lh*sc;
  out+='<path class="pl-dir" d="M'+sx.toFixed(1)+' '+sy.toFixed(1)+'L'+lx.toFixed(1)+' '+ly.toFixed(1)+'"/>';
  var mx=(sx+lx)/2,bounce=sp.kind==='outdoor'?oy:top;/* nothing overhead outdoors: the echo this section shows comes off the ground */
  out+='<path class="pl-ray" d="M'+sx.toFixed(1)+' '+sy.toFixed(1)+'L'+mx.toFixed(1)+' '+bounce.toFixed(1)+'L'+lx.toFixed(1)+' '+ly.toFixed(1)+'"/>';
  var pd=positionsOf(s)?14:0;if(!cp)out+='<path class="pl-d" d="M'+ox.toFixed(1)+' '+(oy+22+pd)+'H'+(ox+D*sc).toFixed(1)+'M'+(ox-4)+' '+(oy+26+pd)+'l8 -8M'+(ox+D*sc-4).toFixed(1)+' '+(oy+26+pd)+'l8 -8"/><text class="pl-tt" x="'+(ox+D*sc/2).toFixed(1)+'" y="'+(oy+40+pd)+'" text-anchor="middle">D '+f1(D)+' m</text>';
  if(!cp)out+='<path class="pl-d" d="M'+(ox-22)+' '+oy.toFixed(1)+'V'+(oy-H*sc).toFixed(1)+'M'+(ox-26)+' '+(oy+4).toFixed(1)+'l8 -8M'+(ox-26)+' '+(oy-H*sc+4).toFixed(1)+'l8 -8"/><text class="pl-tt" x="'+(ox-30)+'" y="'+(oy-H*sc/2+4).toFixed(1)+'" text-anchor="end">H '+f1(H)+' m</text>';
  out+=planMarks(s,cp,function(mm){return [ox+mm*sc,ly];},function(p,k){return 'x="'+p[0].toFixed(1)+'" y="'+(oy+14+(k%2?13:0)).toFixed(1)+'" text-anchor="middle"';});
  out+='<circle class="pl-mko" cx="'+sx.toFixed(1)+'" cy="'+sy.toFixed(1)+'" r="6"/>'+(cp?'':'<text class="pl-tt" x="'+(sx+10).toFixed(1)+'" y="'+(Math.abs(lx-sx)<70?Math.min(sy-8,ly-21):sy-8).toFixed(1)+'">S1</text>');
  out+='<g class="lis" data-drag="lis" data-fid="lis" tabindex="0" role="slider" '+lisAria(s,lxm)+'"><circle class="pl-hit" cx="'+lx.toFixed(1)+'" cy="'+ly.toFixed(1)+'" r="16"/><circle class="pl-mk" cx="'+lx.toFixed(1)+'" cy="'+ly.toFixed(1)+'" r="6"/></g>'+(cp?'':'<text class="pl-tt" x="'+(lx+10).toFixed(1)+'" y="'+(ly-8).toFixed(1)+'">R1, '+f1(lxm)+' m</text>');
  if(!cp)out+='<text class="pl-t" x="'+(w-8)+'" y="'+(h-8)+'" text-anchor="end">'+(/left|right/.test(carTurned(sp))&&sp.kind==='vehicle'&&sp.D<CAR_LENGTH?'CROSS':'LONGITUDINAL')+' SECTION, '+esc(titleOf(sp,42).toUpperCase())+'</text>';return out+'</svg>';}
 var sc2=Math.min((w-2*m-(cp?0:120))/W,(h-2*m-(cp?0:30))/D),ox2=(w-W*sc2)/2-(cp?0:20),oy2=(h-D*sc2)/2+(cp?0:16),X=function(x){return ox2+x*sc2;},Y=function(y){return oy2+y*sc2;};
 out+='data-mode="plan" data-ox="'+ox2.toFixed(1)+'" data-oy="'+oy2.toFixed(1)+'" data-sc="'+sc2.toFixed(3)+'" data-rw="'+W.toFixed(2)+'">';
 for(var mx2=0;mx2<=W+0.01;mx2+=stp)out+='<line class="pl-g2" x1="'+X(mx2).toFixed(1)+'" x2="'+X(mx2).toFixed(1)+'" y1="'+(oy2-6)+'" y2="'+(Y(D)+6).toFixed(1)+'" opacity=".6"/>';
 if(sp.kind==='outdoor'||sp.kind==='underground'){/* walls down the sides only; the ends are open (a gorge or a courtyard's way in, a tunnel going on) */
  out+='<path class="pl-w2" d="M'+(ox2-4).toFixed(1)+' '+(oy2-4)+'V'+(Y(D)+4).toFixed(1)+'M'+(X(W)+4).toFixed(1)+' '+(oy2-4)+'V'+(Y(D)+4).toFixed(1)+'"/><path class="pl-w" d="M'+ox2.toFixed(1)+' '+oy2.toFixed(1)+'V'+Y(D).toFixed(1)+'M'+X(W).toFixed(1)+' '+oy2.toFixed(1)+'V'+Y(D).toFixed(1)+'"/><path class="pl-op" d="M'+ox2.toFixed(1)+' '+oy2.toFixed(1)+'H'+X(W).toFixed(1)+'M'+ox2.toFixed(1)+' '+Y(D).toFixed(1)+'H'+X(W).toFixed(1)+'"/>';
  if(sp.kind==='underground'){out+='<path class="pl-f" d="'+hatchLine(ox2-2,oy2,ox2-2,Y(D),-8)+hatchLine(X(W)+2,oy2,X(W)+2,Y(D),8)+'"/><path class="pl-f" style="stroke-dasharray:6 5" d="M'+X(W/2).toFixed(1)+' '+oy2.toFixed(1)+'V'+Y(D).toFixed(1)+'"/>';if(!cp)out+='<text class="pl-t" x="'+(X(W/2)+6).toFixed(1)+'" y="'+(Y(D)-8).toFixed(1)+'">CROWN OF THE VAULT</text>';}
  else if(!cp)out+='<text class="pl-t" x="'+(X(W)-8).toFixed(1)+'" y="'+(Y(D)-8).toFixed(1)+'" text-anchor="end">OPEN TO THE SKY</text>';}
 else{var car=sp.kind==='vehicle'&&sp.D<CAR_LENGTH,pr=sp.kind==='vehicle'?Math.min(W,D)*(car?0.16:0.3)*sc2:0,px=function(e){return pr?'" rx="'+(pr+e).toFixed(1):'';};
  out+='<rect class="pl-w2" x="'+(ox2-4)+'" y="'+(oy2-4)+'" width="'+(W*sc2+8).toFixed(1)+'" height="'+(D*sc2+8).toFixed(1)+px(4)+'"/><rect class="pl-w" x="'+ox2.toFixed(1)+'" y="'+oy2.toFixed(1)+'" width="'+(W*sc2).toFixed(1)+'" height="'+(D*sc2).toFixed(1)+px(0)+'"/>';
  if(car)out+=carPlan(sp,X,Y,W,D,!cp&&W*sc2>110);
  else if(pr){var pf='',pe=framesEvery(sc2),pw=Math.min(W*0.1,0.35);for(var pz=pe;pz<D-0.1;pz+=pe)if(pz*sc2>pr&&(D-pz)*sc2>pr)pf+='M'+X(0).toFixed(1)+' '+Y(pz).toFixed(1)+'H'+X(pw).toFixed(1)+'M'+X(W).toFixed(1)+' '+Y(pz).toFixed(1)+'H'+X(W-pw).toFixed(1);out+='<path class="pl-f" d="'+(pf||'M0 0')+'"/>';}}
 var sdp=stageDepth(sp)*ss;
 if(sdp){out+='<rect class="pl-f" x="'+X(W*0.075).toFixed(1)+'" y="'+oy2.toFixed(1)+'" width="'+(W*0.85*sc2).toFixed(1)+'" height="'+(sdp*sc2).toFixed(1)+'"/>';var sdl=sp.kind==='hall'?'STAGE':'CHANCEL';if(!cp&&W*0.41*sc2-10>sdl.length*7.5)out+='<text class="pl-t" x="'+X(W*0.09).toFixed(1)+'" y="'+(Y(sdp)-6).toFixed(1)+'">'+sdl+'</text>';
  var rs=sp.kind==='hall'?1.15:1.7;for(var ry=sdp+1.5;W>5&&ry<D-1;ry+=rs){out+='<path class="pl-f" d="M'+X(0.9).toFixed(1)+' '+Y(ry).toFixed(1)+'H'+X(W/2-0.9).toFixed(1)+'M'+X(W/2+0.9).toFixed(1)+' '+Y(ry).toFixed(1)+'H'+X(W-0.9).toFixed(1)+'"/>';}}
 if(sp.kind==='chapel'||sp.kind==='garage'){var cx3=sp.kind==='chapel'?[W*0.17,W*0.83]:[W*0.14,W*0.38,W*0.62,W*0.86];for(var cz=3;cz<D-1;cz+=(sp.kind==='chapel'?4.5:8)){cx3.forEach(function(x){out+='<rect class="pl-fl" x="'+(X(x)-2.5).toFixed(1)+'" y="'+(Y(cz)-2.5).toFixed(1)+'" width="5" height="5"/>';});}}
 if(sp.kind==='room'&&sp.D>2){out+='<path class="pl-f" d="M'+X(W*0.2).toFixed(1)+' '+Y(0.4).toFixed(1)+'H'+X(W*0.8).toFixed(1)+'"/>';if(!cp)out+='<text class="pl-t" x="'+X(W*0.2).toFixed(1)+'" y="'+(Y(0.4)+14).toFixed(1)+'">DIFFUSERS</text>';}
 var sd1=sdp?sdp*0.55:fromOutside(sp)?0:Math.min(1.5,D*0.3),sX=X(s.sx/100*W),sY=Y(sd1),lm=distM(s),lX=X(s.lx/100*W),lY=Y(lm),dB=Math.hypot(lX-sX,lY-sY);
 [1,1.8,2.7].forEach(function(f,i2){out+='<circle class="pl-ring" cx="'+sX.toFixed(1)+'" cy="'+sY.toFixed(1)+'" r="'+(Math.min(dB,200)*f*0.38+10).toFixed(1)+'" opacity="'+(0.7-i2*0.2)+'"/>';});
 [ox2,X(W)].forEach(function(wx,i3){var ix=i3===0?-sX+2*ox2:2*X(W)-sX,t=(wx-ix)/(lX-ix),py=sY+(lY-sY)*t;out+='<path class="pl-ray" d="M'+sX.toFixed(1)+' '+sY.toFixed(1)+'L'+wx.toFixed(1)+' '+py.toFixed(1)+'L'+lX.toFixed(1)+' '+lY.toFixed(1)+'" opacity=".8"/>';});
 out+='<path class="pl-dir" d="M'+sX.toFixed(1)+' '+sY.toFixed(1)+'L'+lX.toFixed(1)+' '+lY.toFixed(1)+'"/>';
 out+=planMarks(s,cp,function(mm){return [X(W/2),Y(mm)];},function(p){return 'x="'+(p[0]-14).toFixed(1)+'" y="'+(p[1]+4).toFixed(1)+'" text-anchor="end"';});
 if(cp)return out+'<circle class="pl-mko" cx="'+sX.toFixed(1)+'" cy="'+sY.toFixed(1)+'" r="4"/><circle class="pl-mk" cx="'+lX.toFixed(1)+'" cy="'+lY.toFixed(1)+'" r="4"/></svg>';
 out+='<path class="pl-d" d="M'+ox2.toFixed(1)+' '+(oy2-24)+'H'+X(W).toFixed(1)+'M'+(ox2-4).toFixed(1)+' '+(oy2-20)+'l8 -8M'+(X(W)-4).toFixed(1)+' '+(oy2-20)+'l8 -8M'+ox2.toFixed(1)+' '+(oy2-30)+'V'+(oy2-8)+'M'+X(W).toFixed(1)+' '+(oy2-30)+'V'+(oy2-8)+'"/><text class="pl-tt" x="'+X(W/2).toFixed(1)+'" y="'+(oy2-30)+'" text-anchor="middle">W '+f1(W)+' m</text>';
 out+='<path class="pl-d" d="M'+(ox2-24)+' '+oy2.toFixed(1)+'V'+Y(D).toFixed(1)+'M'+(ox2-28)+' '+(oy2+4).toFixed(1)+'l8 -8M'+(ox2-28)+' '+(Y(D)+4).toFixed(1)+'l8 -8"/><text class="pl-tt" x="'+(ox2-32)+'" y="'+Y(D/2).toFixed(1)+'" text-anchor="end">D</text><text class="pl-tt" x="'+(ox2-32)+'" y="'+(Y(D/2)+15).toFixed(1)+'" text-anchor="end">'+f1(D)+' m</text>';
 var dX=X(W)+18;out+='<path class="pl-d" d="M'+dX.toFixed(1)+' '+sY.toFixed(1)+'V'+lY.toFixed(1)+'M'+(dX-4).toFixed(1)+' '+(sY+4).toFixed(1)+'l8 -8M'+(dX-4).toFixed(1)+' '+(lY+4).toFixed(1)+'l8 -8M'+(lX+10).toFixed(1)+' '+lY.toFixed(1)+'H'+(dX+4).toFixed(1)+'" opacity=".8"/><text class="pl-tt" x="'+(dX+8).toFixed(1)+'" y="'+((sY+lY)/2+4).toFixed(1)+'">'+f1(Math.abs(lm-sd1))+' m</text><text class="pl-t" x="'+(dX+8).toFixed(1)+'" y="'+((sY+lY)/2+18).toFixed(1)+'">S1 to R1</text>';
 out+='<g class="lis" data-drag="src" data-fid="src" tabindex="0" role="slider" aria-label="Source position. Left and right move it across the stage, Home and End go to the walls." aria-valuemin="6" aria-valuemax="94" aria-valuenow="'+Math.round(s.sx)+'" aria-valuetext="'+fmt(s,'sx')+'"><circle class="pl-hit" cx="'+sX.toFixed(1)+'" cy="'+sY.toFixed(1)+'" r="16"/><circle class="pl-mko" cx="'+sX.toFixed(1)+'" cy="'+sY.toFixed(1)+'" r="6"/></g><text class="pl-tt" x="'+(sX+10).toFixed(1)+'" y="'+(sY+(lY<sY?18:-8)).toFixed(1)+'">S1</text>';
 out+='<g class="lis" data-drag="lis" data-fid="lis" tabindex="0" role="slider" '+lisAria(s,lm)+'"><circle class="pl-hit" cx="'+lX.toFixed(1)+'" cy="'+lY.toFixed(1)+'" r="16"/><circle class="pl-mk" cx="'+lX.toFixed(1)+'" cy="'+lY.toFixed(1)+'" r="6"/></g><text class="pl-tt" x="'+(lX+10).toFixed(1)+'" y="'+(lY+(lY<sY?-8:18)).toFixed(1)+'">R1</text>';
 var bst=[0.1,0.2,0.5,1,2,5,10,20,50].filter(function(v){return v*sc2>=28&&(v>=stp||stp*sc2>100);})[0]||50,sb=bst*sc2; /* the scale goes by the usual steps to where its figures stand apart and it stays short: a cathedral drawn whole is small, a plate large */
 out+='<path class="pl-d" d="M'+(w-16-sb*2).toFixed(1)+' '+(h-22)+'H'+(w-16)+'M'+(w-16-sb*2).toFixed(1)+' '+(h-26)+'V'+(h-18)+'M'+(w-16-sb).toFixed(1)+' '+(h-26)+'V'+(h-18)+'M'+(w-16)+' '+(h-26)+'V'+(h-18)+'"/><text class="pl-t" x="'+(w-16-sb*2).toFixed(1)+'" y="'+(h-30)+'">0</text><text class="pl-t" x="'+(w-16)+'" y="'+(h-30)+'" text-anchor="end">'+(bst*2)+' m</text>';
 return out+'</svg>';}

/* pixel room (Signal) */
function pixelRoom(s,w,h){var sp=spOf(s),ss=s.size/100,cell=12,cols=Math.floor((w-16)/cell),rows=Math.floor((h-36)/cell),ox=(w-cols*cell)/2,oy=6;
 var k=Math.min((cols-4)/sp.W,(rows-4)/sp.D)*(0.55+0.45*(s.size-50)/100),rw=Math.max(6,Math.round(sp.W*k)),rh=Math.max(6,Math.round(sp.D*k));rw=Math.min(rw,cols-2);rh=Math.min(rh,rows-2);
 var c0=Math.floor((cols-rw)/2),r0=Math.floor((rows-rh)/2),sc=c0+1+Math.round(s.sx/100*(rw-3)),sr=r0+2,lc=c0+1+Math.round(s.lx/100*(rw-3)),D=sp.D*ss,lr=r0+1+Math.round(clamp(distM(s)/D,0,1)*(rh-3)),reach=rh*clamp(decayOf(s.bands)/3,0.3,1.2);
 var out='<svg width="'+w+'" height="'+h+'" viewBox="0 0 '+w+' '+h+'" aria-hidden="true" style="display:block">';
 var open=sp.kind==='outdoor'||sp.kind==='underground',round=sp.kind==='vehicle';/* open ends: every other cell; a vehicle's corners are cut off */
 /* the stage: a band inside the far wall, where the source stands */
 if(rh>6)out+='<rect x="'+(ox+(c0+1)*cell)+'" y="'+(oy+(r0+1)*cell)+'" width="'+((rw-2)*cell)+'" height="'+(2*cell)+'" fill="var(--ln)" opacity=".45"/>';
 for(var r=0;r<rows;r++)for(var c=0;c<cols;c++){var x=ox+c*cell,y=oy+r*cell,inR=c>=c0&&c<c0+rw&&r>=r0&&r<r0+rh,wall=inR&&(c===c0||c===c0+rw-1||r===r0||r===r0+rh-1),fill=null;
  if(wall&&open&&(r===r0||r===r0+rh-1)&&(c-c0)%2)wall=false;
  if(wall&&round&&(c===c0||c===c0+rw-1)&&(r===r0||r===r0+rh-1))wall=inR=false;
  if(wall)fill='var(--tx)';else if(inR){var d=Math.hypot(c-sc,r-sr);if(d<reach&&(Math.floor(d)%3===0))fill='var(--ln)';}
  if(fill)out+='<rect x="'+(x+1)+'" y="'+(y+1)+'" width="'+(cell-2)+'" height="'+(cell-2)+'" fill="'+fill+'"/>';
  else out+='<rect x="'+(x+cell/2-1)+'" y="'+(y+cell/2-1)+'" width="2" height="2" fill="var(--ln)"/>';}
 /* the source, a diamond on the stage; the listener, a ring; the distance between them as a line */
 var sxp=ox+sc*cell+cell/2,syp=oy+sr*cell+cell/2,lxp=ox+lc*cell+cell/2,lyp=oy+lr*cell+cell/2;
 out+='<line x1="'+sxp+'" y1="'+syp+'" x2="'+lxp+'" y2="'+lyp+'" stroke="var(--tx2)" stroke-width="1" stroke-dasharray="2 3"/>'+
  '<path d="M'+sxp+' '+(syp-7)+'L'+(sxp+7)+' '+syp+'L'+sxp+' '+(syp+7)+'L'+(sxp-7)+' '+syp+'Z" fill="var(--ac)"/>'+
  '<circle cx="'+lxp+'" cy="'+lyp+'" r="6" fill="var(--wet)" stroke="var(--tx)" stroke-width="1.5"/><circle cx="'+lxp+'" cy="'+lyp+'" r="1.6" fill="var(--tx)"/>';
 /* the captured positions: hollow cells down the middle of the room, the current one doubled */
 var CP=positionsOf(s);if(CP)CP.groups.forEach(function(g){if(g.atM==null)return;var pc=c0+1+Math.round(0.5*(rw-3)),pr=r0+1+Math.round(clamp(posDepth(s,g)/D,0,1)*(rh-3)),px=ox+pc*cell,py=oy+pr*cell;
  out+='<g class="si-px'+(g.cur?' cur':'')+'" data-act="pos" data-v="'+posTarget(s,g)+'"><title>'+esc(posAria(g))+'</title><rect x="'+(px-cell/2)+'" y="'+(py-cell/2)+'" width="'+(cell*2)+'" height="'+(cell*2)+'" fill="transparent"/><rect x="'+(px+1.5)+'" y="'+(py+1.5)+'" width="'+(cell-3)+'" height="'+(cell-3)+'" fill="none" stroke="var(--ac)" stroke-width="1.5"/>'+(g.cur?'<rect x="'+(px-2.5)+'" y="'+(py-2.5)+'" width="'+(cell+5)+'" height="'+(cell+5)+'" fill="none" stroke="var(--ac)" stroke-width="1.5"/>':'')+'</g>';});
 /* the key under it, closer together where the drawing is narrow */
 var kx=w<320?[14,72,81,202,214]:[16,93,104,230,246];
 out+='<path d="M'+(ox+5)+' '+(h-25)+'L'+(ox+11)+' '+(h-19)+'L'+(ox+5)+' '+(h-13)+'L'+(ox-1)+' '+(h-19)+'Z" fill="var(--ac)"/><text x="'+(ox+kx[0])+'" y="'+(h-15)+'" font-size="10" font-family="var(--fnum)" fill="var(--tx2)" style="letter-spacing:.1em">SOURCE</text><circle cx="'+(ox+kx[1])+'" cy="'+(h-19)+'" r="5" fill="var(--wet)" stroke="var(--tx)" stroke-width="1.5"/><text x="'+(ox+kx[2])+'" y="'+(h-15)+'" font-size="10" font-family="var(--fnum)" fill="var(--tx2)" style="letter-spacing:.1em">LISTENER '+f1(distM(s))+' M</text>';
 if(CP)out+='<rect x="'+(ox+kx[3])+'" y="'+(h-23)+'" width="8" height="8" fill="none" stroke="var(--ac)" stroke-width="1.5"/><text x="'+(ox+kx[4])+'" y="'+(h-15)+'" font-size="10" font-family="var(--fnum)" fill="var(--tx2)" style="letter-spacing:.1em">CAPTURED</text>';
 return out+'</svg>';}

/* ---- helpers added for the twelve-direction page ---- */
function numCtl(s,k,cls,lab){return '<div class="nc '+(cls||'')+'" data-knob="'+k+'" data-h="1">'+knobHit(s,k)+roEl(s,k,'',true)+'<span class="nc-l">'+(lab||P[k].l)+ovrEl(s,k)+labBtns(s,k)+'</span></div>';}
/* a typed value for one band of the side being edited */
function bandInput(s,sp,i,cls){var v=curBands(s)[i],ed=Math.abs(v-sp.bands[i])>0.004;return '<input class="ro'+(ed?' ed':'')+(cls?' '+cls:'')+'" data-type="band" data-i="'+i+'" data-fid="bi-'+i+'" value="'+v.toFixed(2)+'" aria-label="'+bandLabel(s,i)+', seconds" spellcheck="false">';}
function bandInputs(s,sp,hz){var out='';for(var i=0;i<8;i++)out+='<div>'+bandInput(s,sp,i)+'<span>'+FREQ[i]+(i===7&&hz!==false?' Hz':'')+'</span></div>';return out;}
/* polar decay graph (Rotunda): band as spoke, time as radius */
function polarSVG(sysId,s,size,o){o=o||{};var sp=spOf(s),b=curBands(s),g=ghostBands(s),nat=sp.bands,c=size/2,r0=o.r0||190,r1=o.r1||280,ymax=niceMax(Math.max.apply(null,b.concat(nat,g||[]))*1.15);
 function R(v){return r0+(r1-r0)*v/ymax;}function ang(i){return (-90+i*45)*Math.PI/180;}function pt(i,v){var r=R(v),a=ang(i);return [c+r*Math.cos(a),c+r*Math.sin(a)];}
 function poly(arr){return arr.map(function(v,i){var p=pt(i,v);return (i?'L':'M')+p[0].toFixed(1)+' '+p[1].toFixed(1);}).join('')+'Z';}
 var out='<svg class="dg pol" width="'+size+'" height="'+size+'" viewBox="0 0 '+size+' '+size+'" data-decay="1" data-polar="1" data-cx="'+c+'" data-cy="'+c+'" data-r0="'+r0+'" data-r1="'+r1+'" data-ymax="'+ymax+'" data-w="'+size+'" role="group" aria-label="'+graphLabel(s)+' Drawn around the room: drag a point outward for a longer decay, or focus it and use the arrow keys.">';
 var stp=gridStep(ymax);
 var la=-67.5*Math.PI/180;for(var v=stp;v<=ymax+1e-6;v+=stp){out+='<circle class="gr" cx="'+c+'" cy="'+c+'" r="'+R(v).toFixed(1)+'"/><text x="'+(c+(R(v)+3)*Math.cos(la)).toFixed(1)+'" y="'+(c+(R(v)+3)*Math.sin(la)+3).toFixed(1)+'">'+(+v.toFixed(2))+TS+'s</text>';}
 for(var i=0;i<8;i++){var a=ang(i),p0=pt(i,0),p1=pt(i,ymax),rl=r1+24+6*Math.abs(Math.sin(2*a));out+='<line class="spk" x1="'+p0[0].toFixed(1)+'" y1="'+p0[1].toFixed(1)+'" x2="'+p1[0].toFixed(1)+'" y2="'+p1[1].toFixed(1)+'"/><text x="'+(c+rl*Math.cos(a)).toFixed(1)+'" y="'+(c+rl*Math.sin(a)+4).toFixed(1)+'" text-anchor="middle">'+FREQ[i]+(i===7?' Hz':'')+'</text>';}
 out+='<path class="dg-cap" d="'+poly(nat)+'"/>';
 if(g){out+='<path class="dg-gho" d="'+poly(g)+'"/>';for(i=0;i<8;i++){var gp=pt(i,g[i]);out+='<circle class="gnd" cx="'+gp[0].toFixed(1)+'" cy="'+gp[1].toFixed(1)+'" r="2.5"/>';}}
 out+='<path class="dg-cur" d="'+poly(b)+'"/>';
 for(i=0;i<8;i++){var p=pt(i,b[i]),ed=Math.abs(b[i]-nat[i])>0.004,a2=ang(i),rv=R(b[i])+20;
  out+='<circle class="nd'+(ed?' ed':'')+(i===s.lastBand?' cur':'')+'" data-node="'+i+'" data-fid="nd-'+i+'" tabindex="0" role="slider" '+nodeAria(s,i,b[i])+' cx="'+p[0].toFixed(1)+'" cy="'+p[1].toFixed(1)+'" r="6"/>';
  // on the level spokes a value outside its point runs into the band name, so it sits just inside
  // the point, between the two edges that meet there
  var lv=Math.abs(Math.cos(a2))>0.9,ri=Math.cos(a2)>0,vx=lv?p[0]+(ri?-11:11):c+rv*Math.cos(a2),vy=lv?p[1]+4:c+rv*Math.sin(a2)+4;
  out+='<text class="bv" x="'+vx.toFixed(1)+'" y="'+vy.toFixed(1)+'" text-anchor="'+(lv?(ri?'end':'start'):'middle')+'">'+b[i].toFixed(b[i]<1?2:1)+(ed?'*':'')+'</text>';}
 return out+sideCap(s,12,size-12)+'</svg>';}
/* ridge decay graph (Strata): one ridge per band, time runs sideways */
function ridgesSVG(s,w,h){var sp=spOf(s),b=curBands(s),g=ghostBands(s),nat=sp.bands,L=64,R=40,T=56,B=28,pw=w-L-R,ph=h-T-B,rh=ph/8,amp=rh*2.2,ymax=niceMax(Math.max.apply(null,b.concat(nat,g||[]))*1.15);
 function X(v){return L+pw*v/ymax;}
 var out='<svg class="dg rdg" width="'+w+'" height="'+h+'" viewBox="0 0 '+w+' '+h+'" data-decay="1" data-horiz="1" data-l="'+L+'" data-t="'+T+'" data-pw="'+pw+'" data-ph="'+ph+'" data-rh="'+rh.toFixed(2)+'" data-ymax="'+ymax+'" data-w="'+w+'" role="group" aria-label="'+graphLabel(s)+' One ridge per band: drag the foot of a ridge sideways, or focus it and use the arrow keys.">';
 var stp=gridStep(ymax);
 for(var v=0;v<=ymax+1e-6;v+=stp){var xx=X(v).toFixed(1);out+='<line class="gr" x1="'+xx+'" x2="'+xx+'" y1="'+(T+rh-amp).toFixed(1)+'" y2="'+(T+ph+6)+'"/><text x="'+xx+'" y="'+(h-8)+'" text-anchor="middle">'+(+v.toFixed(2))+(v===0?'':TS+'s')+'</text>';}
 var late='';
 for(var i=0;i<8;i++){var base=T+(i+1)*rh,top=base-amp,ed=Math.abs(b[i]-nat[i])>0.004,xb=X(b[i]).toFixed(1),bs=base.toFixed(1),tp=top.toFixed(1);
  out+='<path class="rg-f" style="fill:rgba(239,235,225,'+(0.12-i*0.013).toFixed(3)+')" d="M'+L+' '+tp+'L'+xb+' '+bs+'H'+(L+pw)+'V'+(T+ph)+'H'+L+'Z"/>';
  out+='<path class="rg-cap" d="M'+L+' '+tp+'L'+X(nat[i]).toFixed(1)+' '+bs+'"/>';
  if(g){var xg=X(g[i]).toFixed(1);out+='<path class="rg-g" d="M'+L+' '+tp+'L'+xg+' '+bs+'"/><circle class="gnd" cx="'+xg+'" cy="'+bs+'" r="2.5"/>';}
  out+='<path class="rg'+(ed?' ed':'')+'" d="M'+L+' '+tp+'L'+xb+' '+bs+'H'+(L+pw)+'"/>';
  late+='<text class="rl" x="'+(L-10)+'" y="'+(base+4).toFixed(1)+'" text-anchor="end">'+FREQ[i]+(i===7?' Hz':'')+'</text>';
  late+='<text class="rv" x="'+(+xb+11)+'" y="'+(base-7).toFixed(1)+'">'+b[i].toFixed(2)+(ed?'*':'')+'</text>';
  late+='<circle class="nd'+(ed?' ed':'')+(i===s.lastBand?' cur':'')+'" data-node="'+i+'" data-fid="nd-'+i+'" tabindex="0" role="slider" '+nodeAria(s,i,b[i])+' cx="'+xb+'" cy="'+bs+'" r="5.5"/>';}
 return out+late+sideCap(s,w-R,16,'end')+'</svg>';}
/* material palettes (Material): the room's surface sets the tokens */
var MAT={hall:{g:'#2A1F17',p:'#33271E',r:'#3F3128',ln:'#574538',tx:'#F3E9DB',tx2:'#B9A48F',ac:'#E0A458',onac:'#1C120A'},
 chapel:{g:'#D8D1C2',p:'#E8E3D7',r:'#CBC3B1',ln:'#B0A794',tx:'#262219',tx2:'#554E41',ac:'#854436',onac:'#FFFFFF',light:true},
 garage:{g:'#4C4F51',p:'#575A5D',r:'#65686B',ln:'#7E8184',tx:'#F2F2F0',tx2:'#D6D8D7',ac:'#FFD23F',onac:'#1A1A1A'},
 room:{g:'#1E2522',p:'#27302C',r:'#313B36',ln:'#44504A',tx:'#EDEFEA',tx2:'#A4ADA6',ac:'#F58C65',onac:'#1A0E08'},
 outdoor:{g:'#4C5C52',p:'#536358',r:'#617165',ln:'#829285',tx:'#F4F6EE',tx2:'#D9E0D3',ac:'#F7DC88',onac:'#241C05'},
 underground:{g:'#1C1715',p:'#26201D',r:'#312925',ln:'#4A3F39',tx:'#EFE6DC',tx2:'#B09F92',ac:'#E8913E',onac:'#1F0E03'},
 vehicle:{g:'#1B1F23',p:'#242A2F',r:'#2F363C',ln:'#465058',tx:'#EDF1F2',tx2:'#A6B1B6',ac:'#6FD3C6',onac:'#05201C'},
 user:{g:'#24262A',p:'#2C2F34',r:'#363A40',ln:'#4A4F57',tx:'#ECEDEF',tx2:'#A7ABB2',ac:'#8FB8DE',onac:'#0B1622'}};
/* a panel is the ground a shade darker, or lighter where the ground is light; --mk is the
   accent where it lies on a dark chip */
function matStyle(k){var m=MAT[k];return (m.light?'--sh:rgba(255,255,255,.4);--sh2:rgba(0,0,0,.1);--on:rgba(0,0,0,.08);--ed:rgba(0,0,0,.14);--mk:#E8A893;':'')+'--g:'+m.g+';--p:'+m.p+';--r:'+m.r+';--ln:'+m.ln+';--tx:'+m.tx+';--tx2:'+m.tx2+';--ac:'+m.ac+';--ac2:'+m.ac+';--onac:'+m.onac+';--num:'+m.tx+';--mtr:'+m.ac+';--focus:'+m.tx;}
var STYLE={material:function(s){return matStyle(spOf(s).kind);}};

/* shared pieces */
/* the listener handle moves two ways, so its value says both: how far, and where across */
function lisAria(s,m){return 'aria-label="Listener position. Up and down change the distance, left and right move it across the room, Home and End go nearest and farthest." aria-valuemin="0" aria-valuemax="100" aria-valuenow="'+Math.round(s.dist)+'" aria-valuetext="'+f1(m)+' metres from the front, '+fmt(s,'lx').toLowerCase();}
function wordmark(s,cls,inner,raw){return '<button class="wmb" data-act="skins" aria-expanded="'+s.skins+'" aria-label="Drenched, change the look, current '+esc(skinOf(s.skin).name)+'" title="Change the look"><span class="'+cls+'"'+(raw?' style="margin:0"':'')+'>'+inner+'</span></button>';}
function segMode(s){return '<div class="seg" role="group" aria-label="View"><button data-act="mode" data-v="studio" aria-pressed="'+(s.mode==='studio')+'">Studio</button><button data-act="mode" data-v="stage" aria-pressed="'+(s.mode==='stage')+'">Stage</button></div>';}
function segAB(s){return '<div class="seg" role="group" aria-label="Compare"><button data-act="slot" data-v="A" aria-pressed="'+(s.slot==='A')+'" aria-label="Snapshot A">A</button><button data-act="slot" data-v="B" aria-pressed="'+(s.slot==='B')+'" aria-label="Snapshot B">B</button></div>'+undoBtns(s)+bypassBtn(s);}
/* undo and redo stay focusable with nothing to do, so stepping back to the start with the keyboard keeps its place */
function undoBtn(s,act,l,icon){var w=s[act];return ' data-fid="'+act+'" aria-disabled="'+!w+'" aria-label="'+l+(w?': '+esc(w):'')+'">'+icon+'</button>';}
function undoPair(s){return '<button data-act="undo"'+undoBtn(s,'undo','Undo',ICON.undo)+'<button data-act="redo"'+undoBtn(s,'redo','Redo',ICON.redo);}
function undoBtns(s){return '<div class="seg und" role="group" aria-label="History">'+undoPair(s)+'</div>';}
/* Bypass sits beside A and B in every look and in Stage: the same segment, so each look dresses it */
function bypassBtn(s){return '<div class="seg byp"><button data-act="bypass" data-fid="bypass" aria-pressed="'+!!s.bypass+'">'+ICON.power+'<span>Bypass</span></button></div>';}
/* The strip's line: a note left by the last action, or else a line about the control under
   the pointer or the keyboard (s.peek, set by the page: a parameter, a point on the graph, a
   wet EQ band or a button), or else nothing. */
/* The tips: a short tour on first opening, and from Tips in the Spaces window or the ? key.
   Each points at a real control (sel, the first match outside the tour); one whose control the
   look or view lacks is left out, or shown at alt (another control, with its own words) when it
   has one. up: the control's parent is lit, the whole strip for its line. app: the words in the
   standalone app, where b speaks of a DAW. */
var TIPS=[
 {sel:'[role="region"][aria-label="Space"]',t:'The space',b:'The room you are hearing: its name, place and picture. Click the description to browse every space, or step through them with the arrows. Play beside them lets you hear it while your DAW is stopped. Drop a WAV, AIFF, FLAC or SOFA file on the window to load your own.',
  app:'The room you are hearing: its name, place and picture. Click the description to browse every space, or step through them with the arrows. Play beside them lets you hear it with a dry recording, and so does the space bar. Drop a WAV, AIFF, FLAC or SOFA file on the window to load your own.'},
 {sel:'[role="region"][aria-label="Decay"]',t:'The decay graph',b:'How long each octave band rings, 63 Hz to 8 kHz, as measured in the room. Drag a point to reshape it; hold Shift for fine steps. Unlink gives the left and right their own curves.'},
 {sel:'[role="region"][aria-label="Controls"]',t:'The main controls',b:'Mix, Decay, Pre-delay, Size, Brightness, Early/Late and Distance. Drag any of them, scroll over one with the mouse wheel or trackpad, or nudge one with the arrow keys once it has the keyboard; hold Shift for fine steps. A small dot beside a control means it differs from the captured space.'},
 {sel:'input.ro',t:'Type a value',b:'Click a value, or double-click its control, to type one, in whatever unit you think in: 800 ms, 1,5 s, 12k or off. Enter keeps it; Escape puts the old value back.'},
 {sel:'[data-act="freeze"]',t:'Freeze',b:'Holds the tail as it sounds now, for as long as it is on. Below the crossover it keeps fading, so the bass never builds up.'},
 {sel:'[data-act="bypass"]',t:'Bypass',b:'Plays only the dry sound, still in time, to compare with the reverb. It is the host\u2019s bypass switch too: either one turns it on and off.',app:'Plays only the dry sound, still in time, to compare with the reverb.'},
 {sel:'[data-act="slot"]',t:'A and B',b:'Two snapshots of every setting and the space. B starts as a copy of A, and changes go to whichever is selected, so switch between them to compare.'},
 {sel:'[data-act="lock"]',t:'Locks',b:'A new space brings its own decay and pre-delay. A lock holds your value through the change. Mix has one in every look; Stage view shows them all.'},
 {sel:'[data-act="adv"]',t:'All parameters',b:'Opens the deeper controls in place: the wet low and high cuts, width, ducking, mono below, living tail, reverse and gate, direct sound, cross-feed and Low CPU.'},
 {sel:'[data-act="eq"]',t:'Wet EQ and Waterfall',b:'Wet EQ shapes the reverb alone, up to twelve bands over its live spectrum. Waterfall shows the response you are hearing, measured. The Spaces window\u2019s tools hold the rest: Presets, Scenes, Describe a room, Capture a space, Reverb speakers and your own impulse responses.'},
 {sel:'.hint',up:true,t:'The strip',b:'This line describes whatever the pointer or the keyboard is on, with its value and the captured space\u2019s. A tag beside the control says the same after a moment; Help tags in the Spaces window turns the tags off. The In and Out meters hold their peaks, and a lamp lights at full scale.'},
 {sel:'.wmb[data-act="skins"]',t:'The look',b:'Click the Drenched name to choose one of twelve looks. Every value stays where it is. To see these tips again, press ? or open Tips in the Spaces window.',
  alt:{sel:'[data-act="adv"]',b:'This look has no Drenched name on screen: All parameters has a Look button, for one of twelve looks. Every value stays where it is. To see these tips again, press ? or open Tips in the Spaces window.'}}];
/* ---- help: the catalogue (help.js) applied to the control under the pointer or the keyboard.
   helpKey says which entry a peek (app.js peekOf) reads; helpFor fills it in from the state:
   the name, the live value, the captured one, and the sentence that fits the state. The same
   words go in the tag beside the control, the strip and the control's aria-describedby. ---- */
function helpKey(p){if(!p||p.band!=null||p.eq!=null)return null;
 if(p.act)return p.act==='toggle'?(p.k&&HELP[p.k]?p.k:null):HELP['act:'+p.act]?'act:'+p.act:null;
 return p.k&&HELP[p.k]?p.k:null;}
/* whether a button that stands for a state is on, from the state the page draws */
function helpOn(s,p){var a=p.act,k=p.k;if(!a)return TOGGLES.indexOf(k)>=0?s[k]>=0.5:null;
 if(a==='toggle')return k&&P[k]?s[k]>=0.5:null;if(a==='lock')return !!(k&&s.locks[k]);if(a==='bypass')return s.bypass;if(a==='freeze')return s.freeze;
 if(a==='gatesync')return gateSynced(s);if(a==='echosync')return echoSynced(s);if(a==='adv')return s.adv;if(a==='wetonly')return !!s.wetOnly;if(a==='listen')return listening(s);if(a==='appin')return !!s.app&&s.app.input!=='off';if(a==='dlink')return s.link;if(a==='helptags')return s.helpTags!==false;return null;}
function helpFor(s,p){var key=helpKey(p);if(!key)return null;var h=HELP[key],k=p.k,on=helpOn(s,p),name,val='',cap='',more=h.more||'';
 if(key.indexOf('act:')!==0){name=k==='decay'&&!s.link?sideName(s)+' decay':P[k].l;
  if(k==='preNote'||(k==='pre'&&preSynced(s))){h=HELP.preNote;more=h.more||'';name='Pre-delay';val=preNoteName(preNoteIdx(s));cap=', '+preSyncedText(s);}
  else if(k==='echoNote'||(k==='echoT'&&echoSynced(s))){h=HELP.echoNote;more=h.more||'';name='Echo time';val=preNoteName(s.echoNote);cap=', '+echoSyncedText(s);}
  else if(k==='gateNote'||(k==='gate'&&gateSynced(s))){h=HELP.gateNote;more=h.more||'';name='Gate';val=preNoteName(s.gateNote);cap=', '+gateSyncedText(s);}
  else{val=fmt(s,k);var nv=natV(s,k);if(nv!=null)cap=isOver(s,k)?', captured '+fmt(s,k,nv):', as captured';}
  if(k==='decay'&&!s.link)more=(more?more+' ':'')+'The other side shows faintly.';}
 else{name=p.act==='lock'?'Lock '+(k&&P[k]?P[k].l:''):h.n;if(on!=null)val=on?'On':'Off';if(p.act==='apptempo'&&s.tempo>0)val=bpmText(s.tempo);}
 var tip=h.v?(h.v[p.v]||h.tip||''):(on&&h.on?h.on:h.tip);
 return {key:key,n:name,val:val,cap:cap,tip:tip,more:more};}
function peekText(s,p){if(!p)return '';
 if(p.band!=null){var i=p.band,b=curBands(s)[i],nb=spOf(s).bands[i];return '<b>'+bandLabel(s,i)+' '+b.toFixed(2)+TS+'s</b>'+(Math.abs(b-nb)>0.004?', captured '+nb.toFixed(2)+TS+'s':', as captured')+'. Drag the point up or down, or use the arrow keys.';}
 if(p.eq!=null){var n=p.eq+1,sh=EQ_SHAPES[eqShape(s,p.eq)].toLowerCase();return '<b>Wet EQ band '+n+', '+sh+'.</b> Drag it to set the frequency and gain'+(sh==='bell'?'; the wheel, or Alt and a drag, sets Q':'')+'. Double-click returns it to 0 dB; S listens to it alone, Delete removes it.';}
 var h=helpFor(s,p);if(!h)return '';
 return '<b>'+esc(h.n)+'</b>'+(h.val?' <em>'+esc(h.val)+'</em>':'')+esc(h.cap)+'. '+esc(h.tip)+(h.more?' '+esc(h.more):'');}
function hintText(s){var t=s.note||peekText(s,s.peek)||'',key=textKey(t),open=!!t&&s.noteOpen===key;
 /* the strip has room for a line; when the note is longer, More (shown once the page is drawn
    and the note measured) opens all of it above the strip, for the keyboard and touch too */
 return '<div class="hint'+(open?' open':'')+(t?'':' empty')+'"'+'>'+t+'</div><button class="hint-more" data-act="note" data-v="'+key+'" data-fid="hint-more" aria-expanded="'+open+'"'+(open?'':' hidden')+'>'+(open?'Less':'More')+'<span class="vh"> of the note</span></button>'+licChip(s);}
function textKey(t){var h=5381;for(var i=0;i<t.length;i++)h=((h*33)^t.charCodeAt(i))>>>0;return h.toString(36);}
function days(n){return n+' day'+(n===1?'':'s');}
/* the trial, in the strip beside the hint until Drenched is activated */
function licChip(s){var L=s.licence;if(!L||L.state==='licensed')return '';
 if(L.state==='beta')return '<button class="licchip" data-act="report" title="Tell the developer what went wrong">Beta'+(s.bits===32?' \u00b7 32-bit':'')+'. <u>Report a bug</u></button>';
 return '<button class="licchip'+(L.state==='ended'?' end':'')+'" data-act="licence" aria-haspopup="dialog">'+(L.state==='ended'?'Trial ended, reverb muted. <u>Activate</u>':'Trial: '+days(L.daysLeft)+' left. <u>Activate</u>')+'</button>';}
function dbText(v){return v<=-60?'\u2212\u221e':v.toFixed(1).replace('-','\u2212');}
function meterPct(v){return clamp(1+v/60,0,1)*100;}
/* a stereo meter: a bar per side with a peak-hold mark, the peak in dBFS, and a lamp that
   lights when a side reaches full scale (the page moves the marks and the lamp in place, and
   barAt writes a bar's place as the browser does, so that a redraw finds it there already) */
function barAt(side,pct){return ' style="'+side+': '+pct.toFixed(0)+'%;"';}
function meterEl(n,lab,l,r){var h=function(k,v){var m=st.mh[k];return m&&m.v>v?m.v:v;},hl=h(n+'L',l),hr=h(n+'R',r),pk=Math.max(hl,hr),lit=Date.now()-(st.clip[n]||0)<2000;
 return '<div class="mm'+(lit?' clip':'')+'" data-mch="'+n+'" role="img" aria-label="'+lab+' '+dbText(pk).replace('\u2212','-')+' dB"><span class="mm-l">'+lab+'</span><span class="mm-t"><span class="mm-b"><i data-m="'+n+'L"'+barAt('width',meterPct(l))+'></i><b data-mp="'+n+'L"'+barAt('left',meterPct(hl))+'></b></span><span class="mm-b"><i data-m="'+n+'R"'+barAt('width',meterPct(r))+'></i><b data-mp="'+n+'R"'+barAt('left',meterPct(hr))+'></b></span></span><em data-mt="'+n+'">'+dbText(pk)+'</em><u class="mm-c" title="Reached full scale"></u></div>';}
function meters(){return loadChip()+meterEl('in','In',st.inL,st.inR)+meterEl('out','Out',st.outL,st.outR);}
/* ---- the CPU readout: what this Drenched costs, from the plugin's own timing of every
   block. State is carried by words and shape (a dashed outline near the limit, a solid
   block once blocks ran late); colour only reinforces. It warns, never changes anything,
   and "ran late" stays until the person clears it. ---- */
function loadState(s){var c=s.load;if(!c)return 'unknown';if(c.paused)return 'paused';if(s.loadOver)return 'over';if(!c.valid)return 'unknown';if(s.loadNear)return 'near';return 'normal';}
function loadWords(s){var c=s.load,k=loadState(s),pc=function(v){return Math.round(v)+'%';};
 if(k==='paused')return 'Paused for bounce';if(k==='unknown')return 'CPU \u2013';
 if(k==='over')return 'Ran late '+s.loadOver+(s.loadOver===1?' time':' times')+'. Clear';
 if(k==='near')return 'Near limit, '+pc(c.worst);
 return 'CPU '+pc(c.mean);}
function loadChip(){var k=loadState(st),t=loadWords(st);
 return k==='over'?'<button class="ld ld-over" data-ld="1" data-act="loadclear" aria-label="Drenched ran late '+st.loadOver+' times. Clear">'+t+'</button>'
  :'<span class="ld ld-'+k+'" data-ld="1" role="img" aria-label="'+(k==='normal'?'This Drenched uses '+Math.round(st.load.mean)+'% of each block':t.replace('\u2013','unknown'))+'">'+t+'</span>';}
/* What the plugin's timing says: near the limit when the worst block in a thousand passes
   half the deadline or a block ran late in the last 10 s; ran late, latched, at 80% or three
   late blocks in 10 s. Near clears after 5 s back under 35%. */
function noteLoad(s,c,now){if(!c||typeof c!=='object')return;
 s.load={mean:+c.mean||0,worst:+c.worst||0,overruns:+c.overruns||0,paused:!!c.paused,valid:!!c.valid};
 if(s.load.paused||!s.load.valid)return;
 s.loadLog.push([now,s.load.overruns]);while(s.loadLog.length&&now-s.loadLog[0][0]>10000)s.loadLog.shift();
 var late=s.load.overruns-s.loadLog[0][1];
 if(s.load.worst>=80||late>=3)s.loadOver=Math.max(s.loadOver,late,1);
 if(s.load.worst>=50||late>=1)s.loadNear=now;else if(s.loadNear&&s.load.worst<35&&now-s.loadNear>5000)s.loadNear=0;}
/* ---- the space browser: search, kinds, Similar, and the tools in a strip of their own ---- */
/* The kinds the browser filters by. A recorded space goes under its own kind (a garage is
   listed as industrial, which is what the warehouses and stairwells are), the modelled ones
   and a loaded impulse response get a group each, so every space is in exactly one and the
   counts add up. */
var BRW_KINDS=[['all','All'],['fav','Favourites'],['recent','Recent'],['hall','Halls'],['chapel','Churches'],['room','Rooms'],['garage','Industrial'],['outdoor','Outdoors'],['underground','Underground'],['vehicle','Vehicles'],['modelled','Modelled'],['algorithm','Algorithms'],['user','Your IR']];
/* the spaces the person starred, by id, kept per computer; their own file and a described room have no lasting id */
function canStar(sp){return sp.kind!=='user'&&!sp.described;}
function isFav(s,sp){return canStar(sp)&&(s.favs||[]).indexOf(sp.id)>=0;}
/* the place of a space among those used lately, 0 the latest, or -1 */
function recentAt(s,sp){return canStar(sp)?(s.recent||[]).indexOf(sp.id):-1;}
var STAR_ICON='<svg width="14" height="14" viewBox="0 0 16 16" aria-hidden="true"><path d="M8 1.8l1.9 4 4.4.6-3.2 3 .8 4.4L8 11.7l-3.9 2.1.8-4.4-3.2-3 4.4-.6z" stroke="currentColor" stroke-width="1.2" stroke-linejoin="round"/></svg>';
function brwKind(sp){return sp.kind==='user'?'user':sp.recorded?sp.kind:sp.algorithm?'algorithm':'modelled';}
/* words a search finds a space by, beyond what its row says */
var BRW_WORDS={hall:'hall',chapel:'church chapel cathedral',garage:'industrial garage car park concrete',room:'room',outdoor:'outdoor outdoors open air courtyard gorge',underground:'underground tunnel mine cave kiln',vehicle:'vehicle vehicles transport',user:'your own impulse response file'};
/* The words that describe a space, each a button above the list. How long, how dark and how big come
   from its own decay and size, so a space published later or an impulse response of your own has them
   too; what it is made of comes from its description, where that says or where the age and kind of the
   building do. An algorithm is no place, so it has no size. o: words that rule one another out. */
var lowDecay=function(b){var n=0,d=0;for(var i=0;i<2;i++)if(b[i]<20){n++;d+=b[i];}return n?2*d/n/(b[3]+b[4]):0;};
var madeOf=function(re){return function(sp){return re.test(sp.name+' '+sp.place+' '+sp.mat);};};
var DESCRIBE_WORDS=[
 {id:'short',l:'Short',o:'len',t:'Dies away in under a second',is:function(sp){return decayOf(sp.bands)<1;}},
 {id:'long',l:'Long',o:'len',t:'Takes 2.5 seconds or more to die away',is:function(sp){return decayOf(sp.bands)>=2.5;}},
 {id:'dark',l:'Dark',o:'tone',t:'The high notes die away much sooner than the middle ones',is:function(sp){return tiltOf(sp.bands)<=-0.7;}},
 {id:'bright',l:'Bright',o:'tone',t:'The high notes last nearly as long as the middle ones',is:function(sp){return tiltOf(sp.bands)>=-0.3;}},
 {id:'boomy',l:'Boomy',t:'The low notes last much longer than the middle ones',is:function(sp){return lowDecay(sp.bands)>=1.6;}},
 {id:'small',l:'Small',o:'size',t:'Under 300 cubic metres, such as a living room or a cellar',is:function(sp){return !sp.algorithm&&cubic(sp)<300;}},
 {id:'big',l:'Big',o:'size',t:'8,000 cubic metres or more, such as a cathedral',is:function(sp){return !sp.algorithm&&cubic(sp)>=8000;}},
 {id:'stone',l:'Stone',t:'Stone walls, or cut into rock',is:madeOf(/\b(stone|limestone|marble|gothic|romanesque|medieval|cathedral|crypt|tomb|gorge|mine)\b/i)},
 {id:'wood',l:'Wood',t:'Wooden walls, floor, roof or seats',is:madeOf(/\b(wood|wooden|wood-panelled|timber|oak|boards|floorboards|panelling)\b/i)},
 {id:'brick',l:'Brick',t:'Brick walls',is:madeOf(/\bbricks?\b/i)},
 {id:'concrete',l:'Concrete',t:'Concrete walls, floor or stairs',is:madeOf(/\bconcrete\b/i)},
 {id:'metal',l:'Metal',t:'Steel or iron',is:madeOf(/\b(steel|iron|metal)\b/i)},
 {id:'tiled',l:'Tiled',t:'Tiled walls or floor',is:madeOf(/\b(tiled|tiles)\b/i)}];
function wordsOf(sp){return sp.missing?[]:DESCRIBE_WORDS.filter(function(w){return w.is(sp);}).map(function(w){return w.id;});}
function hasWords(sp,ids){var has=wordsOf(sp);return ids.every(function(id){return has.indexOf(id)>=0;});}
/* the chosen words after a click on one: off if it was on, and on in place of what it rules out */
function brwWordNext(now,id){if(now.indexOf(id)>=0)return now.filter(function(x){return x!==id;});
 var o={};DESCRIBE_WORDS.forEach(function(w){o[w.id]=w.o;});return now.filter(function(x){return !o[id]||o[x]!==o[id];}).concat(id);}
function brwText(sp){return (sp.name+' '+sp.place+' '+sp.mat+' '+sp.rec+' '+sp.date+' '+sp.no+' '+(BRW_WORDS[sp.kind]||'')+' '+(sp.recorded?'recorded':sp.kind==='user'?'':sp.algorithm?'algorithm algorithmic plate synthetic':'modelled')+(sp.described?' described words photograph':'')+(sp.spatial?' spot mics b-format ambisonic':'')+(aroundOf(sp)?' look around 360 view panorama':'')+' '+(sp.words||'')+' '+wordsOf(sp).join(' ')).toLowerCase();}
function brwMatch(sp,q){var t=brwText(sp),w=q.toLowerCase().split(/\s+/);for(var i=0;i<w.length;i++)if(w[i]&&t.indexOf(w[i])<0)return false;return true;}
/* How far apart two spaces sound, for the Similar ordering. Each octave band's decay is
   compared on a log scale, so 1 s against 2 s counts as much as 4 s against 8 s, and the mid
   bands from 250 Hz to 2 kHz count double because they carry most of a reverb's character; a
   band at the 20 s ceiling is one the measurement could not resolve, so it is left out. Then
   the volume, also on a log scale but at a low weight (the size shows in the echo density and
   the sense of distance, far less than the decay does), and the spectral tilt, 4 and 8 kHz
   against 500 Hz and 1 kHz, so a dark room and a bright one of the same length stay apart. */
var SIM_W=[1,1,2,2,2,2,1,1],SIM_VOL=0.05,SIM_TILT=0.35;
function tiltOf(b){return Math.log((b[6]+b[7])/(b[3]+b[4]));}
function cubic(sp){return sp.W*sp.D*sp.H;}
function spaceDistance(a,b){var d=0,w=0;for(var i=0;i<8;i++){if(a.bands[i]>=20||b.bands[i]>=20)continue;var x=Math.log(a.bands[i]/b.bands[i]);d+=SIM_W[i]*x*x;w+=SIM_W[i];}
 var v=Math.log(cubic(a)/cubic(b)),t=tiltOf(a.bands)-tiltOf(b.bands);return Math.sqrt((w?d/w:0)+SIM_VOL*v*v+SIM_TILT*t*t);}
/* a few plain words on how b differs from a: length first, then tone, then size */
function similarWhy(a,b){var out=[],r=Math.log(decayOf(b.bands)/decayOf(a.bands)),t=tiltOf(b.bands)-tiltOf(a.bands),v=Math.log(cubic(b)/cubic(a)),ar=Math.abs(r),at=Math.abs(t),av=Math.abs(v);
 if(ar>=0.08)out.push((ar<0.3?'a little ':ar<0.8?'':'much ')+(r>0?'longer':'shorter'));
 if(at>=0.12)out.push((at<0.4?'a little ':'')+(t<0?'darker':'brighter'));
 if(av>=0.5)out.push((av<1.5?'':'much ')+(v>0?'bigger':'smaller'));
 var s=out.length?out.join(', '):'much the same';return s.charAt(0).toUpperCase()+s.slice(1);}
/* the headings that order the list, and what each goes by */
var BRW_SORTS={rt:function(sp){return decayOf(sp.bands);},vol:cubic};
/* a heading: up (shortest or smallest first), then down, then library order again */
function brwSortNext(now,k){return now===k?k+'-':now===k+'-'?'':k;}
function brwSortBtn(s,k,l,up,down){var on=(s.brwSort||'').replace('-','')===k,dn=s.brwSort===k+'-';
 return '<button data-act="brwsort" data-v="'+k+'" aria-pressed="'+on+'" aria-label="Order by '+l+(on?', '+(dn?down:up)+' first':'')+'" title="'+(on?(dn?'Back to the usual order':down.charAt(0).toUpperCase()+down.slice(1)+' first'):up.charAt(0).toUpperCase()+up.slice(1)+' first')+'">'+l+(on?'<i>'+(dn?'\u25BE':'\u25B4')+'</i>':'')+'</button>';}
/* the rows the browser shows: the search, the words and the kind applied, in library order (Recent: the
   latest used first) or by a heading's, or by distance from the reference space when Similar is
   on, the reference itself left out */
function browseResults(s){var q=(s.brwQ||'').trim(),kind=s.brwKind||'all',ref=s.brwSim!=null&&SPACES[s.brwSim]?SPACES[s.brwSim]:null,rows=[],counts={},picked=s.brwWords||[],words={};
 SPACES.forEach(function(sp,i){if(ref&&i===s.brwSim)return;if(q&&!brwMatch(sp,q))return;rows.push({i:i,sp:sp,k:brwKind(sp),d:ref?spaceDistance(ref,sp):0});});
 var ofKind=function(r){return kind==='all'||(kind==='fav'?isFav(s,r.sp):kind==='recent'?recentAt(s,r.sp)>=0:r.k===kind);};
 // how many a click on each word would leave
 var here=rows.filter(ofKind);DESCRIBE_WORDS.forEach(function(w){var then=picked.indexOf(w.id)>=0?picked:brwWordNext(picked,w.id);words[w.id]=here.filter(function(r){return hasWords(r.sp,then);}).length;});
 if(picked.length)rows=rows.filter(function(r){return hasWords(r.sp,picked);});
 if(ref)rows.sort(function(a,b){return a.d-b.d;});
 else{var by=BRW_SORTS[(s.brwSort||'').replace('-','')],way=/-$/.test(s.brwSort||'')?-1:1;if(by)rows.sort(function(a,b){return way*(by(a.sp)-by(b.sp))||a.i-b.i;});}
 rows.forEach(function(r){counts[r.k]=(counts[r.k]||0)+1;if(isFav(s,r.sp))counts.fav=(counts.fav||0)+1;if(recentAt(s,r.sp)>=0)counts.recent=(counts.recent||0)+1;});counts.all=rows.length;
 rows=rows.filter(ofKind);
 var latest=kind==='recent'&&!ref&&!s.brwSort;if(latest)rows.sort(function(a,b){return recentAt(s,a.sp)-recentAt(s,b.sp);});
 return {rows:rows,counts:counts,words:words,ref:ref,latest:latest};}
/* decay by band at a glance: eight bars on a log scale from 0.25 s to 16 s, so a dark room
   slopes down to the right and a bright one stays level */
function sparkSVG(b){var out='<svg class="brw-spk" width="47" height="22" viewBox="0 0 47 22" aria-hidden="true">';for(var i=0;i<8;i++){var h=Math.max(1.5,clamp(Math.log(b[i]/0.25)/Math.log(64),0,1)*22);out+='<rect x="'+(i*6)+'" y="'+(22-h).toFixed(1)+'" width="5" height="'+h.toFixed(1)+'"/>';}return out+'</svg>';}
/* The recorded spaces published since this build: searched as the list is, each with its size
   and a Download button (or how its download is going). Once one arrives it joins the list. */
function newerRec(o){var k=KINDS[o.kind]?o.kind:'hall';return {id:String(o.id),name:String(o.name),place:String(o.place||''),mat:String(o.mat||''),rec:String(o.rec||''),date:String(o.date||''),no:String(o.no||'Recorded'),kind:k,img:KINDS[o.img]?o.img:k,pic:picOf(o),
 W:+o.W||14,D:+o.D||20,H:+o.H||8,bands:(o.bands||[2,2,2,2,2,2,2,2]).map(function(b){return clamp(+b||1,0.1,20);}),licence:String(o.licence||''),recorded:true,spatial:!!o.spatial,words:'new download',
 bytes:+o.bytes||0,going:!!o.going,done:+o.done||0,error:o.error?String(o.error):''};}
function newerAll(s){var x=s.newer;return x&&Array.isArray(x.spaces)?x.spaces.filter(function(o){return o&&o.id&&o.name;}).map(newerRec):[];}
function newerFound(s){var q=(s.brwQ||'').trim();return newerAll(s).filter(function(r){return (!q||brwMatch(r,q))&&hasWords(r,s.brwWords||[]);});}
/* the ones of the kind being looked at; the lists that aren't a kind of place (Favourites, Modelled) are of what is here */
function newerList(s){var kind=s.brwKind||'all';return newerFound(s).filter(function(r){return kind==='all'||r.kind===kind;});}
function newerHTML(s){var list=newerList(s);if(!list.length)return '';
 return '<div class="brw-new" role="group" aria-label="Published since this version"><div class="brw-newh">'+list.length+(list.length===1?' space':' spaces')+' published since this version, free to download</div>'+list.map(function(r){
  var act=r.going?'<span class="brw-dlst" role="status">'+Math.floor(100*r.done/Math.max(1,r.bytes))+'%</span>'
   :'<button class="brw-dlb" data-act="brwget" data-v="'+esc(r.id)+'"'+(r.error?' title="'+esc(r.error)+'"':'')+' aria-label="'+(r.error?'Try again to download ':'Download ')+esc(r.name)+'">'+(r.error?'Try again':'Download')+'</button>';
  return '<div class="brw-row brw-dl"><span class="brw-ph"><i class="'+phc(r)+'"></i></span><span class="brw-nm"><b>'+esc(r.name)+'</b><small>'+esc(r.error?r.error:r.place)+(r.spatial?' \u00b7 Spot mics':'')+'</small></span>'+
   '<span class="brw-rt">'+f1(decayOf(r.bands))+' s</span><span class="brw-vol">'+spaceMB(r.bytes)+'</span>'+act+'</div>';}).join('')+'</div>';}
function spaceMB(b){return (Math.max(0.1,(+b||0)/1e6)).toFixed(1)+' MB';}
/* where the plugin's recordings and pictures are files (a Mac) and some have gone; st.gone says so */
var GONE='Some of Drenched\u2019s recordings and pictures are missing from this computer. Install Drenched again to get them back.';
function browserHTML(s){var mi=morphOf(s),R=browseResults(s),n=R.rows.length,cur=clamp(s.brwCur||0,0,Math.max(0,n-1)),q=s.brwQ||'',user=SPACES.length>USER,
  found=newerFound(s),fresh=newerList(s).length,cars=function(x){return x.recorded&&x.kind==='vehicle';},vehicles=SPACES.some(cars)||newerAll(s).some(cars);
 // a kind with nothing here says how many there are to download. No vehicle is built in, so that kind waits for one of either
 var chips=BRW_KINDS.map(function(k){var c=R.counts[k[0]]||0,get=c?0:found.filter(function(r){return r.kind===k[0];}).length;if(k[0]==='user'&&!user||k[0]==='vehicle'&&!vehicles)return '';
  return '<button data-act="brwkind" data-v="'+k[0]+'" aria-pressed="'+((s.brwKind||'all')===k[0])+'"'+(get?' aria-label="'+k[1]+', '+get+' to download"':'')+'>'+k[1]+(k[0]==='user'?'':'<em>'+(get?'\u2193'+get:c)+'</em>')+'</button>';}).join('');
 // the words, those of the space that plays marked, so one click finds others like it
 var picked=s.brwWords||[],mine=wordsOf(spOf(s)),now=titleOf(spOf(s)),wordb=DESCRIBE_WORDS.map(function(w){var on=picked.indexOf(w.id)>=0,me=mine.indexOf(w.id)>=0,c=R.words[w.id];
  return '<button data-act="brwword" data-v="'+w.id+'" aria-pressed="'+on+'"'+(me?' class="me"':'')+(c||on?'':' disabled')+' title="'+esc(w.t+(me?'. So does '+now:''))+'">'+w.l+'<em>'+c+'</em></button>';}).join('');
 var rows=R.rows.map(function(r,j){var x=r.sp,on=r.i===s.sp,key=j===cur,hears=on&&listening(s);
  return '<div class="brw-row'+(on?' on':'')+(key?' key':'')+(aroundOf(x)?' lkr':'')+'"><button class="brw-pick" role="option" tabindex="-1" id="brw-r'+j+'" aria-selected="'+key+'" aria-current="'+on+'" data-act="pick" data-v="'+r.i+'"><span class="brw-ph"><i class="'+phc(x)+'"></i></span>'+
   '<span class="brw-nm"><b>'+esc(x.name)+'</b><small>'+esc(x.place)+(x.room&&roomSpaces(x).length>1?' \u00b7 one of '+roomSpaces(x).length+' recordings of this room':'')+(x.spatial?' \u00b7 Spot mics':'')+(r.i===mi?' \u00b7 Morph space':'')+'</small></span>'+(R.ref?'<span class="brw-why">'+similarWhy(R.ref,x)+'</span>':'')+
   '<span class="brw-rt">'+f1(decayOf(x.bands))+' s</span><span class="brw-vol">'+vol(x)+'</span>'+sparkSVG(x.bands)+'</button>'+
   (x.missing?'':'<button class="brw-play" data-act="brwplay" data-v="'+r.i+'" tabindex="-1" aria-pressed="'+hears+'" aria-label="Listen to '+esc(x.name)+'" title="'+(hears?'Stop the test sound':on?'Play the test sound through it':'Choose this space and play the test sound through it')+'">'+(hears?ICON.stop:ICON.play)+'</button>')+
   (aroundOf(x)?'<button class="brw-look" data-act="look" data-v="'+r.i+'" tabindex="-1" aria-haspopup="dialog" aria-label="360\u00b0, look around '+esc(x.name)+'" title="Look around this room">'+ICON.look+'360\u00b0</button>':'')+
   (canStar(x)?'<button class="brw-sim brw-fav" data-act="brwfav" data-v="'+r.i+'" tabindex="-1" aria-pressed="'+isFav(s,x)+'" aria-label="Favourite '+esc(x.name)+'" title="'+(isFav(s,x)?'Remove from Favourites':'Add to Favourites')+'">'+STAR_ICON+'</button>':'<span class="brw-mor-gap" aria-hidden="true"></span>')+
   '<button class="brw-sim" data-act="brwsim" data-v="'+r.i+'" tabindex="-1" aria-label="Spaces that sound like '+esc(x.name)+'" title="Spaces that sound like this one">\u2248</button>'+
   (canMorphTo(s,r.i)?'<button class="brw-sim brw-mor" data-act="brwmorph" data-v="'+r.i+'" tabindex="-1" aria-pressed="'+(r.i===mi)+'" aria-label="'+(r.i===mi?'Stop morphing to ':'Morph to ')+esc(x.name)+'" title="'+(r.i===mi?'The morph space. Click to morph to none':'Morph to this space')+'">'+MORPH_ICON+'</button>':'<span class="brw-mor-gap" aria-hidden="true"></span>')+'</div>';}).join('');
 if(!n)rows='<div class="brw-empty">'+(fresh?'None of these is installed yet. '+(fresh===1?'The one below is':'The '+fresh+' below are')+' free to download.':q?'Nothing matches \u201c'+esc(q)+'\u201d. Try a place, a kind such as church, a word such as dark or stone, or a microphone such as ORTF.':s.brwKind==='fav'&&!(s.favs||[]).length?'No favourites yet. Click the star at the end of a space, or press '+(/Mac/.test(navigator.platform||'')?'Cmd':'Ctrl')+'+D on it.':s.brwKind==='recent'&&!(s.recent||[]).length?'No recent spaces yet. The ones you use are listed here, the latest first, in every project.':picked.length?'Nothing here has '+(picked.length>1?'all those words':'that word')+'.':'Nothing of this kind'+(R.ref?' sounds like '+esc(R.ref.name)+'.':' is here.'))+'<br><button data-act="brwclear">Show every space</button></div>';
 var simb=R.ref?'<button class="brw-simb" data-act="brwsim" data-v="off" aria-pressed="true" title="Back to the whole list">Sounding like '+esc(R.ref.name)+'</button>'
  :'<button class="brw-simb" data-act="brwsim" data-v="'+s.sp+'" aria-pressed="false" title="Order the list by how close each space sounds to '+esc(spOf(s).name)+'">Similar to this space</button>';
 var tool=function(act,cls,l,sm){return '<button data-act="'+act+'" class="'+cls+'"><b>'+l+'</b><small>'+sm+'</small></button>';};
 var lost=spOf(s)&&spOf(s).missing?spOf(s):null,views=aroundRooms(s).length;
 var tools=(lost?tool('findir','mload','Find '+esc(lost.name)+'\u2026','Keeps your settings'):'')+tool('presets','mprs','Presets\u2026','Save and load sounds')+tool('irs','mload','Your own IRs\u2026','Browse, or load a file')+tool('describe','mdesc','Describe a room\u2026',DESCRIBED>=0?esc(SPACES[DESCRIBED].name):'Words, or a photograph')+tool('capture','mcap','Capture a space\u2026','With a sweep or clap')+tool('speakers','mspk','Reverb speakers\u2026','Level and delay each')+
  tool('eq','meq','Wet EQ\u2026',eqFlat(s)?'Twelve bands, flat':eqUsed(s)+(eqUsed(s)===1?' band':' bands')+' in use')+tool('wf','mwf','Waterfall\u2026','Decay and spectrum')+tool('scenes','mscn','Scenes\u2026',s.scenes&&s.scenes.length?s.scenes.length+' stored':'For each shot')+
  (views?tool('look','mlook','Look around\u2026',views+(views===1?' room':' rooms')+' in 360\u00b0'):'')+
  (LIBRARY.length?tool('credits','mcred','Recording credits\u2026',LIBRARY.length+' recorded'):'')+tool('news','mnws'+(s.latest||newsAfter(s.newsSeen)?' mnew':''),'What\u2019s new\u2026',s.latest?'Drenched '+esc(s.latest.version)+' is out':newsAfter(s.newsSeen)?newsAfter(s.newsSeen)+' to see':s.about&&s.about.version?'In Drenched '+esc(s.about.version):'What changed')+tool('report','mrep','Report a bug\u2026','Send what went wrong')+tool('tips','mtips','Tips\u2026','A tour of the screen')+'<button data-act="helptags" class="mhelp" aria-pressed="'+(s.helpTags!==false)+'"><b>Help tags</b><small>'+(s.helpTags!==false?((s.tipsHidden||[]).length?'On, '+(s.tipsHidden||[]).length+' hidden by you':'On, for each control'):'Off, but for the strip')+'</small></button>'+((s.tipsHidden||[]).length?tool('tipsshow','mhelp mshow','Show hidden tips',(s.tipsHidden||[]).length===1?'Bring back the one you hid':'Bring back the '+(s.tipsHidden||[]).length+' you hid'):'')+(s.licence&&s.licence.state==='beta'?'':tool('licence','mlic','Licence\u2026',s.licence&&s.licence.state==='licensed'?'Activated':s.licence&&s.licence.state==='ended'?'Trial ended':'Trial'));
 return '<div class="cap brw'+(R.ref?' sim':'')+(fresh&&!n?' only-new':'')+'" role="dialog" aria-modal="true" aria-labelledby="brw-h" tabindex="-1" data-fid="dlg-brw"><div class="cbox"><div class="chd"><h2 id="brw-h">Spaces</h2><span class="brw-n'+(s.brwMsg||s.gone?' bad':'')+'">'+(s.brwMsg?esc(s.brwMsg):s.gone?esc(GONE):SPACES.length+' to choose from. Type to search, the arrow keys move, Enter picks, '+(/Mac/.test(navigator.platform||'')?'Cmd':'Ctrl')+' with Enter plays the highlighted space, and Shift with Enter lists the ones that sound like it.')+'</span><button class="cx" data-act="browse" aria-label="Close">Close</button></div>'+
  '<div class="brw-top"><input id="brw-q" data-fid="brw-q" type="text" value="'+esc(q)+'" placeholder="Search by name, place, sound or microphone" autocomplete="off" spellcheck="false" role="combobox" aria-label="Search the spaces" aria-autocomplete="list" aria-expanded="true" aria-controls="brw-list"'+(n?' aria-activedescendant="brw-r'+cur+'"':'')+'>'+simb+'<button class="brw-simb" data-act="brwlvl" aria-pressed="'+(s.lvl>0)+'" title="Plays every space about equally loud, to compare them fairly">Level match</button><label class="brw-snd" title="A dry recording for the play buttons'+forApp(', heard while your DAW is stopped','')+'">Test sound<select data-fid="brw-snd" data-snd="1">'+soundOptions(s)+'</select></label></div>'+
  '<div class="brw-kinds" role="group" aria-label="Kind">'+chips+'</div>'+
  '<div class="brw-kinds brw-words" role="group" aria-label="Words that describe the space">'+wordb+'</div>'+
  '<div class="brw-hd"'+(R.ref?' aria-hidden="true"':'')+'><span>'+(R.ref?'Closest first':R.latest?'Latest first':'Space')+'</span>'+(R.ref?'<span>Next to '+esc(R.ref.name)+'</span><span>RT60</span><span>Volume</span>':'<span>'+brwSortBtn(s,'rt','RT60','shortest','longest')+'</span><span>'+brwSortBtn(s,'vol','Volume','smallest','biggest')+'</span>')+'<span>By band</span></div>'+
  '<div class="brw-lists"><div class="brw-list" id="brw-list" role="listbox" aria-label="Spaces" tabindex="-1">'+rows+'</div>'+newerHTML(s)+'</div>'+
  '<div class="brw-tools">'+tools+'</div></div></div>';}
/* the rows of All parameters by group, under the headings the user guide gives them. Every row is in
   one group; dens stands for the last row, which reads Early pattern while a recorded space plays. */
var ADV_GROUPS={room:['decay','pre','size','bright','el','dist','lx','sx'],tail:['xover','living','move','moveRate','shim','morph','dens'],
 envelope:['preSync','rev','gate','attack'],direct:['dLvl','dDel','dCol'],stereo:['width','cloud','xfeed','mono'],
 output:['output','locut','hicut','duck','duckRet','duckFoc','thingAmt','deEss','drive','echo','echoT','cpu']};
function advShown(s,k){var g=ADV_GROUPS[s.advGroup];return !g||g.indexOf(k==='diff'?'living':k)>=0;}
function advGroups(s){var on=ADV_GROUPS[s.advGroup]?s.advGroup:'all';return '<span class="ph-g" role="group" aria-label="Show">'+['all'].concat(Object.keys(ADV_GROUPS)).map(function(g){
 return '<button data-act="advgroup" data-v="'+g+'" aria-pressed="'+(g===on)+'">'+g.charAt(0).toUpperCase()+g.slice(1)+'</button>';}).join('')+wetBtn(s)+'</span>';}
function advRows(s){
 var shown=function(k){return advShown(s,k);};
 var deepRow=function(k){if(TOGGLES.indexOf(k)>=0)return '<div class="row"><span>'+P[k].l+'</span><button class="tg" data-act="toggle" data-k="'+k+'" aria-pressed="'+(s[k]>=0.5)+'">'+fmt(s,k)+'</button></div>';return '<div class="row"><span>'+(k==='thingAmt'?P.thing.l:P[k].l)+'</span>'+roEl(s,k)+'</div>';};
 return '<div class="ph"><span class="lbl">All parameters</span>'+advGroups(s)+'<span class="ph-r"><button data-act="skins" aria-expanded="'+s.skins+'">Look: '+esc(skinOf(s.skin).name)+'</button><button data-act="adv" aria-label="Close all parameters">Close</button></span></div>'+MAIN.filter(shown).map(function(k){return '<div class="row"><span>'+P[k].l+'</span>'+roEl(s,k)+(k==='decay'?beatsBtn():'')+'</div>';}).join('')+deepOf(s).filter(shown).map(deepRow).join('')+(!shown('dens')?'':isAlgorithm(s)?deepRow('dens'):'<div class="row"><span>Early pattern</span><em>As captured</em></div>');}
/* An algorithm has no recorded tail to blend with, so its character rows take the living tail's
   row and the early pattern's: the panel keeps its length. */
function isAlgorithm(s){var sp=spOf(s);return !!(sp&&sp.algorithm);}
function deepOf(s){return isAlgorithm(s)?DEEP.map(function(k){return k==='living'?'diff':k;}):DEEP;}
function prevNext(s){return '<button class="ib" data-act="prev" aria-label="Previous space">'+ICON.prev+'</button><button class="ib" data-act="next" aria-label="Next space">'+ICON.next+'</button>'+listenBtn(s,'ib')+lookBtn(s,'ib');}
/* ---- Through: what the sound comes out of, or what stands in its way, before the space hears it. In the
   order of the plugin's parameter (playedThrough::names in Parameters.h), which knows a thing by its
   place: its name, its picture, what it is, and the words at the two ends of its amount. ---- */
var THINGS=[['Off'],
 ['Telephone','telephone','The earpiece of an old telephone: the middle of a voice, and nothing above it.'],
 ['Mobile phone','mobile','A mobile phone on its loudspeaker, thin and bright, with no bottom at all.'],
 ['Intercom','intercom','The intercom beside a front door, boxy, with a ring in the middle.'],
 ['Walkie-talkie','walkie','A hand-held radio, squeezed flat and pushed until it rasps.'],
 ['Pocket radio','pocketradio','A small plastic radio on medium wave, on the kitchen windowsill.'],
 ['Valve radio','valveradio','A wooden wireless, which hums along with the bass and rounds off the top.'],
 ['Old television','television','The one small loudspeaker of a television with a tube.'],
 ['Laptop','laptop','The two tiny loudspeakers of a laptop: clear, but with no weight.'],
 ['Headphones','headphones','Somebody else\u2019s headphones, as you hear them from the next seat.'],
 ['Answering machine','answering','A message played back from a small tape, through a smaller loudspeaker.'],
 ['Gramophone','gramophone','A needle and a horn: no bass, and the honk of the horn.'],
 ['Car radio','carradio','The loudspeakers in the doors of a car, from the driver\u2019s seat.'],
 ['Jukebox','jukebox','A big cabinet in a bar, all bass and bite.'],
 ['Guitar amplifier','guitaramp','One twelve-inch loudspeaker with no tweeter, turned up a little too far.'],
 ['Megaphone','megaphone','A horn at arm\u2019s length, pushed as hard as it goes.'],
 ['Station loudspeaker','station','A horn on a pole above the platform.'],
 ['Cabin loudspeaker','cabin','The loudspeakers over the seats of a plane, a train or a bus.'],
 ['Old cinema','oldcinema','A film as a cinema played it before the 1970s, soft at the top.'],
 ['Closed door','door','From the other side of a door: the bass comes through, the words get lost.',['Open','Shut']],
 ['Window','window','From the other side of the glass, which rings a little of its own.',['Open','Shut']],
 ['Wall','wall','The neighbours\u2019 party: the bass, and a murmur over it.',['Thin','Thick']],
 ['Floor above','floor','The flat upstairs, through your ceiling.',['Thin','Thick']],
 ['Parked car','parkedcar','The music in a parked car, heard from the pavement.',['Windows down','Windows up']],
 ['Under water','water','With your head under: low, soft and all round you.',['Surface','Deep']]];
var THINGS_IN_THE_WAY=19;/* from here on it is no loudspeaker */
function thingOf(s){return clamp(Math.round(+s.thing)||0,0,THINGS.length-1);}
function thingUsed(s){return thingOf(s)>0&&s.thingAmt>0;}
/* beside its amount in All parameters: what it is, and the way into the window */
function thingBtn(s){var n=THINGS[thingOf(s)][0];return '<button class="shi mph thb'+(thingUsed(s)?'':' off')+'" data-act="thru" aria-haspopup="dialog" aria-expanded="'+!!s.thru+'" aria-label="Through: '+esc(n)+'. Opens a window to choose" title="Through: '+esc(n)+'. Click to choose another">'+esc(n)+'</button>';}
/* The standalone app has no DAW round it, so what is said of one is said there in other words. */
function forApp(daw,app){return st.app?app:daw;}
/* hear the space through a dry sound while the DAW is stopped: beside the arrows in every look,
   and on each row of the space browser */
var SOUNDS=[['drums','Drums'],['snare','Snare'],['guitar','Guitar'],['voice','Voice'],['speech','Speech'],['orchestra','Orchestra']];
function soundName(s){for(var i=0;i<SOUNDS.length;i++)if(SOUNDS[i][0]===s.sound)return SOUNDS[i][1];return SOUNDS[0][1];}
function soundOptions(s){return SOUNDS.map(function(x){return '<option value="'+x[0]+'"'+(x[1]===soundName(s)?' selected':'')+'>'+x[1]+'</option>';}).join('');}
function listening(s){return s.listen==='waiting'||s.listen==='playing';}
function listenBtn(s,cls){return '<button class="'+cls+'" data-act="listen" aria-pressed="'+listening(s)+'" aria-label="Test sound">'+(listening(s)?ICON.stop:ICON.play)+'</button>';}

/* ---- stage (shared composition, styled by each system) ---- */
/* a meter per output channel, as the plugin lays out its output: the level of each from the
   plugin's per-speaker meters, or the left and right output meters before any arrive */
function outputsOf(s){return s.outputs&&s.outputs.length?s.outputs:[{name:'L',wet:true},{name:'R',wet:true}];}
function chLevel(s,i){var v=s.spkM&&s.spkM[i]!=null?+s.spkM[i]:i===0?s.outL:i===1?s.outR:-60;return isFinite(v)?v:-60;}
/* the layout's usual name (the plugin's own, such as 5.1 or 7.1.4) and its channel count */
function layoutText(s){var n=outputsOf(s).length,l=String(s.layout||'');l=l==='1.0'||(!l&&n===1)?'Mono':l==='2.0'||(!l&&n===2)?'Stereo':l;return (l?l+', ':'')+n+' channel'+(n===1?'':'s');}
function stageHTML(id,s){var sp=spOf(s),e=eqp(s.el);
 function tile(lbl,k,inner){return '<div class="tile"><div class="ph"><span class="lbl">'+lbl+(k&&k!=='el'?ovrEl(s,k):'')+'</span>'+(k?lockBtn(s,k,lbl):'')+'</div>'+inner+'</div>';}
 var CP=positionsOf(s),thh=CP?186:220,th;if(id==='section')th=planView(s,298,thh);else if(id==='signal')th=pixelRoom(s,298,thh);else th=photoEl(s,298,thh,id==='catalogue'?'filter:grayscale(1)':'');
 /* the captured positions, under the room */
 var pos=CP?posCtl(s,CP,'stg-cp'):'';
 var wm={anodised:'<span class="an-wm">DRENCHED</span>',section:'<span class="se-title">Drenched</span>',catalogue:'<span class="ca-wm">Drenched</span>',field:'<span style="font:500 14px var(--fnum)">drenched</span>',vitrine:'<span class="vi-wm" style="margin:0">Drenched</span>',signal:'<span class="si-wm"><i></i>DRENCHED</span>',aperture:'<span class="ap-wm" style="margin:0">Drenched</span>',contact:'<span class="co-wm" style="margin:0">DRENCHED</span>',strata:'<span class="st-wm" style="margin:0">Drenched</span>',rotunda:'<span class="rt-wm" style="margin:0">Drenched</span>',material:'<span class="ma-wm" style="margin:0">DRENCHED</span>',folio:'<span class="fo-wm" style="margin:0;color:var(--tx);text-shadow:none">Drenched</span>'}[id];
 return '<div class="stg-top">'+wordmark(s,'wm',wm,true)+prevNext(s)+'<span class="stg-nm" title="'+esc(sp.name)+'">'+esc(titleOf(sp))+'</span><span style="flex:1"></span>'+segMode(s)+segAB(s)+'</div>'+
 '<div class="stg"><div class="stg-nums">'+tile('RT60','decay',roEl(s,'decay'))+tile('Pre-delay','pre',roEl(s,'pre'))+tile('Early','el','<span class="big">'+e.e+'<small> dB</small></span>')+tile('Tail',null,'<span class="big">'+e.t+'<small> dB</small></span>')+tile('Mix','mix',roEl(s,'mix'))+'</div>'+
 '<div class="stg-met"><div class="ph"><span class="lbl">Output, '+esc(layoutText(s))+'</span><span class="lbl">Peak dBFS</span></div><div class="mtrs" style="grid-template-columns:repeat('+Math.max(12,outputsOf(s).length)+',minmax(0,1fr))">'+outputsOf(s).map(function(c,ci){var lv=chLevel(s,ci),p=meterPct(lv);return '<div class="mt"><em data-smt="'+ci+'">'+dbText(lv)+'</em><div class="tr"><s></s><i data-sm="'+ci+'"'+barAt('height',p)+'></i><b'+barAt('bottom',Math.min(98,p+4))+'></b></div><span>'+esc(c.name||String(ci+1))+'</span></div>';}).join('')+'</div></div>'+
 '<div class="stg-bot"><div class="stg-dec"><span class="lbl"><span>'+gt(s,'Decay by frequency','Wet EQ')+'</span>'+linkCtl(s,'end')+'</span>'+graphSVG(id,s,522,284,{bars:id==='signal',dims:id==='section',m:id==='signal'?null:[44,20,18,26]})+'</div><div class="stg-ct">'+MAIN.map(function(k){return '<div class="row"><span>'+P[k].l+ovrEl(s,k)+'</span>'+roEl(s,k)+'</div>';}).join('')+'<div class="row"><span>Freeze</span><button class="lk" data-act="freeze" aria-pressed="'+s.freeze+'" style="width:auto;padding:0 8px;font-size:11px">'+(s.freeze?'On':'Off')+'</button></div><div class="row"><span>Wet EQ'+eqMark(s)+'</span><button class="lk" data-act="eq" aria-haspopup="dialog" aria-expanded="'+!!s.eq+'" style="width:auto;padding:0 8px;font-size:11px">'+(eqFlat(s)?'Flat':'In use')+'</button></div><div class="row"><span>Waterfall</span><button class="lk" data-act="wf" aria-haspopup="dialog" aria-expanded="'+!!s.wf+'" style="width:auto;padding:0 8px;font-size:11px">Open</button></div></div><div class="stg-th'+(CP&&s.posOpen?' out':'')+'">'+th+'<div class="cap"><b title="'+esc(sp.name)+'">'+nameHTML(titleOf(sp))+'</b><span>'+vol(sp)+', listener '+esc(fmt(s,'dist'))+'</span>'+pos+'</div></div></div></div>'+
 '<div class="stg-strip">'+hintText(s)+meters()+'</div>';}

/* ---- the six studio compositions ---- */
var COMPOSE={
 anodised:function(s){var sp=spOf(s),e=eqp(s.el),CP=positionsOf(s);
  var ctl=function(k){return '<div class="an-ctl">'+roEl(s,k,'',true)+knobEl(s,k,72,'anodised')+'<span class="an-lab">'+P[k].l+ovrEl(s,k)+labBtns(s,k)+'</span></div>';};
  var top='<div class="an-top">'+wordmark(s,'an-wm','DRENCHED')+prevNext(s)+'<button class="an-sel" data-act="browse" aria-expanded="'+s.browse+'"><span class="st"><b>'+esc(titleOf(sp))+'</b><small>'+esc(sp.place)+', '+vol(sp)+'</small></span><span class="vh">, choose a space</span>'+ICON.down+'</button><span style="flex:1"></span>'+segMode(s)+segAB(s)+'</div>';
  var win='<div class="an-win">'+photoEl(s,0,0,'position:absolute;inset:0')+'<div class="scrim"></div><div class="an-name"><b title="'+esc(sp.name)+'">'+esc(titleOf(sp))+'</b><span>'+esc(sp.mat)+', '+vol(sp)+(sp.algorithm?'':', captured '+esc(sp.date))+'</span></div>'+(CP?posCtl(s,CP,'an-cp'):'')+
   '<div class="an-ro"><div>'+roEl(s,'decay')+'<span>RT60'+(isOver(s,'decay')?', changed':'')+'</span></div><div>'+roEl(s,'pre','',true)+'<span>Pre-delay'+labBtns(s,'pre')+'</span></div><div><span class="ro an-rov">'+e.e+' dB</span><span>Early</span></div><div><span class="ro an-rov">'+e.t+' dB</span><span>Tail</span></div></div>'+
   '<div class="an-graph">'+graphSVG('anodised',s,568,292,{m:[40,20,14,26]})+'</div><div class="an-link">'+linkCtl(s)+'</div>'+
   '<div class="an-bands">'+bandInputs(s,sp,false)+'</div><div class="glass"></div></div>';
  var deck=s.adv?'<div class="adv">'+advRows(s)+'</div>':'<div class="an-deck"><div class="an-mix">'+roEl(s,'mix')+knobEl(s,'mix',128,'anodised')+'<span class="an-lab">Mix '+lockBtn(s,'mix','Mix')+'</span></div>'+MAIN.map(ctl).join('')+
   '<div class="an-acts" role="group" aria-label="Actions"><button class="an-btn" data-act="freeze" aria-pressed="'+s.freeze+'"><i></i>Freeze</button><button class="an-btn" data-act="match"><i></i>Match a room</button><button class="an-btn" data-act="adv" aria-expanded="'+s.adv+'"><i></i>All parameters</button>'+eqBtn(s,'an-btn','<i></i>Wet EQ')+wfBtn(s,'an-btn','<i></i>Waterfall')+micsBtn(s,'an-btn','<i></i>Mics')+thruBtn(s,'an-btn','<i></i>Through')+'</div></div>';
  return top+win+deck+'<div class="an-strip">'+hintText(s)+meters()+'</div>';},

 section:function(s){var sp=spOf(s),e=eqp(s.el),CP=positionsOf(s);
  /* the captured positions, in the sheet's corner; the marks are on the drawing */
  var sched=CP?posCtl(s,CP,'se-cp'):'';
  var head='<div class="se-head">'+wordmark(s,'se-title','Drenched')+'<span class="se-sub se-nm" title="'+esc(sp.name)+'">'+nameHTML(titleOf(sp))+'</span><span class="se-sub se-sh">PLAN AND SECTION'+(/\d/.test(sp.no)?', SHEET '+esc(sp.no.replace(/\D/g,'')):'')+'</span>'+prevNext(s)+'<button class="ca-link" data-act="browse" aria-expanded="'+s.browse+'" style="font:11px var(--fnum);letter-spacing:.08em;color:var(--tx2)">CHANGE SPACE</button><span style="flex:1"></span><div class="se-box"><span class="cap">VIEW</span><button data-act="mode" data-v="studio" aria-pressed="'+(s.mode==='studio')+'">STUDIO</button><button data-act="mode" data-v="stage" aria-pressed="'+(s.mode==='stage')+'">STAGE</button></div><div class="se-box se-und">'+undoPair(s)+'</div><div class="se-box"><span class="cap">REV</span><button data-act="slot" data-v="A" aria-pressed="'+(s.slot==='A')+'">A</button><button data-act="slot" data-v="B" aria-pressed="'+(s.slot==='B')+'">B</button></div><div class="se-box se-byp"><button data-act="bypass" data-fid="bypass" aria-pressed="'+!!s.bypass+'">'+ICON.power+'BYPASS</button></div></div>';
  var plan='<div class="se-plan"><div class="legend"><div class="se-box" style="height:24px;margin-right:6px"><button data-act="view" data-v="plan" aria-pressed="'+(s.view==='plan')+'">PLAN</button><button data-act="view" data-v="section" aria-pressed="'+(s.view==='section')+'">SECTION</button></div><span><i></i>S1 source</span><span><i class="r"></i>R1 listener. Drag either to move it</span>'+(CP&&CP.groups.some(function(g){return g.atM!=null;})?'<span><i class="st"></i>Captured position, click to go</span>':'')+'</div>'+planView(s,664,620)+sched+'<div class="se-photo">'+photoEl(s,212,132)+'<span>'+picSays(sp).toUpperCase()+'</span></div></div>';
  var row=function(k){return '<div class="se-row'+(k==='pre'||k==='mix'?' pre':'')+'"><span class="nm">'+P[k].l+ovrEl(s,k)+'</span>'+slideEl(s,k)+roEl(s,k)+lockBtn(s,k,P[k].l)+'</div>';};
  var right=s.adv?'<div class="adv">'+advRows(s)+'</div>':'<div class="se-right"><div><div class="se-h"><span>'+gt(s,'SECTION A-A, DECAY TIME BY FREQUENCY','SECTION B-B, WET EQ')+'</span><span>'+gt(s,'SOLID AS SET, DASHED AS CAPTURED','DRAG A POINT, DOUBLE-CLICK TO ADD')+'</span></div><div class="se-lk">'+(s.link||s.graph==='eq'?'':'<span>FAINT, THE OTHER SIDE</span>')+linkCtl(s)+'</div>'+graphSVG('section',s,454,214,{dims:true,m:[40,18,16,24]})+'</div>'+
   '<div class="se-sched"><div class="se-row hd"><span>Parameter</span><span>Value</span><span style="text-align:right">Typed</span><span></span></div>'+row('mix')+MAIN.map(row).join('')+'</div>'+
   '<div class="se-acts"><button data-act="freeze" aria-pressed="'+s.freeze+'">Freeze</button><button data-act="match">Match</button><button data-act="adv" aria-expanded="'+s.adv+'">More</button>'+eqBtn(s,'','EQ')+wfBtn(s,'')+micsBtn(s,'')+thruBtn(s,'')+'</div>'+
   '<div class="se-tb"><div><small>Sheet</small><b>'+esc(sp.no)+'</b></div><div><small>RT60 mid</small><b>'+esc(fmt(s,'decay'))+'</b></div><div><small>Early / tail</small><b>'+e.e+' / '+e.t+' dB</b></div><div><small>Captured</small><b title="'+esc(sp.date)+'">'+esc(sp.date)+'</b></div></div></div>';
  return '<div class="se-grid"></div><div class="se-frame"></div><div class="se-ticks"></div>'+head+plan+right+'<div class="se-strip">'+hintText(s)+meters()+'</div>';},

 catalogue:function(s){var sp=spOf(s),e=eqp(s.el),parts=titleOf(sp).split(' '),last=parts.pop(),CP=positionsOf(s);
  var row=function(k){return '<div class="ca-row'+(k==='pre'?' pre':'')+'"><span class="nm">'+P[k].l+ovrEl(s,k)+'</span>'+slideEl(s,k)+roEl(s,k)+'</div>';};
  var wall=s.adv?'<div class="adv">'+advRows(s)+'</div>':'<div class="ca-wall"><div class="ca-top">'+wordmark(s,'ca-wm','Drenched')+'<button class="ca-link" data-act="mode" data-v="studio" aria-pressed="'+(s.mode==='studio')+'">Day</button><button class="ca-link" data-act="mode" data-v="stage" aria-pressed="'+(s.mode==='stage')+'">Night</button><span style="width:8px"></span><button class="ca-link" data-act="slot" data-v="A" aria-pressed="'+(s.slot==='A')+'">A</button><button class="ca-link" data-act="slot" data-v="B" aria-pressed="'+(s.slot==='B')+'">B</button><span style="width:8px"></span><span class="ca-und">'+undoPair(s)+'</span><span style="width:8px"></span><button class="ca-link" data-act="bypass" data-fid="bypass" aria-pressed="'+!!s.bypass+'">Bypass</button></div>'+
   '<div class="ca-no">'+esc(sp.no)+'</div><h3 class="ca-name'+(sp.name.length>12||/\S{10}/.test(sp.name)?' ca-long':'')+'" title="'+esc(sp.name)+'">'+nameHTML(parts.join(' '))+(parts.length?' ':'')+'<em>'+nameHTML(last)+'</em></h3>'+
   '<div class="ca-nav">'+prevNext(s)+'<button class="ca-link" data-act="browse" aria-expanded="'+s.browse+'">Browse the collection</button></div>'+
   '<dl class="ca-dl'+(CP&&s.posOpen?' out':'')+'"><dt>Listener</dt><dd>'+esc(fmt(s,'dist'))+' from the source, early '+e.e+' dB, tail '+e.t+' dB</dd>'+(CP?'<dt>Heard from</dt><dd>'+posCtl(s,CP,'ca-cp')+'</dd>':'')+'</dl>'+
   '<div class="ca-fig"><div class="fh"><b>Fig. 1</b><span>'+gt(s,'Decay time by frequency','Wet EQ')+'</span>'+linkCtl(s,'end')+'</div>'+graphSVG('catalogue',s,488,226,{m:[36,14,12,24]})+'<p class="fc">'+gt(s,'Solid line as set, dashed as captured'+(s.link?'. Drag a point to change one band.':', faint the other side. Drag a point to change one band.'),'The reverb alone, shaped band by band. Double-click to add a band.')+'</p></div>'+
   '<div class="ca-list">'+MAIN.map(row).join('')+'</div>'+
   '<div class="ca-mix">'+knobEl(s,'mix',56,'catalogue')+'<div class="ml">'+roEl(s,'mix')+'<span>Mix, dry to wet '+lockBtn(s,'mix','Mix')+'</span></div><div class="ca-acts"><button class="ca-link" data-act="freeze" aria-pressed="'+s.freeze+'">Freeze</button><button class="ca-link" data-act="match">Match a room</button><button class="ca-link" data-act="adv" aria-expanded="'+s.adv+'">All parameters</button>'+eqBtn(s,'ca-link')+wfBtn(s,'ca-link')+micsBtn(s,'ca-link')+thruBtn(s,'ca-link')+'</div></div></div>';
  var label='<div class="ca-label"><b>'+esc(sp.no)+'</b><span>'+esc(sp.place)+'</span><span>'+vol(sp)+', '+esc(sp.mat.toLowerCase())+'</span><span>'+esc(sp.rec)+', '+esc(sp.date)+'</span></div>';
  return '<div class="ca-photo">'+photoEl(s,620,760)+label+'<div class="ca-foot">'+hintText(s)+meters()+'</div></div>'+wall;},

 field:function(s){var sp=spOf(s),e=eqp(s.el),CP=positionsOf(s);
  var fr=function(k,cls){return '<div class="fr '+(cls||'')+'">'+knobEl(s,k,cls?44:34,'field')+'<div class="t"><span>'+P[k].l+ovrEl(s,k)+labBtns(s,k)+'</span>'+roEl(s,k,'',true)+'</div></div>';};
  var rail=s.adv?'<div class="adv">'+advRows(s)+'</div>':'<div class="fi-rail">'+fr('mix','mix')+MAIN.map(function(k){return fr(k);}).join('')+'<div class="segs">'+segMode(s)+segAB(s)+'</div><div class="acts"><button class="fi-btn" data-act="freeze" aria-pressed="'+s.freeze+'">'+ICON.freeze+'Freeze</button><button class="fi-btn" data-act="match">'+ICON.match+'Match a room</button><button class="fi-btn" data-act="adv" aria-expanded="'+s.adv+'">'+ICON.more+'All parameters</button>'+eqBtn(s,'fi-btn',null,true)+wfBtn(s,'fi-btn',null,true)+micsBtn(s,'fi-btn',null,true)+thruBtn(s,'fi-btn',null,true)+'</div></div>';
  return '<div class="fi-heat">'+graphSVG('field',s,1200,760,{heat:true,m:[72,280,150,96],big:true,cb:true,xy:712})+'</div>'+
   '<div class="fi-big">'+roEl(s,'decay').replace('class="ro "','class="ro "')+'<div class="what"><b>RT60, mid band'+(s.link?'':', '+sideName(s).toLowerCase())+(isOver(s,'decay')?', changed':'')+'</b><span>'+gt(s,'Energy decay, frequency by time, \u221260 dB floor','Wet EQ, the reverb alone, \u00b118 dB')+'</span></div></div>'+
   '<div class="fi-sp">'+prevNext(s).replace('</button><button','</button><button class="ca-link" data-act="browse" aria-expanded="'+s.browse+'" style="font:13px var(--fui);color:var(--tx);text-decoration:none"><span class="nm" title="'+esc(sp.name)+'">'+esc(titleOf(sp))+', '+vol(sp)+', pre-delay '+esc(fmt(s,'pre'))+'</span></button><button')+linkCtl(s)+(CP?posCtl(s,CP,'fi-cp'):'')+'</div>'+
   '<div class="fi-th">'+photoEl(s,120,60)+'<span title="'+esc(sp.place)+'">'+esc(sp.place)+'</span></div>'+rail+
   '<div class="fi-bands">'+(s.graph==='eq'?bandInputs(s,sp):[0,1,2,3,4,5,6,7].map(function(i){return bandInput(s,sp,i);}).join(''))+'</div>'+
   '<div class="fi-strip">'+hintText(s)+meters()+'</div>';},

 vitrine:function(s){var sp=spOf(s),nsp=SPACES.length,pv=SPACES[(s.sp+nsp-1)%nsp],nx=SPACES[(s.sp+1)%nsp],CP=positionsOf(s);
  var ctl=function(k){return '<div class="vi-ctl">'+knobEl(s,k,64,'vitrine')+roEl(s,k,'',true)+'<span class="nm">'+P[k].l+ovrEl(s,k)+labBtns(s,k)+'</span></div>';};
  var rail=s.adv?'<div class="adv">'+advRows(s)+'</div>':'<div class="vi-rail"><div class="vi-mix">'+knobEl(s,'mix',96,'vitrine')+'<div class="ml">'+roEl(s,'mix')+'<span>Mix, dry to wet '+lockBtn(s,'mix','Mix')+'</span></div></div><div class="vi-grid">'+MAIN.map(ctl).join('')+'</div><div class="vi-acts"><button class="vi-btn" data-act="freeze" aria-pressed="'+s.freeze+'">'+ICON.freeze+'Freeze</button><button class="vi-btn" data-act="match">'+ICON.match+'Match</button><button class="vi-btn" data-act="adv" aria-expanded="'+s.adv+'">'+ICON.more+'More</button>'+eqBtn(s,'vi-btn','EQ',true)+wfBtn(s,'vi-btn','Waterfall',true)+micsBtn(s,'vi-btn','Mics',true)+thruBtn(s,'vi-btn','Through',true)+'</div></div>';
  return '<div class="vi-photo">'+photoEl(s,0,0,'position:absolute;inset:0')+'</div><div class="vi-grade"></div>'+
   '<div class="vi-top">'+wordmark(s,'vi-wm','Drenched')+segMode(s)+segAB(s)+'</div>'+
   '<div class="vi-name"><h3 title="'+esc(sp.name)+'">'+nameHTML(titleOf(sp))+'</h3><span>'+esc(sp.place)+', '+vol(sp)+', '+esc(sp.mat.toLowerCase())+'</span></div>'+
   '<div class="vi-nav"><button data-act="prev" aria-label="Previous space, '+esc(pv.name)+'" title="Previous: '+esc(pv.name)+'">'+ICON.prev+'</button><button data-act="browse" aria-expanded="'+s.browse+'">All spaces'+ICON.down+'</button><button data-act="next" aria-label="Next space, '+esc(nx.name)+'" title="Next: '+esc(nx.name)+'">'+ICON.next+'</button>'+listenBtn(s,'vi-play')+lookBtn(s,'vi-look')+'</div>'+(CP?posCtl(s,CP,'vi-cp'):'')+
   '<div class="vi-lens"><div class="lh"><span class="lt">'+gt(s,'Decay by frequency','Wet EQ')+linkCtl(s)+'</span><span class="vv"><span><b>RT60</b>'+roEl(s,'decay')+'</span><span><b>Pre-delay</b>'+roEl(s,'pre')+'</span><span><b>Distance</b>'+roEl(s,'dist')+'</span></span></div>'+graphSVG('vitrine',s,748,250,{mist:true,m:[40,20,14,26],big:true})+'</div>'+rail+
   '<div class="vi-strip">'+hintText(s)+meters()+'</div>';},

 signal:function(s){var sp=spOf(s),ss=s.size/100,e=eqp(s.el),CP=positionsOf(s);
  /* the captured positions, under the pixel room */
  var pos=CP?posCtl(s,CP,'si-cp'):'';
  var blk=function(k,cls){var ed=isOver(s,k);return '<div class="blk'+(ed?' ed':'')+(k==='mix'?' wet mix':'')+' '+(cls||'')+'" data-knob="'+k+'">'+knobHit(s,k)+'<div class="blk-l"><span>'+P[k].l+(ed?' *':'')+'</span>'+labBtns(s,k)+'</div>'+roEl(s,k,'',true)+'<div class="blk-bar"><i style="width:'+(to01(k,getV(s,k))*100).toFixed(1)+'%"></i></div></div>';};
  var vb=function(l,v,u){return '<div class="blk ro-only"><div class="blk-l"><span>'+l+'</span></div><div class="vbig">'+v+'<small>'+u+'</small></div><div class="blk-bar" style="background:transparent"></div></div>';};
  var rail=s.adv?'<div class="adv">'+advRows(s)+'</div>':'<div class="si-rail">'+blk('mix','mix')+blk('decay')+blk('pre')+'<div class="si-acts"><button class="si-btn" data-act="freeze" aria-pressed="'+s.freeze+'">'+ICON.freeze+'Freeze</button><button class="si-btn" data-act="match">'+ICON.match+'Match a room</button><button class="si-btn" data-act="adv" aria-expanded="'+s.adv+'">'+ICON.more+'All parameters</button>'+eqBtn(s,'si-btn',null,true)+wfBtn(s,'si-btn',null,true)+micsBtn(s,'si-btn',null,true)+thruBtn(s,'si-btn',null,true)+'</div></div>';
  return '<div class="si-grid"></div><div class="si-top">'+wordmark(s,'si-wm','<i></i>DRENCHED')+segMode(s)+segAB(s)+'</div>'+
   '<div class="si-space"><div class="nm"><button data-act="browse" aria-expanded="'+s.browse+'" aria-label="Choose a space, current '+esc(sp.name)+'" title="'+esc(sp.name)+'"><span>'+nameHTML(titleOf(sp))+'</span></button></div><div class="meta">'+prevNext(s)+'<span>'+esc(sp.place)+'</span><span>'+vol(sp)+'</span></div></div>'+
   '<div class="si-room"><div class="si-mh"><span>Room</span><span>'+f1(sp.W*ss)+' \u00d7 '+f1(sp.D*ss)+' \u00d7 '+f1(sp.H*ss)+' m</span></div>'+photoEl(s,398,140)+pixelRoom(s,398,CP?222:260)+pos+'</div>'+
   '<div class="si-bars"><div class="si-mh"><span>'+gt(s,'Decay by band','Wet EQ')+'</span><span class="mr">'+linkCtl(s)+'<span>'+gt(s,s.link?'Seconds, * edited':'* edited','dB')+'</span></span></div>'+graphSVG('signal',s,402,494,{bars:true})+'</div>'+rail+
   '<div class="si-vals">'+blk('size')+blk('bright')+blk('el')+blk('dist')+vb('Early',e.e,'dB')+vb('Tail',e.t,'dB')+vb('Listener',f1(distM(s)),'m')+'</div>'+
   '<div class="si-strip">'+hintText(s)+meters()+'</div>';},
 aperture:function(s){var sp=spOf(s),CP=positionsOf(s),GL=36,GW=1120-2*GL;
  /* the windows and the room match live top right, as pills; Freeze sits with the values it holds */
  var acts='<div class="ap-acts" role="group" aria-label="Actions"><button class="ap-btn" data-act="match">Match a room</button><button class="ap-btn" data-act="adv" aria-expanded="'+s.adv+'">All parameters</button>'+eqBtn(s,'ap-btn')+wfBtn(s,'ap-btn')+micsBtn(s,'ap-btn')+thruBtn(s,'ap-btn')+'</div>';
  /* each band's value sits under its point on the curve, as an axis the curve is read against */
  var nums='<div class="ap-nums">'+FREQ.map(function(f,i){return '<div style="left:'+(GL+GW*i/7).toFixed(1)+'px">'+bandInput(s,sp,i)+'<span>'+f+(i===7?' Hz':'')+'</span></div>';}).join('')+'</div>';
  var bar=s.adv?'<div class="adv">'+advRows(s)+'</div>':nums+'<div class="ap-bar">'+numCtl(s,'mix','mix')+MAIN.map(function(k){return numCtl(s,k);}).join('')+'<button class="ap-frz" data-act="freeze" aria-pressed="'+s.freeze+'"><i></i>Freeze</button></div>';
  return '<div class="ap-photo">'+photoEl(s,0,0,'position:absolute;inset:0')+'</div><div class="ap-grade"></div>'+
   '<div class="ap-top">'+wordmark(s,'ap-wm','Drenched')+segMode(s)+segAB(s)+acts+'</div>'+
   '<div class="ap-name"><h3 title="'+esc(sp.name)+'">'+esc(titleOf(sp))+'</h3><span>'+prevNext(s)+'<button class="ap-link" data-act="browse" aria-expanded="'+s.browse+'">'+esc(sp.place)+', '+vol(sp)+'</button></span>'+(CP?posCtl(s,CP,'ap-cp'):'')+'</div>'+
   '<div class="ap-lk">'+linkCtl(s)+'</div><div class="ap-graph">'+graphSVG('aperture',s,1120,236,{m:[GL,GL,16,4],noY:true,big:true})+'</div>'+bar+
   '<div class="ap-strip">'+hintText(s)+meters()+'</div>';},

 contact:function(s){var sp=spOf(s),e=eqp(s.el),CP=positionsOf(s);
  var strip=CP?posCtl(s,CP,'co-cp'):'';
  var row=function(k){return '<div class="co-row'+(k==='pre'?' pre':'')+'"><span class="nm">'+P[k].l+ovrEl(s,k)+'</span>'+slideEl(s,k)+roEl(s,k)+lockBtn(s,k,P[k].l)+'</div>';};
  var right=s.adv?'<div class="adv">'+advRows(s)+'</div>':'<div class="co-right"><div class="co-h"><span>'+gt(s,'Decay by frequency, seconds','Wet EQ, dB')+'</span><span class="mr">'+linkCtl(s)+'<span>'+gt(s,s.link?'Ticks mark the capture':'Outlines, other side','The reverb alone')+'</span></span></div><div class="co-fad">'+graphSVG('contact',s,506,324,{bars:true,bw:18,track:true,m:[14,14,30,26]})+'</div>'+
   '<div class="co-list">'+MAIN.map(row).join('')+'</div>'+
   '<div class="co-mix">'+knobEl(s,'mix',48,'contact')+'<div class="ml">'+roEl(s,'mix')+'<span>Mix '+lockBtn(s,'mix','Mix')+'</span></div><div class="co-acts"><button class="co-btn" data-act="freeze" aria-pressed="'+s.freeze+'">Freeze</button><button class="co-btn" data-act="match">Match</button><button class="co-btn" data-act="adv" aria-expanded="'+s.adv+'">More</button>'+eqBtn(s,'co-btn')+wfBtn(s,'co-btn')+micsBtn(s,'co-btn')+thruBtn(s,'co-btn')+'</div></div></div>';
  return '<div class="co-top">'+wordmark(s,'co-wm','DRENCHED')+segMode(s)+segAB(s)+'</div>'+
   '<div class="co-print">'+photoEl(s,506,CP?392:430)+'<div class="co-cap"><h3 title="'+esc(sp.name)+'">'+nameHTML(titleOf(sp))+'</h3><div class="co-meta"><span>Location</span><b>'+esc(sp.place)+'</b><span>Volume</span><b>'+vol(sp)+', '+esc(sp.mat.toLowerCase())+'</b><span>Capture</span><b>'+esc(sp.rec)+', '+esc(sp.date)+'</b><span>Listener</span><b>'+esc(fmt(s,'dist'))+', early '+e.e+' dB, tail '+e.t+' dB</b></div></div>'+strip+'<div class="co-nav">'+prevNext(s)+'<span style="font:11px var(--fnum);color:var(--tx2);letter-spacing:.08em">'+esc(sp.no.toUpperCase())+'</span><button class="co-link" data-act="browse" aria-expanded="'+s.browse+'">Browse the prints</button></div></div>'+right+
   '<div class="co-strip">'+hintText(s)+meters()+'</div>';},

 strata:function(s){var sp=spOf(s),parts=titleOf(sp).split(' '),last=parts.pop(),CP=positionsOf(s);
  var layers=CP?posCtl(s,CP,'st-cp'):'';
  var c=function(k){return '<div class="st-c'+(k==='mix'?' mix':k==='pre'?' pre':'')+'">'+roEl(s,k)+slideEl(s,k)+'<span class="nm">'+P[k].l+ovrEl(s,k)+(k==='mix'?lockBtn(s,'mix','Mix'):'')+'</span></div>';};
  var ctl=s.adv?'<div class="adv">'+advRows(s)+'</div>':'<div class="st-ctl">'+c('mix')+MAIN.map(c).join('')+'</div><div class="st-acts"><button class="st-btn" data-act="freeze" aria-pressed="'+s.freeze+'">'+ICON.freeze+'Freeze</button><button class="st-btn" data-act="match">'+ICON.match+'Match</button><button class="st-btn" data-act="adv" aria-expanded="'+s.adv+'">'+ICON.more+'More</button>'+eqBtn(s,'st-btn',null,true)+wfBtn(s,'st-btn',null,true)+micsBtn(s,'st-btn',null,true)+thruBtn(s,'st-btn',null,true)+'</div>';
  return '<div class="st-photo">'+photoEl(s,440,760)+'<div class="st-name">'+layers+'<h3 title="'+esc(sp.name)+'">'+nameHTML(parts.join(' '))+(parts.length?' ':'')+'<em>'+nameHTML(last)+'</em></h3><span>'+esc(sp.place)+', '+vol(sp)+', '+esc(sp.mat.toLowerCase())+'</span><div class="nav">'+prevNext(s)+'<button class="st-link" data-act="browse" aria-expanded="'+s.browse+'">All spaces</button></div></div></div>'+
   '<div class="st-top">'+wordmark(s,'st-wm','Drenched')+linkCtl(s)+segMode(s)+segAB(s)+'</div>'+
   '<div class="st-ridges">'+(s.graph==='eq'?eqSVG(s,690,420,s.eqCur,{main:true,m:[64,40,56,28]}):ridgesSVG(s,690,420))+'</div>'+ctl+
   '<div class="st-strip">'+hintText(s)+meters()+'</div>';},

 rotunda:function(s){var sp=spOf(s),e=eqp(s.el),CP=positionsOf(s);
  var c=function(k){return '<div class="rt-c">'+knobEl(s,k,40,'rotunda')+'<div class="t"><span>'+P[k].l+ovrEl(s,k)+labBtns(s,k)+'</span>'+roEl(s,k,'',true)+'</div></div>';};
  var side=s.adv?'<div class="adv">'+advRows(s)+'</div>':'<div class="rt-side"><h3 title="'+esc(sp.name)+'">'+nameHTML(titleOf(sp))+'</h3><div class="sub"><span>'+esc(sp.place)+', '+vol(sp)+', '+esc(sp.mat.toLowerCase())+'</span><span>Listener '+esc(fmt(s,'dist'))+' from the source, early '+e.e+' dB, tail '+e.t+' dB</span></div>'+(CP?posCtl(s,CP,'rt-cp'):'')+'<div class="rt-nav">'+prevNext(s)+'<button class="rt-link" data-act="browse" aria-expanded="'+s.browse+'">All spaces</button></div>'+
   '<div class="rt-mix">'+knobEl(s,'mix',64,'rotunda')+'<div class="ml">'+roEl(s,'mix')+'<span>Mix, dry to wet '+lockBtn(s,'mix','Mix')+'</span></div></div><div class="rt-grid">'+MAIN.map(c).join('')+'</div>'+
   '<div class="rt-acts"><button class="rt-btn" data-act="freeze" aria-pressed="'+s.freeze+'">'+ICON.freeze+'Freeze</button><button class="rt-btn" data-act="match">'+ICON.match+'Match</button><button class="rt-btn" data-act="adv" aria-expanded="'+s.adv+'">'+ICON.more+'More</button>'+eqBtn(s,'rt-btn','EQ',true)+wfBtn(s,'rt-btn','Waterfall',true)+micsBtn(s,'rt-btn','Mics',true)+thruBtn(s,'rt-btn','Through',true)+'</div></div>';
  return '<div class="rt-top">'+wordmark(s,'rt-wm','Drenched')+segMode(s)+segAB(s)+'</div>'+
   '<div class="rt-round"><div class="rt-ph">'+photoEl(s,340,340)+'</div>'+(s.graph==='eq'?eqSVG(s,620,620,s.eqCur,{main:true,polar:{cx:310,cy:310,r0:188,r1:276}}):polarSVG('rotunda',s,620,{r0:188,r1:276}))+'<div class="rt-lk">'+linkCtl(s)+'</div></div>'+side+
   '<div class="rt-strip">'+hintText(s)+meters()+'</div>';},

 material:function(s){var sp=spOf(s),ss=s.size/100,CP=positionsOf(s);
  var c=function(k){return '<div class="ma-c'+(k==='mix'?' mix':'')+'">'+knobEl(s,k,56,'material')+roEl(s,k,'',true)+'<span class="nm">'+P[k].l+ovrEl(s,k)+labBtns(s,k)+'</span></div>';};
  var ctl=s.adv?'<div class="adv">'+advRows(s)+'</div>':'<div class="ma-ctl">'+c('mix')+MAIN.map(c).join('')+'<div class="ma-acts"><button class="ma-btn" data-act="freeze" aria-pressed="'+s.freeze+'">'+ICON.freeze+'Freeze</button><button class="ma-btn" data-act="match">'+ICON.match+'Match a room</button><button class="ma-btn" data-act="adv" aria-expanded="'+s.adv+'">'+ICON.more+'All parameters</button>'+eqBtn(s,'ma-btn',null,true)+wfBtn(s,'ma-btn',null,true)+micsBtn(s,'ma-btn',null,true)+thruBtn(s,'ma-btn',null,true)+'</div></div>';
  return '<div class="ma-top">'+wordmark(s,'ma-wm','DRENCHED')+segMode(s)+segAB(s)+'</div>'+
   '<div class="ma-head"><h3'+(sp.name.length>18?' class="lg"':'')+' title="'+esc(sp.name)+'">'+esc(titleOf(sp))+'</h3><span class="sub"><i></i>'+esc(sp.mat)+', '+vol(sp)+', '+f1(sp.W*ss)+' \u00d7 '+f1(sp.D*ss)+' \u00d7 '+f1(sp.H*ss)+' m</span><div class="nav">'+prevNext(s)+'<button class="ma-link" data-act="browse" aria-expanded="'+s.browse+'">All spaces</button></div></div>'+
   '<div class="ma-graph"><span class="lbl">'+gt(s,'Decay by frequency','Wet EQ')+linkCtl(s)+'<span style="margin-left:auto">RT60 '+esc(fmt(s,'decay'))+', pre-delay '+esc(fmt(s,'pre'))+'</span></span>'+graphSVG('material',s,538,296,{m:[44,18,10,26]})+'</div>'+
   '<div class="ma-photo">'+photoEl(s,0,0,'position:absolute;inset:0')+'<span class="tag">'+esc(sp.place.toUpperCase())+', '+esc(sp.date.toUpperCase())+'</span>'+(CP?posCtl(s,CP,'ma-cp'):'')+'</div>'+
   '<div class="ma-sw">'+swatchWindow(s).map(function(i){var x=SPACES[i],m=MAT[x.kind],hall=sp.name.split(',')[0],nm=x.name.indexOf(hall+',')===0?x.name.slice(hall.length+1).trim():x.name;return '<button data-act="pick" data-v="'+i+'" aria-current="'+(i===s.sp)+'" title="'+esc(x.name)+'"><i style="background:linear-gradient(135deg,'+m.g+' 50%,'+m.ac+' 50%)"></i><span>'+nameHTML(nm)+'<small>'+f1(decayOf(x.bands))+' s</small></span></button>';}).join('')+'</div>'+ctl+
   '<div class="ma-strip">'+hintText(s)+meters()+'</div>';},

 folio:function(s){var sp=spOf(s),e=eqp(s.el),parts=titleOf(sp).split(' '),last=parts.pop(),CP=positionsOf(s);
  var row=function(k){return '<div class="fo-row'+(k==='pre'?' pre':'')+'"><span class="nm">'+P[k].l+ovrEl(s,k)+'</span>'+slideEl(s,k)+roEl(s,k)+lockBtn(s,k,P[k].l)+'</div>';};
  var page=s.adv?'<div class="adv">'+advRows(s)+'</div>':'<div class="fo-page"><div class="fo-col"><span class="hd">'+esc(sp.no)+'</span><p><b>'+esc(sp.place)+'.</b> '+esc(sp.mat)+', '+vol(sp)+'. '+(sp.algorithm?esc(sp.rec):'Captured '+esc(sp.date)+' with '+esc(sp.rec.toLowerCase()))+'.</p><div class="dl"><span>Listener</span><span>'+esc(fmt(s,'dist'))+' from the source</span><span>Early</span><span>'+e.e+' dB</span><span>Tail</span><span>'+e.t+' dB</span><span>Pre-delay</span><span>'+esc(fmt(s,'pre'))+'</span></div></div>'+
   '<div class="fo-col fo-fig"><span class="hd">'+gt(s,'Fig. 1, decay time by frequency','Fig. 1, wet EQ')+linkCtl(s,'end')+'</span>'+graphSVG('folio',s,468,236,{m:[48,18,12,24]})+'<p class="fc">'+gt(s,'Solid as set, dashed as captured'+(s.link?'':', faint the other side')+'. Drag a point to change one band.','The reverb alone, shaped band by band. Double-click to add a band.')+'</p></div>'+
   '<div class="fo-col"><span class="hd">Settings</span>'+MAIN.map(row).join('')+'<div class="fo-mix">'+knobEl(s,'mix',44,'folio')+'<div class="ml">'+roEl(s,'mix')+'<span>Mix, dry to wet '+lockBtn(s,'mix','Mix')+'</span></div><div class="fo-acts"><button class="fo-btn" data-act="freeze" aria-pressed="'+s.freeze+'">Freeze</button><button class="fo-btn" data-act="match">Match</button><button class="fo-btn" data-act="adv" aria-expanded="'+s.adv+'">More</button>'+eqBtn(s,'fo-btn','EQ')+wfBtn(s,'fo-btn')+micsBtn(s,'fo-btn')+thruBtn(s,'fo-btn')+'</div></div></div></div>';
  return '<div class="fo-hero">'+photoEl(s,0,0,'position:absolute;inset:0')+'<div class="fo-top">'+wordmark(s,'fo-wm','Drenched')+segMode(s)+segAB(s)+'</div><div class="fo-title"><div><span class="kick">'+esc(sp.place)+'</span><h3 title="'+esc(sp.name)+'">'+nameHTML(parts.join(' '))+(parts.length?' ':'')+'<em>'+nameHTML(last)+'</em></h3></div><div class="fo-side">'+(CP?posCtl(s,CP,'fo-cp'):'')+'<div class="nav">'+prevNext(s)+'<button class="fo-link" data-act="browse" aria-expanded="'+s.browse+'">All spaces</button></div></div></div></div>'+page+
   '<div class="fo-foot"><span class="no">DRENCHED, '+esc(sp.no.toUpperCase())+'</span>'+hintText(s)+meters()+'</div>';}

};
function screenHTML(id,s){return '<div class="sys s-'+id+' screen'+(s.mode==='stage'?' stage':'')+(s.bypass?' bypassed':'')+'" data-sys="'+id+'"'+(STYLE[id]?' style="'+STYLE[id](s)+'"':'')+'>'+(s.mode==='stage'?stageHTML(id,s):COMPOSE[id](s))+(s.browse?browserHTML(s):'')+'</div>';}
