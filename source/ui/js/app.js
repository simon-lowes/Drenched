/* Drenched interface: rendering, interaction, the skin picker and the bridge to the plugin.
   engine.js (loaded first) provides the model (st, SPACES, P, SKINS) and the twelve
   compositions. This file owns everything that touches the DOM or the host. */
'use strict';
(function(){
var live=document.getElementById('live');
var W=1200,H=760;
var JUCE=(window.__JUCE__&&window.__JUCE__.backend)?window.__JUCE__.backend:null;
/* The page also draws the Waterfall kept open in a window of its own (DisplayWindow.h): that
   display alone, in the look in use, which changes nothing in the plugin. */
var ALONE=false;
function displayAlone(){var to=JUCE;ALONE=st.wf=true;st.helpTags=false;W=900;H=560;document.body.classList.add('alone');
 if(to)JUCE={addEventListener:function(n,f){if(/^(state|library|analysis|spectrum)$/.test(n))to.addEventListener(n,f);},emitEvent:function(n,m){if(n==='ready'||n==='hostKey')to.emitEvent(n,m);}};}

/* ---- parameters: UI keys on the left, plugin parameter ids on the right ---- */
var PID={mix:'mix',pre:'predelay',size:'size',bright:'brightness',el:'earlyLate',dist:'distance',output:'output',freeze:'freeze',bypass:'bypass',
         preSync:'predelaySync',preNote:'predelayNote',xover:'crossover',locut:'wetLowCut',hicut:'wetHighCut',width:'width',duck:'ducking',mono:'monoBelow',
         living:'living',diff:'diffusion',dens:'density',move:'movement',moveRate:'movementRate',shim:'shimmer',shimInt:'shimmerInterval',duckSc:'duckSidechain',duckRet:'duckReturn',duckFoc:'duckFocus',gateNote:'gateNote',deEss:'deEss',drive:'drive',thing:'through',thingAmt:'throughAmount',echo:'echo',echoT:'echoTime',echoNote:'echoNote',lvl:'levelMatch',morph:'morph',morphTail:'morphTail',rev:'reverse',gate:'gate',attack:'attack',dLvl:'directLevel',dDel:'directDelay',dCol:'directColour',xfeed:'crossFeed',cpu:'lowCpu',cloud:'cloudSize',lx:'listenerX',sx:'sourceX',
         cf:'closeFar',g1l:'micGroup1Level',g2l:'micGroup2Level',g3l:'micGroup3Level',g4l:'micGroup4Level',g1m:'micGroup1Mute',g2m:'micGroup2Mute',g3m:'micGroup3Mute',g4m:'micGroup4Mute',
         g1x:'micGroup1Across',g2x:'micGroup2Across',g3x:'micGroup3Across',g4x:'micGroup4Across',g1y:'micGroup1Along',g2y:'micGroup2Along',g3y:'micGroup3Along',g4y:'micGroup4Along',
         g1t:'micGroup1Turn',g2t:'micGroup2Turn',g3t:'micGroup3Turn',g4t:'micGroup4Turn'};
for(var eb=1;eb<=EQ_N;eb++){PID['eq'+eb+'f']='eq'+eb+'Freq';PID['eq'+eb+'g']='eq'+eb+'Gain';PID['eq'+eb+'q']='eq'+eb+'Q';PID['eq'+eb+'s']='eq'+eb+'Shape';PID['eq'+eb+'o']='eq'+eb+'On';}
var BAND_ID=['decay63','decay125','decay250','decay500','decay1k','decay2k','decay4k','decay8k'];
/* the right side's curve, heard only while decayLink is 0; linked, the eight above serve both sides */
var RBAND_ID=['decayR63','decayR125','decayR250','decayR500','decayR1k','decayR2k','decayR4k','decayR8k'],LINK_ID='decayLink';
function keyOf(id){for(var k in PID)if(PID[k]===id)return k;return null;}
/* the parameter id of band i on the side being edited */
function bandId(s,i){return !s.link&&s.side==='R'?RBAND_ID[i]:BAND_ID[i];}
function paramValues(s){var o={};for(var k in PID)o[PID[k]]=k==='freeze'||k==='bypass'?(s[k]?1:0):s[k];s.bands.forEach(function(b,i){o[BAND_ID[i]]=b;});s.rbands.forEach(function(b,i){o[RBAND_ID[i]]=b;});o[LINK_ID]=s.link?1:0;return o;}
function uiState(s){var o={spaceId:SPACES[s.sp]?SPACES[s.sp].id:'',morphSpace:s.morphId||'',locks:Object.keys(s.locks).filter(function(k){return s.locks[k];}).join(','),mode:s.mode,view:s.view,graph:s.graph,skin:s.skin,speakers:speakersText(s)};if(s.app&&s.tempo)o.tempo=s.tempo;return o;}

var lastSent={},lastUi={};
function sync(){var cur=paramValues(st),out={},n=0,stale=false;for(var id in cur){if(lastSent[id]!==cur[id]){out[id]=cur[id];lastSent[id]=cur[id];n++;stale=stale||rebuilds(id);}}if(n&&JUCE)JUCE.emitEvent('params',out);if(stale&&JUCE)staleAnalysis();syncSolo();syncWet();syncSpkSolo();}
/* Reverb only, as a solo, is never saved, and never on without its button on the screen. */
var lastWet=false;
function syncWet(){if(st.wetOnly&&!live.querySelector('[data-act="wetonly"]'))st.wetOnly=false;if(st.wetOnly===lastWet)return;lastWet=st.wetOnly;if(JUCE)JUCE.emitEvent('wetOnly',{on:lastWet});}
/* A solo is heard only while the EQ is in view, and is never saved: the plugin is told each change. */
var lastSolo=-1; /* the plugin starts with no solo (and forgets one when the page reloads) */
function soloVisible(){return !!(st.eq||st.graph==='eq');}
function syncSolo(){if(st.eqSolo!=null&&(!soloVisible()||!eqOn(st,st.eqSolo)))st.eqSolo=null;var v=st.eqSolo==null?-1:st.eqSolo;if(v===lastSolo)return;lastSolo=v;if(JUCE)JUCE.emitEvent('eqSolo',{band:v});}
/* Speakers are soloed only while their window is open, and a solo of them is never saved either. */
var lastSpkSolo='';
function syncSpkSolo(){if(!st.spk||isAmbisonicOut(st))st.spkSolo=[];var v=st.spkSolo.join();if(v===lastSpkSolo)return;lastSpkSolo=v;if(JUCE)JUCE.emitEvent('speakerSolo',{speakers:st.spkSolo.slice()});}
function syncUi(){var cur=uiState(st),out={},n=0;for(var k in cur){if(lastUi[k]!==cur[k]){out[k]=cur[k];lastUi[k]=cur[k];n++;}}if(n&&JUCE)JUCE.emitEvent('ui',out);if(out.spaceId!=null&&JUCE)staleAnalysis();}
/* a change that rebuilds the response: the displays keep the last analysis, dimmed, until the new one arrives */
function staleAnalysis(){if(!anaStale&&ana){anaStale=true;wfNote(live);}}
function gesture(ids,begin){if(JUCE)JUCE.emitEvent('gesture',{ids:ids,begin:!!begin});}

/* state pushed by the plugin: parameter values (host automation, preset recall) and the
   saved interface state (space, locks, view, skin) */
var irEvent=null,shortened=0,sceneSeen=false;
function applyFromHost(msg){if(!msg)return;var p=msg.params||{},u=msg.ui||{},from=twSnap(),settle=false;
 if(u.bpm!=null)st.bpm=+u.bpm||0;
 if(u.tempo!=null)st.bpm=st.tempo=lastUi.tempo=+u.tempo||0;/* the standalone app's own */
 if(u.newer!=null){var nw=!!u.newer;if(nw&&!st.savedByNewer){st.hint=null;st.note='<b>Saved by a newer Drenched.</b> This version plays the session differently, and keeps what it saved untouched until you change it.';}st.savedByNewer=nw;}
 if(u.shortened!=null){var sh=+u.shortened||0;if(sh>0&&sh!==shortened){st.hint=null;
   st.note='<b>Shortened to '+sh.toFixed(1)+' s.</b> The 32-bit version only has memory for this much of a surround reverb at this sample rate. The 64-bit version plays it in full.';}
  shortened=sh;}
 if('ir' in u)recompose(function(){setUserSpace(u.ir);});
 if('room' in u)recompose(function(){setDescribedSpace(u.room);});
 if('scenes' in u)setScenes(u.scenes);
 if(p.scene!=null){var sn=Math.round(+p.scene);if(sceneSeen&&sn!==st.scene&&sn>0&&sceneOf(sn)){st.hint=null;settle=true;st.note='<b>'+esc(sceneOf(sn).name)+'</b> recalled: scene '+sn+', '+esc(sceneOf(sn).space)+'.';}st.scene=isFinite(sn)?sn:0;sceneSeen=true;}
 if(u.irEvent!=null){var ev=+u.irEvent;if(irEvent!==null&&ev!==irEvent&&!(u.irError&&dropPair)){st.hint=null;settle=true;
   st.note=u.irError?'<b>That didn\u2019t load.</b> '+esc(u.irError):'<b>'+esc(SPACES[USER]?SPACES[USER].name:'Your IR')+'</b> loaded. '+(esc(capRemark()||u.irRemark||'')||'The graph shows its measured decay; drag a band to reshape it.');if(u.irError)errNote=st.note;
   st.irsLoading=false;st.irsBad=!!u.irError;st.irsMsg=u.irError?String(u.irError):(SPACES[USER]?SPACES[USER].name+' is playing.'+(u.irRemark?' '+String(u.irRemark):''):'');if(u.irError&&st.irsCur===st.irsAsked)st.irsCur=st.irsWas;}
  irEvent=ev;}
 // a value that isn't a number arrives as null, which + would read as 0
 for(var id in p){if(p[id]==null)continue;var v=+p[id];if(!isFinite(v))continue;lastSent[id]=v;var bi=BAND_ID.indexOf(id);if(bi>=0){st.bands[bi]=v;continue;}
  var ri=RBAND_ID.indexOf(id);if(ri>=0){st.rbands[ri]=v;continue;}if(id===LINK_ID){st.link=v>=0.5;if(st.link)st.side='L';continue;}
  var k=keyOf(id);if(!k)continue;if(k==='freeze'||k==='bypass')st[k]=v>=0.5;else st[k]=v;}
 if(u.spaceId!=null){var si=spaceIndex(String(u.spaceId));pendingSpace=si>=0?'':String(u.spaceId);if(si>=0){if(si!==st.sp){fadeFrom(st.sp);settle=true;}st.sp=si;lastUi.spaceId=String(u.spaceId);}}
 if(u.morphSpace!=null){st.morphId=String(u.morphSpace);lastUi.morphSpace=st.morphId;}
 if(u.locks!=null){st.locks={};String(u.locks).split(',').forEach(function(k){if(k&&P[k])st.locks[k]=true;});lastUi.locks=uiState(st).locks;}
 if(u.mode==='studio'||u.mode==='stage'){st.mode=u.mode;lastUi.mode=u.mode;}
 if(u.view==='plan'||u.view==='section'){st.view=u.view;lastUi.view=u.view;}
 if(u.graph==='decay'||u.graph==='eq'){st.graph=u.graph;lastUi.graph=u.graph;}
 if(u.skin&&SKINS.some(function(x){return x.id===u.skin;})){st.skin=u.skin;lastUi.skin=u.skin;}
 if(Array.isArray(u.outputs)&&u.outputs.length){var had=outputNames(st);st.outputs=u.outputs.map(function(o){return {name:String(o&&o.name||''),wet:!!(o&&o.wet)};});if(outputNames(st)!==had)st.spkSolo=[];}
 if(u.layout!=null)st.layout=String(u.layout);
 if(u.sidechain!=null)st.sidechain=String(u.sidechain);
 if(u.spotMoves!=null)st.spotMoves=!!u.spotMoves;
 if(Array.isArray(u.groupOuts))st.groupOuts=u.groupOuts.map(function(x){return x==null?'':String(x);});
 if(u.speakers!=null){st.speakers=parseSpeakers(String(u.speakers));lastUi.speakers=speakersText(st);}
 rigFromHost(u);
 if(settle)twStart(from);schedule();}

/* Meters arrive often; they update in place rather than through a full render. Each side's
   peak mark holds for a moment, then falls; a side that reaches full scale lights its lamp for
   two seconds. The held peaks and the lamps are kept in the state, so a redraw shows them too. */
function heldPeak(k,v,now){var h=st.mh[k];if(!h||v>=h.v){st.mh[k]={v:v,t:now};return v;}var over=now-h.t-1200;if(over>0){h.v-=over*0.024;h.t=now-1200;if(h.v<=v){h.v=v;h.t=now;}}return h.v;}
/* the host's tempo changed: a synced pre-delay shows its new length. The app's own is set here (desk.js),
   and what the plugin says of it only repeats that, late while it is being turned. */
function onTempo(m){if(!m||st.app)return;var b=+m.bpm||0;if(b===st.bpm)return;st.bpm=b;if(preSynced(st)||gateSynced(st)||echoSynced(st))schedule();}
function onMeters(m){if(!m)return;if(m.cpu)updateLoad(m.cpu);if(m.inL==null)return;st.inL=+m.inL;st.inR=+m.inR;st.outL=+m.outL;st.outR=+m.outR;
 var now=Date.now(),map={inL:st.inL,inR:st.inR,outL:st.outL,outR:st.outR},held={};
 for(var k in map){held[k]=heldPeak(k,map[k],now);if(map[k]>=-0.05)st.clip[k.slice(0,-1)]=now;}
 if(m.mic!=null)map.mic=st.mic=+m.mic;
 map['in']=Math.max(st.inL,st.inR);map.out=Math.max(st.outL,st.outR);held['in']=Math.max(held.inL,held.inR);held.out=Math.max(held.outL,held.outR);
 var bars=live.querySelectorAll('[data-m]');for(var a=0;a<bars.length;a++){var el=bars[a],v=map[el.getAttribute('data-m')];if(v!=null)el.style.width=meterPct(v).toFixed(0)+'%';}
 var mp=live.querySelectorAll('[data-mp]');for(var g=0;g<mp.length;g++){var hv=held[mp[g].getAttribute('data-mp')];if(hv!=null)mp[g].style.left=meterPct(hv).toFixed(0)+'%';}
 var txt=live.querySelectorAll('[data-mt]');for(var b=0;b<txt.length;b++){var v2=held[txt[b].getAttribute('data-mt')];if(v2!=null)txt[b].textContent=dbText(v2);}
 var ch=live.querySelectorAll('[data-mch]');for(var f=0;f<ch.length;f++)ch[f].classList.toggle('clip',clipLit(ch[f].getAttribute('data-mch'),now));
 if(Array.isArray(m.spk)){st.spkM=m.spk.map(Number);var sb=live.querySelectorAll('[data-spm]');for(var c=0;c<sb.length;c++){var sv=st.spkM[+sb[c].getAttribute('data-spm')];if(sv!=null)sb[c].style.width=meterPct(sv).toFixed(0)+'%';}}
 // Stage's meter per output channel
 var sm=live.querySelectorAll('[data-sm]');for(var d=0;d<sm.length;d++){var p=meterPct(chLevel(st,+sm[d].getAttribute('data-sm')));sm[d].style.height=p.toFixed(0)+'%';if(sm[d].nextElementSibling)sm[d].nextElementSibling.style.bottom=Math.min(98,p+4).toFixed(0)+'%';}
 var smt=live.querySelectorAll('[data-smt]');for(var e=0;e<smt.length;e++)smt[e].textContent=dbText(chLevel(st,+smt[e].getAttribute('data-smt')));}
/* the CPU readout changes in place: its words and its state class, nothing else redrawn */
function updateLoad(c){var was=loadState(st);noteLoad(st,c,Date.now());var k=loadState(st);
 if(k!==was&&(k==="over"||was==="over")){renderLive();return;}
 var el=live.querySelectorAll('[data-ld]');for(var i=0;i<el.length;i++){el[i].textContent=loadWords(st);el[i].className='ld ld-'+k;}}
function clipLit(n,now){return now-(st.clip[n]||0)<2000;}

/* ---- Match a room: the plugin listens to a recording and reports the decay it heard ---- */
var BAND_NAMES=['63 Hz','125 Hz','250 Hz','500 Hz','1 kHz','2 kHz','4 kHz','8 kHz'];
function onMatched(m){if(!m)return;st.hint=null;var from=twSnap();
 if(m.listening)st.note='<b>Listening to '+esc(m.file||'the recording')+'</b> for the room\u2019s decay.';
 else if(m.error)errNote=st.note='<b>No match.</b> '+esc(m.error);
 else if(Array.isArray(m.bands)&&m.bands.length===8){var si=spaceIndex(String(m.spaceId||''));if(si>=0)changeSpace(si);
  st.bands=m.bands.map(function(b){return clamp(+b||1,0.1,20);});st.rbands=st.bands.slice();
  var missed=(m.heard||[]).map(function(n,i){return +n>0?null:BAND_NAMES[i];}).filter(Boolean);
  st.note='<b>Matched'+(si>=0?' to '+esc(SPACES[si].name):'')+'.</b> '+st.bands[4].toFixed(1)+' s at 1 kHz, as heard in '+esc(m.file||'the recording')+'.'+
   (missed.length?' '+missed.join(', ')+(missed.length>1?' are':' is')+' estimated.':' Drag a band to adjust.');}
 else return;
 twStart(from);renderLive();sync();syncUi();}

/* ---- the skin picker ---- */
function pickerHTML(){var ts=Object.assign({},st,{browse:false,adv:false,skins:false,hint:null,note:null,licence:{state:'licensed'}});
 var thumb=function(x){return screenHTML(x.id,ts).replace(/ data-fid="[^"]*"/g,'').replace(/tabindex="0"/g,'tabindex="-1"');};
 return '<div class="skins" role="dialog" aria-modal="true" aria-label="Choose a look" tabindex="-1" data-fid="dlg-skins"><div class="hd"><h2>Choose a look</h2><span>Twelve looks over the same controls. Every value stays where it is.</span><button data-act="skins" aria-label="Close">Close</button></div>'+
  '<div class="grid">'+SKINS.map(function(x){return '<div class="sk" role="button" tabindex="0" data-act="skin" data-v="'+x.id+'" aria-current="'+(x.id===st.skin)+'" aria-label="'+x.name+', '+x.tag.toLowerCase()+'"><div class="fr" inert>'+thumb(x)+'</div><div class="t"><b>'+x.name+'</b><span>'+x.tag+'</span></div></div>';}).join('')+'</div>'+
  '<div class="ft">Click the Drenched name in any look to come back here. The look is '+forApp('saved with this instance','saved with the session')+' and becomes the default for new ones.</div></div>';}

/* ---- capturing a space: the plugin plays a sweep and records the room, or is given what a
   recorder or phone recorded there, of a sweep it saved or of a clap ---- */
st.capture=false;st.cap={where:'here',method:'sweep',speakers:1,sweep:10,tail:6,level:-12,listen:10};st.capStatus=capStage('idle','');
var CAP_OPTS={where:[['here','This track'],['away','A recorder or phone']],method:[['sweep','Sine sweep'],['clap','Hand clap']],listen:[[5,'5 s'],[10,'10 s'],[20,'20 s']],speakers:[[1,'Left only'],[2,'Left, then right']],sweep:[[5,'5 s'],[10,'10 s'],[20,'20 s']],tail:[[3,'3 s'],[6,'6 s'],[12,'12 s']],level:[[-24,'\u221224 dB'],[-18,'\u221218 dB'],[-12,'\u221212 dB'],[-6,'\u22126 dB']]};
var CAP_ROWS=[['where','Record with','A recorder or phone needs no computer in the room.'],['method','Method','A sweep gives the cleanest result. A clap needs no speakers and is quick to try.'],['listen','Listen for','Long enough to clap and let the room fall silent. Clap again if one goes wrong; the best clap is kept.'],['speakers','Speakers','Left, then right gives true stereo when you record with two microphones.'],['sweep','Sweep length','A longer sweep rises further above background noise.'],['tail','Ring-out','Make it longer than the room takes to fall silent.'],['level','Sweep level','Start low. Aim for a mic peak around \u221212 dB.']];
var CAP_SHOWN={here:{sweep:['speakers','sweep','tail','level'],clap:['listen']},away:{sweep:['speakers','sweep','tail'],clap:[]}};
/* the file for one speaker is mono, so which one plays it is up to whoever plays it */
function capOpts(k){return k==='speakers'&&st.cap.where==='away'?[[1,'One speaker'],CAP_OPTS[k][1]]:k==='where'&&st.app?[['here','This computer'],CAP_OPTS[k][1]]:CAP_OPTS[k];}
/* and it can be recorded with any number of microphones */
function capHint(r){return r[0]==='speakers'&&st.cap.where==='away'?'Left, then right gives true stereo with two microphones and true surround with more.':r[2];}
function capStage(stage,message){return {stage:stage,progress:0,peakDb:-100,message:message,recording:false,loaded:false,remark:''};}
function capBusy(){var g=st.capStatus.stage;return g==='playing'||g==='working';}
/* whether the progress bar is moving: the sweep plays, or a recording is being gone through */
function capMoving(){var cs=st.capStatus;return cs.stage==='playing'||(cs.stage==='working'&&cs.recording);}
function capDone(){return (clamp(st.capStatus.progress,0,1)*100).toFixed(1)+'%';}
function capReads(){var cs=st.capStatus,p=cs.peakDb;return cs.recording?Math.floor(clamp(cs.progress,0,1)*100)+'%':p<=-99?'Mic peak: nothing yet':'Mic peak '+dbText(p)+' dB';}
function capRows(){return CAP_ROWS.filter(function(r){return r[0]==='where'||r[0]==='method'||CAP_SHOWN[st.cap.where][st.cap.method].indexOf(r[0])>=0;});}
function capIntro(away,clap){var own=forApp(' for this instance','');return (away?clap?
   ['Record a hand clap in the room with anything, then load the recording. Drenched turns the best clap in its first three minutes into an impulse response'+own+'.','Clap sharply where the sound should come from, then keep still and quiet while the room rings out. Turn off the recorder\u2019s automatic level and noise reduction.']:
   ['Save the sweep, play it in the room from any speaker and record it there. Then load the recording, and Drenched turns it into an impulse response'+own+'.','Start recording before the sweep and stop once its last chirp has died away. Turn off the recorder\u2019s automatic level and noise reduction, and record a WAV at 48 kHz if you can.']:clap?
   ['Drenched listens through your microphone while you clap once where the sound should come from, then turns the best clap into an impulse response'+own+'.',forApp('Put Drenched on a track whose input is the room microphone. ','')+'Clap sharply, keep still and quiet while the room rings out.']:
   ['Drenched plays a sweep through your speakers, records it with your microphone and turns the recording into an impulse response'+own+'.',forApp('Put Drenched on a track whose input is the room microphone, turn input monitoring on, and set your speakers to a comfortable level.','Set your speakers to a comfortable level first.')]).map(function(p){return '<p>'+p+'</p>';}).join('');}
/* In the standalone app a capture sees to the input itself: capInput says whether it 'waits' for it or has it 'on',
   and capMine whether it was the capture that switched it on, and switches it off again. */
var capInput='',capMine=false;
function capMic(busy){return '<div class="cr"><span class="cl">Microphone</span><span class="cap-m"><b>'+esc(st.app.microphone||'None')+'</b><button class="dk-b" data-act="audio"'+(busy?' disabled':'')+'>Audio settings</button></span><small>'+(st.app.input==='on'&&!capMine?'It is on already, and stays on.':'It goes on for the capture, and off again afterwards.')+'</small></div>';}
function capStart(){if(!JUCE){capFail('Capturing works inside the plugin, where Drenched can reach your speakers and microphone.');return;}
 if(st.app&&st.app.input!=='on'){capMine=st.app.input==='off';capInput='waits';st.capStatus=capStage('playing','Waiting for the microphone\u2026');deskSend('input',{on:true});return;}
 st.capStatus=capStage('playing','');JUCE.emitEvent('startCapture',{method:st.cap.method,listenSeconds:st.cap.listen,speakers:st.cap.speakers,sweepSeconds:st.cap.sweep,tailSeconds:st.cap.tail,levelDb:st.cap.level});}
function capInputDone(){capInput='';if(capMine)deskSend('input',{on:false});capMine=false;}
/* after what the app says of its input, and what the plugin says of the capture; true while the input is the capture's */
function capFollow(){var its=!!capInput,a=st.app;
 if(capInput==='waits'){if(a.input==='on'){capInput='on';capStart();}else if(a.input==='off'&&a.message){capMine=false;capInputDone();capFail(a.message.title+'.');}}
 else if(capInput==='on'&&st.capStatus.stage!=='playing')capInputDone();
 return its;}
/* how long the saved file plays, with its chirps and the silence round them (see sweepFileSignal) */
function capFileSeconds(c){return Math.round(c.speakers*(c.sweep+c.tail)+(c.speakers===2?5.45:3.1));}
function captureHTML(){var c=st.cap,cs=st.capStatus,busy=capBusy(),clap=c.method==='clap',away=c.where==='away';
 var rows=capRows().map(function(r){return '<div class="cr"><span class="cl" id="cl-'+r[0]+'">'+r[1]+'</span><span class="seg" role="radiogroup" aria-labelledby="cl-'+r[0]+'">'+capOpts(r[0]).map(function(o){return '<button role="radio" data-act="capopt" data-k="'+r[0]+'" data-v="'+o[0]+'" aria-checked="'+(c[r[0]]===o[0])+'"'+(busy?' disabled':'')+'>'+o[1]+'</button>';}).join('')+'</span><small>'+capHint(r)+'</small></div>';}).join('');
 var status=capMoving()?'<div class="cpr"><span class="bar"><i data-cap="p" style="width:'+capDone()+'"></i></span><em data-cap="pk">'+capReads()+'</em></div><span>'+esc(cs.message)+'</span>'
  :cs.stage==='working'?'<span>Working out the impulse response.</span>'
  :cs.message?'<span class="'+(cs.stage==='failed'?'err':'')+'">'+esc(cs.message)+'</span>'+(cs.remark?'<span class="rmk">'+esc(cs.remark)+'</span>':'')
  :away&&!clap?'<span>To load a recording, leave these as they are: Drenched can tell which sweep it holds.</span>':'';
 var action=cs.stage==='playing'?'<button class="cgo stop" data-act="capstop">Stop capture</button>'
  :capMoving()?'<button class="cgo stop" data-act="capstop">Stop</button>'
  :cs.stage==='working'?'<button class="cgo" disabled>Working\u2026</button>'
  :away?(clap?'':'<button class="cgo" data-act="capsave">Save the sweep</button>')+'<button class="cgo'+(clap?'':' stop')+'" data-act="capload">Load the recording\u2026</button><span class="ct">'+(clap?'You can also drop the recording on the window.':'It plays for '+capFileSeconds(c)+' seconds. You can also drop the recording on the window.')+'</span>'
  :'<button class="cgo" data-act="capstart">Start capture</button><span class="ct">Takes '+(clap?c.listen:c.speakers*(c.sweep+c.tail))+' seconds. Captures are saved in Documents, Drenched, Captures.</span>';
 return '<div class="cap cpt" role="dialog" aria-modal="true" aria-labelledby="cap-h" tabindex="-1" data-fid="dlg-cap"><div class="cbox"><div class="chd"><h2 id="cap-h">Capture a space</h2><button class="cx" data-act="capture" aria-label="Close">Close</button></div>'+
  capIntro(away,clap)+(st.app&&!away?capMic(busy):'')+rows+'<div class="cst">'+status+'</div><div class="cft">'+action+'</div></div></div>';}
/* progress arrives often, so it is drawn in place */
function capMove(){var bar=live.querySelector('[data-cap="p"]'),pk=live.querySelector('[data-cap="pk"]');if(bar)bar.style.width=capDone();if(pk)pk.textContent=capReads();}
/* what a capture came to: on the main display if its window has been closed meanwhile */
function capTell(){var cs=st.capStatus;if(st.capture)return;
 if(cs.stage==='failed'){st.hint=null;errNote=st.note='<b>No space captured.</b> '+esc(cs.message);}
 else if(cs.remark){cs.unseen=true;st.hint=null;st.note='<b>Captured.</b> '+esc(cs.remark);}}
function capFail(message){st.capStatus=capStage('failed',message);capTell();}
/* what there is to say about the space that has just loaded, if it is the one captured last */
function capRemark(){var cs=st.capStatus,u=SPACES[USER];return cs.loaded&&cs.remark&&u&&cs.message.indexOf(u.name)>=0?cs.remark:'';}
function onCapture(m){if(!m)return;var was=st.capStatus,wasBusy=capBusy(),cs=st.capStatus=capStage(String(m.stage||'idle'),String(m.message||''));dropRec=false;
 cs.progress=+m.progress||0;cs.peakDb=m.peakDb==null?-100:+m.peakDb;cs.recording=!!m.recording;cs.loaded=!!m.loaded;cs.remark=String(m.remark||'');capFollow();
 if(capMoving()&&was.stage===cs.stage&&was.message===cs.message){capMove();return;}
 // A finished capture loads straight away: close, so the room and its decay are in view, unless
 // there is something to say about it.
 if(was.stage==='working'&&cs.loaded&&!cs.remark)st.capture=false;
 if(wasBusy&&!capBusy())capTell();
 renderLive();}

/* ---- Describe a room: a few words, or a photograph, become a modelled space. The plugin reads
   the words (or looks at the picture, on this computer) and says what it made of them; the
   window shows that as you type, and Hear it makes the room the space. ---- */
st.desc=false;st.descWords='';st.descRead=null;st.descBusy=null;var descT=0,descSent=null;
/* the space list is rebuilt around the chosen space, so its index is found again by id */
function recompose(fn){var id=SPACES[st.sp]?SPACES[st.sp].id:'';fn();var i=spaceIndex(id);st.sp=i>=0?i:clamp(st.sp,0,SPACES.length-1);}
/* without the plugin (previews and tests) a plain room stands in for whatever is typed */
function localDescribe(w){var n=w.charAt(0).toUpperCase()+w.slice(1);return {name:n.length>48?n.slice(0,45)+'...':n,kind:'room',place:'a room',W:5,D:7,H:2.8,mat:'Plaster, wood',bands:[1.1,1.1,1.3,1.8,2.3,2.2,1.5,0.9],pre:4,dist:40,el:55,words:w,understood:[],known:false,from:'words'};}
function descPreview(){var w=st.descWords.trim();if(w===descSent)return;descSent=w;if(!w){st.descRead=null;schedule();return;}if(JUCE)JUCE.emitEvent('describe',{words:w,apply:false});else{st.descRead=localDescribe(w);schedule();}}
function descApply(){var w=st.descWords.trim();if(!w||st.descBusy)return;if(JUCE)JUCE.emitEvent('describe',{words:w,apply:true});else onDescribed(Object.assign(localDescribe(w),{applied:true}));}
function descLine(r){var what=r.known?r.place:'a plain room',dims=f1(+r.W)+' \u00d7 '+f1(+r.D)+' \u00d7 '+f1(+r.H)+' m';
 return '<b>'+esc(what.charAt(0).toUpperCase()+what.slice(1))+'</b>, '+dims+(r.mat?', '+esc(String(r.mat).toLowerCase()):'')+'. Rings '+f1(decayOf(r.bands))+' s at 1 kHz'+(+r.pre>=1?', first reflection after '+Math.round(+r.pre)+' ms':'')+'.';}
function descWords(r){if(r.from==='photo'&&Array.isArray(r.seen)&&r.seen.length){var seen=r.seen.slice(0,3).map(function(c,i){return (i?'':'')+esc(c.name)+' ('+Math.round(+c.probability*100)+'%)';});return 'Looked like '+seen.join(', ')+'.';}
 if(r.understood&&r.understood.length)return 'Understood: '+r.understood.map(function(w){return '<em>'+esc(w)+'</em>';}).join(', ')+'.';
 return 'No word here names a kind of room, so a plain room stands in. Try bathroom, church, car park, cave or forest, a size, a material and how it sounds.';}
function describeHTML(){var w=st.descWords,r=st.descRead,busy=st.descBusy;
 var read=busy?'<span>Looking at <b>'+esc(busy)+'</b> for the kind of room it shows\u2026</span>'
  :r?'<span>'+descLine(r)+'</span>'+sparkSVG(r.bands)+'<small id="desc-w">'+descWords(r)+'</small>'
  :'<span>Say what kind of room it is, how big, what it is made of and how it sounds: <b>small tiled bathroom</b>, <b>stone cathedral, long and narrow</b>, <b>carpeted living room, 5 by 4 metres</b>.</span>';
 return '<div class="cap dsc" role="dialog" aria-modal="true" aria-labelledby="desc-h" tabindex="-1" data-fid="dlg-desc"><div class="cbox"><div class="chd"><h2 id="desc-h">Describe a room</h2><button class="cx" data-act="describe" aria-label="Close">Close</button></div>'+
  '<input id="desc-q" class="dsc-q" data-fid="desc-q" data-in="descWords" type="text" value="'+esc(w)+'" placeholder="small tiled bathroom" maxlength="400" autocomplete="off" spellcheck="false" aria-label="Describe the room" aria-describedby="desc-r"'+(busy?' disabled':'')+'>'+
  '<div class="dsc-read" id="desc-r" aria-live="polite">'+read+'</div>'+
  '<div class="cft"><button class="cgo" data-act="describego"'+(busy||!w.trim()?' disabled':'')+'>Hear it</button><button class="cgo stop" data-act="photo"'+(busy?' disabled':'')+'>Photograph\u2026</button><span class="ct">Or drop a photograph of the room on the window. Nothing leaves this computer.</span></div></div></div>';}
function onDescribed(m){if(!m)return;st.hint=null;
 if(m.looking){st.descBusy=String(m.name||'the picture');st.note='<b>Looking at '+esc(st.descBusy)+'</b> for the kind of room it shows.';}
 else if(m.error){st.descBusy=null;errNote=st.note='<b>'+esc(m.name||'That picture')+'</b> couldn\u2019t be read: '+esc(m.error)+'.';}
 else if(m.applied&&Array.isArray(m.bands)&&m.bands.length===8){st.descBusy=null;var from=twSnap();recompose(function(){setDescribedSpace(m);});changeSpace(DESCRIBED);
  if(!st.locks.dist)st.dist=clamp(+m.dist||40,0,100);if(!st.locks.el)st.el=clamp(+m.el||55,0,100);
  st.descWords=String(m.words||'');descSent=st.descWords;st.descRead=m;st.desc=false;
  st.note='<b>'+esc(m.name)+'.</b> '+descLine(m)+' '+descWords(m)+' Drag the graph or the controls to adjust it.';twStart(from);renderLive();sync();syncUi();return;}
 else if(Array.isArray(m.bands)&&m.bands.length===8){st.descRead=m;}
 schedule();}

/* ---- credits: who made each recorded space, each photograph, the test sounds and the scene model, and their licences ---- */
st.credits=false;
/* The recordings the test sounds are cut from (NOTICE.md, Test sounds). */
var DRY=[
 {credit:'Will John Cassidy, Russell Mason, Pedro Llad\u00f3 and Enzo De Sena, University of Surrey, and Philip Coleman and Satvik Venkatesh, L-Acoustics: Anechoic Pop-Rock Recordings (2026)',licence:'CC BY 4.0',source:'https://zenodo.org/records/24696828',spaces:['Drums','Snare'],changes:'Single hits of the kit, the drums in a beat of our own; mono, set to a common level.'},
 {credit:'Qingyang Xi, Rachel M. Bittner, Xuzhou Ye and Juan P. Bello, New York University, and Johan Pauwels, Queen Mary University of London: GuitarSet (2019)',licence:'CC BY 4.0',source:'https://zenodo.org/records/3371780',spaces:['Guitar'],changes:'One phrase, faded, set to a common level.'},
 {credit:'Dario D\u2019Orazio, University of Bologna: Anechoic recordings of Italian opera (2020)',licence:'CC BY 4.0',source:'https://zenodo.org/records/3628247',spaces:['Voice','Orchestra'],changes:'Two passages of Verdi, faded, made mono, set to a common level.'},
 {credit:'Peter Kabal, McGill University: TSP Speech Database \u00a9 2018',licence:'BSD-2-Clause (its text is in Third-party licences.txt, installed with Drenched)',source:'https://www.mmsp.ece.mcgill.ca/Documents/Data/',spaces:['Speech'],changes:'One sentence, faded, set to a common level.'}];
function creditList(rows){return '<ul class="crl">'+rows.map(function(r){return '<li><b>'+esc(r.credit)+'</b><span>'+esc(r.licence)+(r.source?', '+esc(r.source):'')+'</span><small>'+esc(r.spaces.join('; '))+'</small>'+(r.changes?'<small>Changes: '+esc(r.changes)+'</small>':'')+'</li>';}).join('')+'</ul>';}
/* the rooms of Look around whose recordings are here, one row for each dataset their pictures came with */
function aroundCredits(){var by={},rows=[];LIBRARY.forEach(function(x){var a=aroundOf(x),k=x.credit;if(!a)return;if(!by[k])rows.push(by[k]={credit:k,licence:a.licence,source:x.source,changes:a.did,spaces:[]});if(by[k].spaces.indexOf(a.room)<0)by[k].spaces.push(a.room);});return rows;}
function creditsHTML(){var seen={},rows=[],around=aroundCredits();LIBRARY.forEach(function(x){var k=x.credit+'|'+x.licence+'|'+x.source+'|'+x.changes;if(!x.credit||seen[k])return;seen[k]=[];rows.push({credit:x.credit,licence:x.licence,source:x.source,changes:x.changes,spaces:seen[k]});});
 LIBRARY.forEach(function(x){var k=x.credit+'|'+x.licence+'|'+x.source+'|'+x.changes;if(seen[k])seen[k].push(x.name);});
 var model='<ul class="crl"><li><b>Places365 scene recognition model (ResNet-18 with scene attributes): Bolei Zhou, Agata Lapedriza, Aditya Khosla, Aude Oliva and Antonio Torralba, MIT CSAIL (2017)</b><span>CC BY, places2.csail.mit.edu</span><small>Looks at a photograph in Describe a room. Zhou et al., Places: A 10 million Image Database for Scene Recognition, IEEE TPAMI 2017.</small><small>Changes: weights quantised to 8 bits and batch normalisation folded in, for the plugin\u2019s own reader.</small></li></ul>';
 return '<div class="cap crd" role="dialog" aria-modal="true" aria-labelledby="crd-h" tabindex="-1" data-fid="dlg-crd"><div class="cbox"><div class="chd"><h2 id="crd-h">Recording credits</h2><button class="cx" data-act="credits" aria-label="Close">Close</button></div>'+
  '<p>The recorded spaces, the photographs of them and the test sounds are used under the licences below. Thank you to everyone who made and shared them.</p>'+
  '<div class="crs" role="region" data-fid="crd-list" tabindex="0" aria-label="Credits and licences"><h3>Recordings</h3>'+(rows.length?creditList(rows):'<p>This build has no recorded spaces.</p>')+'<h3>Photographs of the spaces</h3>'+creditList(PHOTOS)+(around.length?'<h3>Photographs in Look around</h3>'+creditList(around):'')+'<h3>Test sounds</h3>'+creditList(DRY)+'<h3>The scene model that reads photographs</h3>'+model+'</div>'+
  '<p>The other pictures are photorealistic illustrations made with AI (Google Gemini; OpenAI GPT Image for the chapel, car park, live room, Tyndaris, Gdynia and Sant Climent de Ta\u00fcll; Z-Image for the car, the House of Commons, the rooms in Oxford, most of those in Rochester and the things in Through) for Drenched, not photographs. Each recorded space\u2019s was made from a description of that room: an impression of it, not how it looks exactly. The modelled spaces, your own IR and the welcome show a kind of space.</p></div></div>';}

/* ---- what's new (news.js): what changed, marked where it came after the last look on this computer
   (st.newsFrom, as it was when the page opened, so the marks are still there on coming back from a
   window an entry opened), and the name of a newer Drenched when the list of spaces told of one ---- */
st.news=false;st.newsSeen=0;st.newsFrom=0;st.about={version:'',build:0};st.latest=null;
function newsRead(){if(st.newsSeen>=NEWS_LATEST)return;st.newsSeen=NEWS_LATEST;if(JUCE)JUCE.emitEvent('prefs',{news:NEWS_LATEST});}
function openNews(){st.news=true;newsRead();}
function newsHTML(){var n=newsAfter(st.newsFrom),v=st.about.version;
 return '<div class="cap crd nws" role="dialog" aria-modal="true" aria-labelledby="nws-h" tabindex="-1" data-fid="dlg-nws"><div class="cbox"><div class="chd"><h2 id="nws-h">What\u2019s new</h2><button class="cx" data-act="news" aria-label="Close">Close</button></div>'+
  (st.latest?'<p class="nws-out"><b>Drenched '+esc(st.latest.version)+' is out.</b> Get it where you got this one, and install it over the top. Your projects, presets and downloads stay.</p>':'')+
  '<p>'+(v?'You have Drenched '+esc(v)+(st.about.build?', build '+st.about.build:'')+'. ':'')+(n&&st.newsFrom?n+(n===1?' new thing is':' new things are')+' marked below.':'The latest additions, with a button to try them.')+'</p>'+
  '<div class="crs" role="region" data-fid="nws-list" tabindex="0" aria-label="What changed">'+NEWS.map(function(g){return '<h3>'+esc(g[0])+'</h3><ul class="crl">'+g[1].map(function(x){
   return '<li><div><b>'+esc(x[1])+(st.newsFrom&&x[0]>st.newsFrom?' <em>New</em>':'')+'</b><span>'+esc(x[2])+'</span></div>'+(x[3]?'<button data-act="newsgo" data-v="'+x[3]+'">Open '+esc(x[4])+'</button>':'')+'</li>';}).join('')+'</ul>';}).join('')+'</div></div></div>';}

/* ---- each speaker's reverb level and delay, its mute and a solo, with a meter per output ---- */
st.spk=false;st.speakers=[];st.spkSolo=[];st.outputs=[{name:'L',wet:true},{name:'R',wet:true}];st.spkM=[];
var SPK_LEVEL={min:-60,max:12},SPK_DELAY={min:0,max:100};
/* saved as a level and a delay for each. A muted one's level is off, which is what a Drenched from before
   Mute plays, and the level it has without its mute comes third. In st.speakers: level, delay, muted. */
function parseSpeakers(t){return t?t.split(';').map(function(p){var v=p.trim().split(/\s+/),m=v.length>2;return [clamp(+v[m?2:0]||0,SPK_LEVEL.min,SPK_LEVEL.max),clamp(+v[1]||0,SPK_DELAY.min,SPK_DELAY.max),m];}):[];}
function speakerOf(s,i){return s.speakers[i]||[0,0,false];}
function setSpeaker(i,v){while(st.speakers.length<=i)st.speakers.push([0,0,false]);st.speakers[i]=v;}
function outputNames(s){return s.outputs.map(function(o){return o.name;}).join();}
function speakersText(s){var n=s.outputs.length,parts=[],any=false;for(var i=0;i<n;i++){var v=speakerOf(s,i);any=any||v[0]!==0||v[1]!==0||v[2];parts.push(v[2]?SPK_LEVEL.min+' '+v[1]+' '+v[0]:v[0]+' '+v[1]);}return any?parts.join(';'):'';}
function spkLevelText(l){return l<=SPK_LEVEL.min?'Off':(l>0?'+':l<0?'\u2212':'')+Math.abs(l).toFixed(1)+' dB';}
function isAmbisonicOut(s){return /^Ambisonics/.test(String(s.layout||''));}
function speakersHTML(){if(isAmbisonicOut(st))return '<div class="cap spkd" role="dialog" aria-modal="true" aria-labelledby="spk-h" tabindex="-1" data-fid="dlg-spk"><div class="cbox"><div class="chd"><h2 id="spk-h">Reverb speakers</h2><button class="cx" data-act="speakers" aria-label="Close">Close</button></div>'+
  '<p>Your output is '+esc(st.layout)+', a sound field rather than speakers, so the reverb has no level or delay per speaker here. Your Ambisonic decoder or renderer places the speakers.</p></div></div>';
 var solo=st.spkSolo,rows=st.outputs.map(function(o,i){var v=speakerOf(st,i),m=st.spkM[i]==null?-60:st.spkM[i],nm=esc(o.name||String(i+1)),alone=solo.indexOf(i)>=0;
  return '<div class="spr'+(o.wet&&(solo.length?!alone:v[2])?' off':'')+'"><b>'+nm+'</b><span class="bar" aria-hidden="true"><i data-spm="'+i+'"'+barAt('width',meterPct(m))+'></i></span>'+
   (o.wet?'<input data-fid="spl-'+i+'" data-spk="'+i+'" data-f="l" aria-label="'+nm+' reverb level" value="'+spkLevelText(v[0])+'"><input data-fid="spd-'+i+'" data-spk="'+i+'" data-f="d" aria-label="'+nm+' reverb delay" value="'+(+v[1]).toFixed(1)+' ms"><button data-act="spkmute" data-fid="spm-'+i+'" data-i="'+i+'" aria-pressed="'+!!v[2]+'" aria-label="Mute the reverb in '+nm+'">Mute</button><button data-act="spksolo" data-fid="sps-'+i+'" data-i="'+i+'" aria-pressed="'+alone+'" aria-label="Solo the reverb in '+nm+'">Solo</button>'
    :'<span class="spn">No reverb on the LFE</span>')+'</div>';}).join('');
 return '<div class="cap spkd" role="dialog" aria-modal="true" aria-labelledby="spk-h" tabindex="-1" data-fid="dlg-spk"><div class="cbox"><div class="chd"><h2 id="spk-h">Reverb speakers</h2><button class="cx" data-act="speakers" aria-label="Close">Close</button></div>'+
  '<p>Set the reverb\u2019s level and delay in each speaker: push the rears later and quieter for depth, or line the room up with speakers at different distances. The dry sound is not changed.</p>'+
  '<div class="sph"><span>Speaker</span><span>Output</span><span>Level</span><span>Delay</span></div><div class="spl">'+rows+'</div>'+
  '<div class="cft"><button class="cgo stop" data-act="spkreset">Reset all</button><span class="ct">'+(solo.length?'Only the reverb in '+(solo.length>1?solo.length+' speakers':esc(st.outputs[solo[0]].name))+' plays, without the dry sound, until this window closes.':'Levels from Off to +12 dB, delays up to 100 ms. Saved with the session.')+'</span></div></div></div>';}

/* ---- the wet EQ window: the same graph as the main display, with each band's values to type,
   its shape, Solo and Remove, and Add band. Twelve bands at most; a band off is not shown. ---- */
st.eq=false;st.eqCur=null;st.eqSolo=null;st.graph='decay';var EQ_Q_SPAN=100;
function eqKey(i,c){return 'eq'+(i+1)+c;}
function eqHTML(){var cur=st.eqCur,shown=eqShown(st),free=eqFree(st);
 var rows=shown.map(function(i){var n=i+1,bell=eqBell(st,i),sh=eqShape(st,i);
  return '<div class="eqr'+(i===cur?' cur':'')+(i===st.eqSolo?' solo':'')+'" data-eqr="'+i+'"><b>'+n+'</b><span class="seg eqsh" role="group" aria-label="Band '+n+' shape">'+EQ_SHAPES.map(function(nm,k){return '<button data-act="eqshape" data-v="'+k+'" data-i="'+i+'" aria-pressed="'+(sh===k)+'">'+nm+'</button>';}).join('')+'</span>'+
   roEl(st,eqKey(i,'f'))+roEl(st,eqKey(i,'g'))+(bell?roEl(st,eqKey(i,'q')):'<em title="A shelf has a fixed slope">\u2013</em>')+
   '<button class="eqsl" data-act="eqsolo" data-i="'+i+'" aria-pressed="'+(st.eqSolo===i)+'" aria-label="Solo band '+n+'">Solo</button><button class="eqrm" data-act="eqremove" data-i="'+i+'" aria-label="Remove band '+n+'">Remove</button></div>';}).join('');
 return '<div class="cap eqd" role="dialog" aria-modal="true" aria-labelledby="eq-h" tabindex="-1" data-fid="dlg-eq"><div class="cbox"><div class="chd"><h2 id="eq-h">Wet EQ</h2><button class="cx" data-act="eq" aria-label="Close">Close</button></div>'+
  '<p>Up to twelve bands shape the reverb alone, after the wet low cut and high cut: each a low shelf, a bell or a high shelf. The dry sound is not changed'+forApp(', and every value can be automated','')+'. Solo listens to one band\u2019s part of the reverb on its own.</p>'+
  '<div class="eqw">'+eqSVG(st,728,236,cur)+'</div>'+
  '<div class="eqt" role="group" aria-label="Bands"><div class="eqr hd"><b></b><span>Shape</span><span>Frequency</span><span>Gain</span><span>Q</span><span></span><span></span></div>'+(rows||'<div class="eqe">No bands. Add one, or double-click the graph.</div>')+'</div>'+
  '<div class="cft"><button class="cgo" data-act="eqadd"'+(free<0?' disabled':'')+'>Add band</button><button class="cgo stop" data-act="eqreset"'+(eqFlat(st)&&shown.length===6?' disabled':'')+'>Reset to flat</button><button class="cgo stop" data-act="eqtame">Tame ringing</button><span class="ct" role="status">'+(st.eqMsg?esc(st.eqMsg):'Drag a point for frequency and gain, with Shift for fine steps. Scroll over a bell, or drag it with Alt, for Q. Double-click a point for 0 dB, or an empty spot to add a band.')+'</span></div></div></div>';}
function eqSet(i,c,v){setParam(st,eqKey(i,c),v);st.eqCur=i;}
function eqReset(){for(var i=0;i<EQ_N;i++){eqSet(i,'f',EQ_DEF[i][0]);eqSet(i,'g',0);eqSet(i,'q',EQ_DEF[i][1]);eqSet(i,'s',EQ_DEF[i][2]);eqSet(i,'o',i<6?1:0);}st.eqCur=null;st.eqSolo=null;st.hint=null;st.note='<b>Wet EQ flat.</b> The reverb plays as recorded, with the first six bands back on the graph.';}
/* a new band: the first one free, a bell where asked (or at 1 kHz, 0 dB), and it is the one chosen */
function eqAdd(f,g){var i=eqFree(st);if(i<0){st.note='<b>All twelve bands are in use.</b> Remove one to add another.';return -1;}
 eqSet(i,'f',f!=null?f:1000);eqSet(i,'g',g!=null?g:0);eqSet(i,'q',0.9);eqSet(i,'s',1);eqSet(i,'o',1);st.eqCur=i;st.note='<b>Band '+(i+1)+' added.</b> Drag it, or use its shape, Solo and Remove above the graph.';return i;}
/* Tame ringing: the plugin finds where the reverb's tail rings on, and each gets a narrow cut in
   a band of its own. One already cut there is left as it is, so asking twice cuts once. While it
   listens, eqWait is the snapshot (A or B) that asked; what it says is let go if that is no longer
   the one in use, or the window has closed. */
st.eqMsg='';st.eqWait=null;
function eqTame(){if(!JUCE){st.eqMsg='Drenched listens to the room for this inside the plugin.';return;}if(st.eqWait)return;st.eqWait=st.slot;st.eqMsg='Listening to the tail\u2026';JUCE.emitEvent('eqRinging',{});}
function eqCutAt(f){return eqShown(st).some(function(i){return eqBell(st,i)&&st[eqKey(i,'g')]<0&&Math.abs(Math.log2(st[eqKey(i,'f')]/f))<1/12;});}
function onRinging(m){var asked=st.eqWait,done=[],had=0,full=false;st.eqWait=null;if(!m||!asked)return;
 if(!st.eq||asked!==st.slot){st.eqMsg='';renderLive();return;}
 if(!Array.isArray(m.list)){st.eqMsg='The room is still being worked out. Try again in a moment.';renderLive();return;}
 m.list.forEach(function(r){var f=+(r&&r.f),g=+(r&&r.g),q=+(r&&r.q);if(!(f>0)||!(g<0)||!(q>0)||!isFinite(f+g+q))return;
  if(eqCutAt(f)){had++;return;}var i=eqFree(st);if(i<0){full=true;return;}
  eqSet(i,'f',clamp(f,20,20000));eqSet(i,'g',clamp(g,-18,0));eqSet(i,'q',clamp(q,0.1,10));eqSet(i,'s',1);eqSet(i,'o',1);done.push(f);});
 st.hint=null;st.eqMsg=done.length?'Cut where the room rings on: '+done.sort(function(a,b){return a-b;}).map(function(f){return f<1000?Math.round(f)+' Hz':(f/1000).toFixed(1)+' kHz';}).join(', ')+'. '+(full?'All twelve bands are now in use, so some are left.':'Ease a cut if the room loses its character.')
  :full?'All twelve bands are in use. Remove one first.':had?'What rings here is already cut.':'Nothing in this room rings on more than the rest.';
 renderLive();sync();syncUi();}
function eqRemove(i){eqSet(i,'o',0);eqSet(i,'g',0);eqSet(i,'f',EQ_DEF[i][0]);eqSet(i,'q',EQ_DEF[i][1]);eqSet(i,'s',EQ_DEF[i][2]);if(st.eqSolo===i)st.eqSolo=null;if(st.eqCur===i)st.eqCur=null;st.eqMsg='';st.note='<b>Band '+(i+1)+' removed.</b>';}
function eqSolo(i){st.eqSolo=st.eqSolo===i?null:i;st.eqCur=i;st.hint=null;st.note=st.eqSolo==null?null:'<b>Listening to band '+(i+1)+' alone.</b> The dry sound is muted while Solo is on. Solo is never saved.';}
/* the ids a drag of one point touches: frequency and gain, or Q alone with Alt held */
function eqIds(i,alt){return alt&&eqBell(st,i)?[PID[eqKey(i,'q')]]:[PID[eqKey(i,'f')],PID[eqKey(i,'g')]];}
/* where a point on an EQ graph is, as frequency and gain (a polar graph reads angle and radius) */
function eqAt(d,cx,cy){if(d.polar){var a=Math.atan2(cy-d.cy,cx-d.cx)*180/Math.PI,t=((a-EQ_POL_A0)%360+360)%360;if(t>EQ_POL_SPAN)t=t>(EQ_POL_SPAN+360)/2?0:EQ_POL_SPAN;
  return {f:EQ_MIN*Math.pow(EQ_MAX/EQ_MIN,t/EQ_POL_SPAN),g:(Math.hypot(cx-d.cx,cy-d.cy)-d.r0)/(d.r1-d.r0)*2*EQ_DB-EQ_DB,t:t,r:Math.hypot(cx-d.cx,cy-d.cy)};}
 return {f:EQ_MIN*Math.pow(EQ_MAX/EQ_MIN,(cx-d.l)/d.pw),g:EQ_DB-(cy-d.t)/d.ph*2*EQ_DB};}
function eqGeom(es){var d={rect:es.getBoundingClientRect(),w:+es.getAttribute('data-w'),l:+es.getAttribute('data-l'),t:+es.getAttribute('data-t'),pw:+es.getAttribute('data-pw'),ph:+es.getAttribute('data-ph'),polar:es.getAttribute('data-polar')==='1'};
 if(d.polar){d.cx=+es.getAttribute('data-cx');d.cy=+es.getAttribute('data-cy');d.r0=+es.getAttribute('data-r0');d.r1=+es.getAttribute('data-r1');}return d;}
function applyEq(e){var d=drag,sc=d.w/d.rect.width,fine=e.shiftKey?0.1:1;
 if(d.polar){var p0=eqAt(d,(d.x0-d.rect.left)*sc,(d.y0-d.rect.top)*sc),p1=eqAt(d,(e.clientX-d.rect.left)*sc,(e.clientY-d.rect.top)*sc),dt=p1.t-p0.t,dr=p1.r-p0.r;
  if(d.alt)eqSet(d.i,'q',d.q0*Math.pow(EQ_Q_SPAN,dr/(d.r1-d.r0)*fine));
  else{eqSet(d.i,'f',d.f0*Math.pow(EQ_MAX/EQ_MIN,dt/EQ_POL_SPAN*fine));eqSet(d.i,'g',d.g0+dr/(d.r1-d.r0)*2*EQ_DB*fine);}}
 else{var dx=(e.clientX-d.x0)*sc,dy=(e.clientY-d.y0)*sc;
  if(d.alt)eqSet(d.i,'q',d.q0*Math.pow(EQ_Q_SPAN,-dy/d.ph*fine));
  else{eqSet(d.i,'f',d.f0*Math.pow(EQ_MAX/EQ_MIN,dx/d.pw*fine));eqSet(d.i,'g',d.g0-dy/d.ph*2*EQ_DB*fine);}}
 st.note=null;schedule();}

/* ---- the waterfall window: the playing response analysed (energy over time per third-octave
   band, the broadband decay, RT60 per octave) and the live spectrum of the reverb. The plugin
   sends 'analysis' when a new response plays and 'spectrum' each tick while a display is open;
   the live spectrum also sits behind the curve in the Wet EQ window. ---- */
st.wf=false;var ana=null,anaStale=false,dispOpen=false,specCur=[],previewTimer=0;
for(var sb=0;sb<31;sb++)specCur.push(-100);
var SPEC_FALL=1.5; /* dB per tick at 25 Hz, so a bar takes about two seconds to fall away */
/* the parameters whose change rebuilds the response, so a new analysis is on its way */
var REBUILD={lx:1,sx:1,size:1,dist:1,el:1,living:1,diff:1,dens:1,rev:1,gate:1,gateNote:1,attack:1,dLvl:1,dDel:1,dCol:1,xfeed:1,cpu:1};
function rebuilds(id){var k=keyOf(id);return BAND_ID.indexOf(id)>=0||RBAND_ID.indexOf(id)>=0||id===LINK_ID||!!(k&&REBUILD[k]);}
/* the main panel's views: the energy of each band over time, or the response as a waveform, all of
   it or its start alone, where the single reflections can be told apart */
st.wfView='energy';
var WF_VIEWS=[['energy','Energy over time','Each moment, 0 to \u221272 dB','Waterfall of the response: level in each third-octave band from 20 Hz to 20 kHz, one ridge per slice of time'],
 ['wave','Waveform','Left and right, 0 to \u221280 dB','Waveform of the whole response, the left output above the right'],
 ['early','Early reflections','The first 0.2 s, 0 to \u221250 dB','Waveform of the first 0.2 seconds of the response, the left output above the right']];
function wfView(){return WF_VIEWS.filter(function(v){return v[0]===st.wfView;})[0]||WF_VIEWS[0];}
function wfHTML(){if(!JUCE){var sig=st.sp+'|'+curBands(st).join(',');if(!ana||ana.sig!==sig){ana=fakeAnalysis(st);ana.sig=sig;}}
 var vw=wfView(),rt=ana?ana.rt60:null,cells='';for(var i=0;i<8;i++){var v=rt?+rt[i]:0,ok=v>0;cells+='<div'+(ok?'':' class="na" title="Not measurable in this response"')+' aria-label="'+BAND_NAMES[i]+', '+(ok?v.toFixed(2)+' seconds':'not measurable')+'"><b>'+(ok?v.toFixed(2):'\u2013')+'</b><span>'+BAND_NAMES[i]+'</span></div>';}
 return (ALONE?'<div class="cap wfd" role="region" aria-labelledby="wf-h"><div class="cbox"><div class="chd"><h2 id="wf-h">'+esc(spOf(st).name)+'</h2></div>':
  '<div class="cap wfd" role="dialog" aria-modal="true" aria-labelledby="wf-h" tabindex="-1" data-fid="dlg-wf"><div class="cbox"><div class="chd"><h2 id="wf-h">Waterfall</h2><span class="wfb">'+(JUCE?'<button class="cx" data-act="wfout" data-fid="wfout">Keep open in its own window</button>':'')+'<button class="cx" data-act="wf" aria-label="Close">Close</button></span></div>'+
  '<p>The response you are hearing: its bands falling away over time or its waveform, the broadband decay with the RT60 measured in each octave, and the live spectrum of the reverb.</p>')+
  '<div class="wfg"><div class="wfp wfw"><div class="wfh"><span class="wfv" role="group" aria-label="Show">'+WF_VIEWS.map(function(v){return '<button data-act="wfview" data-v="'+v[0]+'" data-fid="wfview-'+v[0]+'" aria-pressed="'+(v===vw)+'">'+v[1]+'</button>';}).join('')+'</span><span>'+vw[2]+'</span></div><canvas data-cv="wf" data-w="538" data-h="262" style="width:538px;height:262px" role="img" aria-label="'+vw[3]+'"></canvas></div>'+
  '<div class="wfp"><div class="wfh"><b>Decay</b><span>Broadband, dB</span></div>'+decayCurveSVG(ana,292,136)+'</div>'+
  '<div class="wfp"><div class="wfh"><b>RT60 by octave</b><span>Seconds to \u221260 dB</span></div><div class="wfn" role="group" aria-label="Measured RT60 per octave band">'+cells+'</div></div>'+
  '<div class="wfp wfs"><div class="wfh"><b>Live spectrum</b><span>The reverb alone, dB</span></div><canvas data-cv="spec" data-w="848" data-h="100" style="width:848px;height:100px" role="img" aria-label="Live spectrum of the reverb in third-octave bands"></canvas></div></div>'+
  '<div class="cft"><span class="ct" data-wf="note"></span></div></div></div>';}
function onAnalysis(m){if(!m||!Array.isArray(m.waterfall)||!Array.isArray(m.decay)||!Array.isArray(m.rt60))return;ana=m;anaStale=false;if(st.wf)schedule();}
/* A space published since this build arrived: the library again, the chosen space kept by its
   id (the modelled ones and algorithms move along), or a session's space that only now exists. */
var pendingSpace='';
function onLibrary(list){if(!Array.isArray(list))return;st.brwSim=null;recompose(function(){setLibrary(list);});
 if(pendingSpace){var pi=spaceIndex(pendingSpace);if(pi>=0){st.sp=pi;lastUi.spaceId=pendingSpace;pendingSpace='';}}renderLive();}
/* the spaces published since this build, for the browser */
function onNewer(m){if(!m||typeof m!=='object')return;st.newer=m;st.latest=m.latest&&typeof m.latest.version==='string'?m.latest:null;if(st.browse||st.news)renderLive();}
/* the spaces used lately, by id: asked for each time the browser opens, as other windows and projects add to them */
function onRecent(ids){if(!Array.isArray(ids))return;st.recent=ids.filter(function(k){return typeof k==='string';});if(!st.browse)return;if(st.brwKind==='recent')brwHere();renderLive();if(st.brwKind==='recent')brwReveal();}
function onSpectrum(m){if(!m||!Array.isArray(m.levels))return;for(var i=0;i<31;i++){var v=+m.levels[i];if(!isFinite(v))v=-100;specCur[i]=Math.max(v,specCur[i]-SPEC_FALL);}drawSpectra();}
/* the plugin only analyses and taps the reverb while a display is open */
function syncDisplays(){var want=!!(st.wf||st.eq||st.graph==='eq');if(want===dispOpen)return;dispOpen=want;if(JUCE)JUCE.emitEvent('displays',{open:want});
 if(!JUCE){if(want&&!previewTimer)previewTimer=setInterval(fakeSpectrum,40);else if(!want&&previewTimer){clearInterval(previewTimer);previewTimer=0;}}
 if(!want)for(var i=0;i<31;i++)specCur[i]=-100;}
/* canvases are drawn at the page's real pixel size, so they stay crisp at any editor size */
function cvCtx(cv){var w=+cv.getAttribute('data-w'),h=+cv.getAttribute('data-h'),el=live.firstElementChild,sc=Math.min(3,(window.devicePixelRatio||1)*(el?el.getBoundingClientRect().width/W:1)),bw=Math.max(1,Math.round(w*sc)),bh=Math.max(1,Math.round(h*sc));
 if(cv.width!==bw||cv.height!==bh){cv.width=bw;cv.height=bh;}var c=cv.getContext('2d');c.setTransform(bw/w,0,0,bh/h,0,0);c.clearRect(0,0,w,h);return c;}
function tok(el,name){return getComputedStyle(el).getPropertyValue(name).trim()||'#888';}
/* Field's heat map, on the page and on its card in Skins, painted where the decay it shows has changed */
function drawHeat(){live.querySelectorAll('canvas[data-heat]').forEach(function(cv){var a=cv.getAttribute('data-heat');if(cv.heat===a)return;cv.heat=a;
 var v=a.split(' ').map(Number),c=cv.getContext('2d'),d=c.createImageData(HEAT_W,HEAT_H);d.data.set(heatPixels(v.slice(0,8),v[8]));c.putImageData(d,0,0);});}
function drawDisplays(){var wc=live.querySelector('canvas[data-cv="wf"]');if(wc)(wfView()[0]==='energy'?drawWaterfall:drawWave)(wc);drawSpectra();wfNote(live);}
function drawSpectra(){var cs=live.querySelectorAll('canvas[data-cv="spec"]');for(var i=0;i<cs.length;i++)drawSpectrum(cs[i]);specBars(live);}
function specBars(page){
 /* behind an EQ curve the spectrum is bars in the graph itself, moved in place: on a polar graph each bar grows outward from the inner ring */
 var gs=page.querySelectorAll('[data-spec]');for(var k=0;k<gs.length;k++){var g=gs[k],svg=g.closest('svg'),pol=g.getAttribute('data-spec')==='pol',T=+svg.getAttribute('data-t'),ph=+svg.getAttribute('data-ph'),r0=+svg.getAttribute('data-r0'),r1=+svg.getAttribute('data-r1'),bars=g.children;
  for(var j=0;j<bars.length&&j<31;j++){var lv=clamp(1+specCur[j]/90,0,1),b=bars[j];
   var hh=(pol?r1-r0:ph)*lv,at={y:((pol?-r0:T+ph)-hh).toFixed(1),height:hh.toFixed(1)};for(var n in at)if(b.getAttribute(n)!==at[n])b.setAttribute(n,at[n]);}}}
function wfNote(page){var el=page.querySelector('[data-wf="note"]');if(!el)return;var cv=page.querySelector('canvas[data-cv="wf"]');if(cv)cv.style.opacity=anaStale?'.5':'';
 var words=!ana?'Waiting for the response to play.':anaStale?'Measuring the new response.':'Measured from the response now playing: '+f1(ana.seconds)+' s to \u221260 dB. The spectrum shows the reverb alone, whatever the mix.';
 if(el.textContent!==words)el.textContent=words;
 if(words!==saidWf){saidWf=words;say(saidWf);}}
/* the waterfall: one ridge per slice of time, the start at the back and the tail coming
   forward, so every quieter ridge is in front of the louder one behind it; a nearer ridge
   hides what is behind it, and the accent is strongest where the energy is */
function drawWaterfall(cv){var a=ana,c=cvCtx(cv),w=+cv.getAttribute('data-w'),h=+cv.getAttribute('data-h'),box=cv.closest('.cbox'),ac=tok(box,'--ac'),tx2=tok(box,'--tx2'),p=tok(box,'--p'),ln=tok(box,'--ln');
 var L=36,R=44,T=12,B=20,pw=w-L-R,ph=h-T-B,RANGE=72;c.font='10px '+tok(box,'--fnum');c.textBaseline='middle';
 if(!a){c.fillStyle=tx2;c.textAlign='center';c.fillText('Waiting for the response to play',L+pw/2,T+ph/2);return;}
 var rows=a.waterfall.length,n=a.waterfall[0].length,depth=ph*0.46,amp=ph*0.54,skew=pw*0.14,rw=pw-skew,secs=a.sliceSeconds*(rows-1);
 /* f runs from 0 at the front (the end of the tail) to 1 at the back (the start) */
 function F(r){return rows>1?1-r/(rows-1):1;}function X(f,i){return L+f*skew+rw*i/(n-1);}function BY(f){return T+ph-f*depth;}
 /* the time axis runs down the receding right edge, where no ridge can cover it */
 c.textAlign='left';c.fillStyle=tx2;c.strokeStyle=ln;c.lineWidth=1;
 for(var t=0,stp=timeStep(secs);t<=secs+1e-6;t+=stp){var f=secs?1-t/secs:1,x=X(f,n-1),y=BY(f);c.beginPath();c.moveTo(x,y+0.5);c.lineTo(x+5,y+0.5);c.stroke();c.fillText(t?(+t.toFixed(2))+' s':'0',x+8,y);}
 c.textAlign='right';c.fillText('0 dB',X(1,0)-8,BY(1)-amp);
 for(var r=0;r<rows;r++){var fr=F(r),row=a.waterfall[r],by=BY(fr),top=[],on=[];
  for(var i=0;i<n;i++){var v=clamp((+row[i]+RANGE)/RANGE,0,1);top.push(by-amp*v);on.push(v>0.004);}
  c.beginPath();c.moveTo(X(fr,0),by);for(i=0;i<n;i++)c.lineTo(X(fr,i),top[i]);c.lineTo(X(fr,n-1),by);c.closePath();
  c.globalAlpha=1;c.fillStyle=p;c.fill();c.globalAlpha=0.05+0.13*fr;c.fillStyle=ac;c.fill();
  /* the ridge line stops where the band has reached the floor, so a silent tail stays clean */
  c.beginPath();for(i=0;i<n;i++)c[i&&on[i-1]?'lineTo':'moveTo'](X(fr,i),top[i]);c.globalAlpha=0.35+0.65*fr;c.strokeStyle=ac;c.lineWidth=r?1:1.25;c.stroke();}
 c.globalAlpha=1;c.textAlign='center';c.textBaseline='alphabetic';c.fillStyle=tx2;
 WF_LAB.forEach(function(l){c.fillText(l[1],X(0,l[0]),h-6);});}
/* the waveform: a lane for the left output and one for the right, each step of time a stroke from
   its lowest sample to its highest. The height is in dB below the loudest sample, as a tail and
   most reflections would be a flat line beside the direct sound on a plain scale: 80 dB for the
   whole, 50 for the start, where the single reflections should stand out */
function drawWave(cv){var c=cvCtx(cv),w=+cv.getAttribute('data-w'),h=+cv.getAttribute('data-h'),box=cv.closest('.cbox'),ac=tok(box,'--ac'),tx2=tok(box,'--tx2'),ln=tok(box,'--ln'),early=wfView()[0]==='early',a=ana&&ana[early?'early':'wave'],RANGE=early?50:80;
 var L=40,R=14,T=6,B=20,GAP=10,pw=w-L-R,lh=(h-T-B-GAP)/2,secs=a?+a.seconds:0;c.font='10px '+tok(box,'--fnum');c.textBaseline='middle';c.fillStyle=tx2;
 if(!a||!(secs>0)||!a.low||!a.low[0]||!a.low[0].length){c.textAlign='center';c.fillText(ana?'Nothing to draw: this response is silent':'Waiting for the response to play',L+pw/2,h/2);return;}
 var tall=function(v){v=+v/100000;var to=v?clamp(1+20*Math.log(Math.abs(v))/Math.LN10/RANGE,0,1):0;return v<0?-to:to;};
 c.lineWidth=1;c.textBaseline='alphabetic';
 for(var t=0,stp=secs<=0.25?(secs>0.12?0.05:secs>0.05?0.02:0.01):timeStep(secs);t<=secs*1.0001;t+=stp){var x=L+pw*t/secs;c.strokeStyle=ln;c.beginPath();c.moveTo(Math.round(x)+0.5,T);c.lineTo(Math.round(x)+0.5,h-B);c.stroke();
  c.textAlign=t?(x>L+pw-14?'right':'center'):'left';c.fillText(!t?'0':secs<=0.25?Math.round(t*1000)+' ms':(+t.toFixed(2))+' s',c.textAlign==='right'?L+pw:x,h-6);}
 for(var k=0;k<2;k++){var mid=T+lh/2+k*(lh+GAP),lo=a.low[k],hi=a.high[k],n=lo.length,half=lh/2;
  c.textBaseline='middle';c.textAlign='right';c.fillStyle=tx2;c.fillText('0',L-8,mid-half+5);c.fillText('0',L-8,mid+half-5);c.fillText('\u2212'+RANGE,L-8,mid);c.textAlign='left';c.fillText(k?'R':'L',2,mid);
  /* the zero line, and the strokes joined into one shape at least a line thick */
  c.strokeStyle=ln;c.beginPath();c.moveTo(L,mid);c.lineTo(L+pw,mid);c.stroke();
  c.beginPath();for(var i=0;i<n;i++){x=L+pw*(i+0.5)/n;c[i?'lineTo':'moveTo'](x,mid-half*tall(hi[i])-0.5);}
  for(i=n-1;i>=0;i--)c.lineTo(L+pw*(i+0.5)/n,mid-half*tall(lo[i])+0.5);
  c.closePath();c.fillStyle=ac;c.fill();}}
/* the live spectrum: a bar per third-octave band; behind the EQ curve it is drawn faintly on
   the curve's own frequency axis */
function drawSpectrum(cv){var c=cvCtx(cv),w=+cv.getAttribute('data-w'),h=+cv.getAttribute('data-h'),box=cv.closest('.cbox'),ac=tok(box,'--ac'),tx2=tok(box,'--tx2'),ln=tok(box,'--ln');
 var L=40,R=12,T=8,B=20,pw=w-L-R,ph=h-T-B,RANGE=80,slot=pw/31,bw=slot*0.62;
 c.font='10px '+tok(box,'--fnum');c.textAlign='right';c.textBaseline='middle';c.strokeStyle=ln;c.lineWidth=1;c.fillStyle=tx2;
 for(var g=0;g>=-RANGE;g-=20){var y=Math.round(T+ph*(-g/RANGE))+0.5;c.beginPath();c.moveTo(L,y);c.lineTo(L+pw,y);c.stroke();c.fillText(g?'\u2212'+(-g):'0',L-8,y);}
 c.fillStyle=ac;for(var i=0;i<31;i++){var yy=T+ph*clamp(-specCur[i]/RANGE,0,1);if(yy<T+ph-0.5)c.fillRect(L+slot*i+(slot-bw)/2,yy,bw,T+ph-yy);}
 c.textAlign='center';c.textBaseline='alphabetic';c.fillStyle=tx2;WF_LAB.forEach(function(l){c.fillText(l[1],L+slot*(l[0]+0.5),h-6);});}
/* Without the plugin (a browser preview) the displays show a plausible response made from the
   decay graph: an exponential fall per band, and a spectrum that swells and settles. */
function fakeAnalysis(s){var b=curBands(s),rt=BANDS31.map(function(f){var x=Math.log(f/63)/Math.LN2;return Math.max(0.1,rtAt(b,x)*(x>7?1-(x-7)*0.2:1));}),secs=Math.max.apply(null,rt)*1.05,sl=secs/39,step=secs/199,wf=[],dec=[],e0=0;
 var shape=function(i){return -Math.abs(i-15)*0.35-(i>24?(i-24)*1.2:0);};
 for(var r=0;r<40;r++){var row=[];for(var i=0;i<31;i++)row.push(Math.round(10*clamp(shape(i)-60*r*sl/rt[i]+(hash(i,r)-0.5)*3,-90,0))/10);wf.push(row);}
 for(var k=0;k<200;k++){var e=0;for(i=0;i<31;i++)e+=Math.pow(10,(shape(i)-60*k*step/rt[i])/10);if(!k)e0=e;dec.push(Math.round(10*10*Math.log10(e/e0))/10);}
 /* a waveform with that decay: the direct sound, reflections that crowd together, then the tail */
 var wave=function(len){var o={seconds:len,low:[],high:[]};for(var c=0;c<2;c++){var lo=[],hi=[];for(var i=0;i<480;i++){var t=len*i/480,e=Math.pow(10,-3*t/rt[17]),d=len/480;
   var thick=clamp(t/0.08,0.12,1)*clamp(d/0.001,0.35,1),hit=hash(i,c*7+3)<clamp(t/0.05,0.12,1)?1:0.12,v=i?(i<4&&len<1?0:0.42*e*hit*(0.5+0.5*hash(i,c+11))*(0.55+0.45*thick)):1;
   hi.push(Math.round(100000*v*(i?0.6+0.4*hash(i,c+21):1)));lo.push(-Math.round(100000*v*(i?0.6+0.4*hash(i,c+31):0.3)));}o.low.push(lo);o.high.push(hi);}return o;};
 return {seconds:secs,bands:BANDS31.slice(),waterfall:wf,sliceSeconds:sl,decay:dec,decayStep:step,wave:wave(secs),early:wave(Math.min(secs,0.2)),rt60:b.slice()};}
function fakeSpectrum(){var t=Date.now()/1000,env=0.5+0.5*Math.sin(t*0.9),lv=[];for(var i=0;i<31;i++)lv.push(-24-Math.abs(i-14)*1.4-14*(1-env)+(hash(i,Math.floor(t*12))-0.5)*5);onSpectrum({levels:lv});}

/* ---- the space browser: the search, the kind, the words that describe a space, the reference space of Similar (an index into
   SPACES, or null) and the row the keyboard is on (a position in the results) ---- */
st.brwQ='';st.brwKind='all';st.brwWords=[];st.brwSim=null;st.brwSort='';st.brwCur=0;
/* the row the keyboard is on, scrolled into view inside the list */
function brwReveal(){var l=live.querySelector('.brw-list'),r=live.querySelector('.brw-row.key');if(!l||!r)return;var t=r.offsetTop,b=t+r.offsetHeight;if(t<l.scrollTop)l.scrollTop=t;else if(b>l.scrollTop+l.clientHeight)l.scrollTop=b-l.clientHeight;}
/* stars a space, or takes its star off; only the change is sent, so another open window's stars stay */
function starSpace(i){var x=SPACES[i];if(!x||!canStar(x))return;var on=!isFav(st,x);st.favs=(st.favs||[]).filter(function(f){return f!==x.id;});if(on)st.favs.push(x.id);if(JUCE)JUCE.emitEvent('prefs',{favourite:{id:x.id,on:on}});}
/* another list: from its first row */
function brwTop(){st.brwCur=0;var l=live.querySelector('.brw-list');if(l)l.scrollTop=0;}
function brwFocus(){var q=live.querySelector('#brw-q');if(q)q.focus(ringed());}
/* opening starts a fresh search; the kind, the words and the Similar reference stay, so the next of the
   same kind, or the next closest, is one keypress away */
function openBrowser(){if(JUCE){JUCE.emitEvent('newer',{open:true});JUCE.emitEvent('recent',{});}st.browse=true;st.brwQ=st.brwMsg='';if(st.brwSim!=null&&!SPACES[st.brwSim])st.brwSim=null;brwHere();}
/* the keyboard starts on the space that plays, if it's listed */
function brwHere(){st.brwCur=0;brwAt(st.sp);}
function brwAt(i){browseResults(st).rows.forEach(function(r,j){if(r.i===i)st.brwCur=j;});}

/* ---- hearing a space without the DAW playing: the plugin plays a dry sound into the reverb once
   the space has loaded, and says how it goes (off, waiting, playing or stopped, the DAW running
   no audio) ---- */
st.sound='drums';st.listen='off';st.listenOn=false;st.brwMsg='';
/* starts the sound, to be heard once or, with on, until it is stopped */
function listen(on){st.brwMsg=st.thruMsg='';if(st.look)st.look.msg='';st.hint=null;
 if(!JUCE){listenBad('The test sound plays inside the plugin.');return;}
 sync();syncUi();/* the space and its settings first: the sound waits for them */st.listen='waiting';st.listenOn=on;JUCE.emitEvent('listen',{sound:st.sound,again:on});
 if(st.bypass)listenBad('<b>Bypass is on</b>, so only the dry sound is heard.');}
function listenStop(){st.brwMsg=st.thruMsg='';if(st.look)st.look.msg='';st.listen='off';if(JUCE)JUCE.emitEvent('listen',{});}
/* why it can't be heard, on the main display and in the window that is open over it */
function listenBad(why){st.hint=null;errNote=st.note=why;var w=plain(why);if(st.browse)st.brwMsg=w;if(st.look)st.look.msg=w;if(st.thru)st.thruMsg=w;if(st.irs){st.irsMsg=w;st.irsBad=true;}if(st.prs){st.prsMsg=w;st.prsBad=true;}}
function onListening(m){if(!m||typeof m!=='object')return;var was=st.listen;st.listen=/^(waiting|playing|stopped)$/.test(m.state)?m.state:'off';st.listenOn=!!m.again;
 if(st.listen==='stopped'&&was!=='stopped')listenBad(forApp('<b>Your DAW is resting.</b> It runs no audio through Drenched while it\u2019s stopped. Press play in it, then try again.','<b>Nothing plays.</b> The audio output has stopped. Choose another in Audio settings.'));
 schedule();}
/* a row of the browser: its space is chosen and heard, for as long as a sound was already going on */
function brwPlay(i){var on=listening(st)&&st.listenOn;if(i===st.sp&&listening(st)){listenStop();return;}if(i!==st.sp)changeSpace(i);listen(on);}
/* the play button of every look, and of the app's strip and its space bar */
function listenToggle(){if(st.prs){st.prsMsg='';st.prsBad=false;}if(listening(st)){listenStop();st.hint=st.note=null;return;}
 listen(true);if(listening(st)&&!st.bypass)st.note='<b>Test sound: '+soundName(st).toLowerCase()+'.</b> '+forApp('Press again to stop. Choose another in Spaces.','Press Space or the button again to stop.');}
function soundPick(v){if(!SOUNDS.some(function(x){return x[0]===v;}))return;st.sound=v;if(JUCE)JUCE.emitEvent('prefs',{sound:v});if(listening(st))listen(st.listenOn);}

/* ---- scenes: every setting and the space under a name, recalled here or by automating Scene ---- */
st.scn=false;st.scenes=[];st.scene=0;st.scnLocal={};
var MAX_SCENES=32;
function sceneOf(n){for(var i=0;i<st.scenes.length;i++)if(st.scenes[i].number===n)return st.scenes[i];return null;}
function freeScene(){for(var n=1;n<=MAX_SCENES;n++)if(!sceneOf(n))return n;return 0;}
function setScenes(list){st.scenes=(Array.isArray(list)?list:[]).map(function(x){return {number:+x.number,name:String(x.name||''),space:String(x.space||'')};}).filter(function(x){return x.number>0;});}
/* Without the plugin (a browser preview) scenes are kept on the page. */
function sceneLocal(act,n,name){if(act==='store'){var k=n||freeScene();if(!k)return;var old=sceneOf(k);st.scnLocal[k]=snap(st);
  if(old){old.space=SPACES[st.sp].name;if(name)old.name=name;}else st.scenes.push({number:k,name:name||'Scene '+k,space:SPACES[st.sp].name});st.scenes.sort(function(a,b){return a.number-b.number;});if(!n)st.scene=k;}
 else if(act==='rename'){var r=sceneOf(n);if(r&&name)r.name=name;}
 else if(act==='delete'){st.scenes=st.scenes.filter(function(x){return x.number!==n;});delete st.scnLocal[n];}
 else if(act==='recall'&&st.scnLocal[n]){var v=st.scnLocal[n];Object.keys(v).forEach(function(k){if(k!=='cpu')st[k]=Array.isArray(v[k])?v[k].slice():v[k];});st.scene=n;}}
function sceneAct(act,n,name){var msg={number:n||0,name:name||''};if(JUCE)JUCE.emitEvent('scene'+act.charAt(0).toUpperCase()+act.slice(1),msg);else sceneLocal(act,n,name);}
function scenesHTML(){var rows=st.scenes.map(function(x){var cur=x.number===st.scene,nm=esc(x.name);
  return '<div class="scr" aria-current="'+cur+'"><b>'+x.number+'</b><input data-fid="scn-'+x.number+'" data-scn="'+x.number+'" aria-label="Scene '+x.number+' name" maxlength="64" value="'+nm+'"><span class="scs" title="'+esc(x.space)+'">'+esc(x.space)+'</span>'+
   '<button class="lsm" data-act="screcall" data-v="'+x.number+'" aria-label="Recall '+nm+'">Recall</button><button class="lsm" data-act="scupdate" data-v="'+x.number+'" aria-label="Update '+nm+' to the current settings">Update</button><button class="lsm scx" data-act="scdelete" data-v="'+x.number+'" aria-label="Delete '+nm+'">Delete</button></div>';}).join('');
 var next=freeScene();
 return '<div class="cap scn" role="dialog" aria-modal="true" aria-labelledby="scn-h" tabindex="-1" data-fid="dlg-scn"><div class="cbox"><div class="chd"><h2 id="scn-h">Scenes</h2><button class="cx" data-act="scenes" aria-label="Close">Close</button></div>'+
  '<p>A scene keeps every setting, the space and your mics. Store one for each shot or location, then recall it here'+forApp(', or automate the Scene parameter in your DAW to change rooms on the cut','')+'. Freeze and Low CPU stay as they are.</p>'+
  (rows?'<div class="scl">'+rows+'</div>':'<p class="sce">No scenes yet. Set up the room for a shot, then store it.</p>')+
  '<div class="cft"><button class="cgo" data-act="scstore"'+(next?'':' disabled')+'>'+(next?'Store as scene '+next:'All 32 scenes are used')+'</button><span class="ct">Saved with the session. Scene Off leaves the settings alone.</span></div></div></div>';}

/* ---- presets: the same settings as a scene, each in a file of its own, for any session ---- */
st.prs=false;st.presets=[];st.prsCur='';st.prsMsg='';st.prsBad=false;st.prsName='';st.prsQ='';st.prsAsk='';st.prsLocal={};st.prsReady=[];st.prsCurReady='';st.prsBack=false;st.prsStart='';st.prsStartReady='';st.prsTab='';st.prsLost=null;st.undo='';st.redo='';
function onHistory(m){if(!m||typeof m!=='object')return;st.undo=String(m.undo||'');st.redo=String(m.redo||'');if(m.done){st.hint=null;st.eqMsg='';st.note='<b>'+esc(m.done)+'.</b>';}schedule();}
function onPresets(m){if(!m||typeof m!=='object')return;st.presets=(Array.isArray(m.list)?m.list:[]).map(function(x){return {name:String(x&&x.name||''),space:String(x&&x.space||''),problem:String(x&&x.problem||'')};}).filter(function(x){return x.name;});
 if(Array.isArray(m.ready))st.prsReady=m.ready.map(function(x){return {name:String(x&&x.name||''),group:String(x&&x.group||''),space:String(x&&x.space||'')};});
 st.prsCurReady=String(m.currentReady||'');st.prsStart=String(m.start||'');st.prsStartReady=String(m.startReady||'');st.prsBack=!!m.back;if(!st.prsTab)st.prsTab=st.presets.length||!st.prsReady.length?'own':'ready';
 st.prsCur=String(m.current||'');st.prsMsg=String(m.message||'');st.prsBad=!!m.failed;st.prsAsk='';
 /* how to know the impulse response it lacks: the name of the sender's copy, or its own (for
    one split over several files, the names of them all), and its size */
 var names=[m.missingCopy,m.missing].map(function(x){return [].concat(x||[]).map(nameKey);}).filter(function(x){return x.length;});st.prsLost=names.length?{names:names,bytes:+m.missingBytes||0}:null;
 var w=dropWith,f=w&&lostAmong(w.irs);dropWith=null;
 if(w&&w.many&&w.irs.length)st.prsMsg+=' An impulse response is only used when it is dropped with one preset.';
 if(f&&!dropping&&dropBytes(f)<=DROP_MAX){sendDropped(f,true);st.prsMsg=st.prsCur+' is in your presets. Reading '+dropName(f)+'\u2026';dropPair=true;}
 if(st.prs)renderLive();}
/* What was dropped of what the preset lacks, a file or all the files of a split one, if it is
   there: best by name and size, then by size under any name (a download is often renamed), then
   by name. */
function lostAmong(fs){var l=st.prsLost,best=null,least=9;if(l)l.names.forEach(function(names,i){
  var named=names.map(function(n){return fs.filter(function(f){return nameKey(f.name)===n;})[0];}),tries=names.length>1?[fs]:fs.map(function(f){return [f];});
  if(named.every(Boolean))tries=[named].concat(tries);
  tries.forEach(function(t){var own=t===named,same=l.bytes>0&&t.length===names.length&&dropBytes(t)===l.bytes,rank=same?(own?0:1):own?2+i:9;if(rank<least){least=rank;best=t;}});});
 return best;}
/* A Mac may give an accent as a character of its own. */
function nameKey(n){n=String(n);return (n.normalize?n.normalize('NFC'):n).toLowerCase();}
function presetIn(list,n){n=n.toLowerCase();for(var i=0;i<list.length;i++)if(list[i].name.toLowerCase()===n)return list[i];return null;}
/* Without the plugin (a browser preview) presets are kept on the page, and gone when it closes. */
function presetLocal(act,n,to){var l=st.presets.slice(),cur=st.prsCur,msg='',x=presetIn(l,n);
 if(act==='Save'){var base=n||spOf(st).name,k=2;n=base;while(presetIn(l,n))n=base+' '+k++;st.prsLocal[n]=snap(st);l.push({name:n,space:spOf(st).name});cur=n;msg='Saved as '+n+'.';}
 else if(x&&act==='Update'){st.prsLocal[x.name]=snap(st);x.space=spOf(st).name;cur=x.name;msg=x.name+' now holds the current settings.';}
 else if(x&&act==='Rename'){st.prsLocal[to]=st.prsLocal[x.name];if(to!==x.name)delete st.prsLocal[x.name];if(cur===x.name)cur=to;x.name=to;}
 else if(x&&act==='Delete'){l=l.filter(function(y){return y!==x;});delete st.prsLocal[x.name];if(cur===x.name)cur='';msg=x.name+' deleted.';}
 else if(x&&act==='Load'){var v=st.prsLocal[x.name];Object.keys(v||{}).forEach(function(k){if(k!=='cpu')st[k]=Array.isArray(v[k])?v[k].slice():v[k];});cur=x.name;msg=x.name+' loaded.';}
 l.sort(function(a,b){return a.name.localeCompare(b.name,undefined,{numeric:true});});onPresets({list:l,current:cur,message:msg});}
function presetAct(act,n,to){st.prsAsk='';if(!JUCE){presetLocal(act,n,to);return;}var msg={name:n};if(to!=null)msg.to=to;JUCE.emitEvent('preset'+act,msg);}
/* the preset new instances open with, or new sessions in the app: one in either list, or none, which is how Drenched comes */
function prsNew(){return forApp('instances','sessions');}
function presetStart(n,ready){st.prsAsk='';var on=n!==(ready?st.prsStartReady:st.prsStart);if(JUCE)JUCE.emitEvent('presetStart',{name:n,ready:ready,on:on});else{st.prsMsg='New instances open with it inside the plugin.';st.prsBad=false;}}
function startBtn(n,ready,off){var on=n===(ready?st.prsStartReady:st.prsStart);return '<button class="lsm" '+(ready?'data-act="prsstartready"':'data-act="prsstart"')+' data-v="'+esc(n)+'" aria-pressed="'+on+'" aria-label="Open new '+prsNew()+' with '+esc(n)+'" title="'+(on?'New '+prsNew()+' open with this preset. Click to have them open as Drenched comes':'Open new '+forApp('instances of Drenched','sessions')+' with this preset')+'"'+(off&&!on?' disabled':'')+'>Start</button>';}
function presetSave(){var n=st.prsName.trim().slice(0,64);st.prsName='';st.prsQ='';st.prsTab='own';presetAct('Save',n);}
function presetRename(n,to){to=to.trim().slice(0,64);if(!to||to===n)return;var x=presetIn(st.presets,n),y=presetIn(st.presets,to);
 if(y&&y!==x){st.prsMsg='There is already a preset called '+y.name+'.';st.prsBad=true;return;}
 presetAct('Rename',n,to);if(JUCE&&x)x.name=to;}
/* ---- the person's own impulse responses: a folder of them, searched and played from a list ---- */
st.irs=false;st.irsList=[];st.irsFolder='';st.irsMissing=false;st.irsReading=true;st.irsMore=false;st.irsCur='';st.irsWas='';st.irsAsked='';st.irsLoading=false;st.irsQ='';st.irsMsg='';st.irsBad=false;st.irsSaving=false;st.irsFav=false;st.irsSort=false;st.irsInfo={};
var IRS_SHOWN=300,irsWant='';
function onIrs(m){if(!m||typeof m!=='object')return;st.irsList=(Array.isArray(m.list)?m.list:[]).map(function(x){return {id:String(x&&x.id||''),name:String(x&&x.name||''),group:String(x&&x.group||'')};}).filter(function(x){return x.id&&x.name;});
 st.irsFolder=String(m.folder||'');st.irsMissing=!!m.missing;st.irsReading=!!m.reading;st.irsMore=!!m.more;st.irsCur=String(m.current||'');
 st.irsSaving=!!m.saving;if(m.said){st.irsMsg=String(m.said);st.irsBad=!!m.failed;if(m.failed&&!st.irs){errNote=st.note=esc(st.irsMsg);st.hint=null;renderLive();}}irsWant='';if(st.irs)renderLive();irsAsk();}
/* what each file is and how long it rings, asked for only while it is shown: the plugin stops
   the last asking when the next comes, and a new list is asked for afresh (it remembers).
   Sorting by length asks for every file found. */
function irsAsk(){if(!JUCE||!st.irs||st.irsReading||st.irsSaving)return;var ids=irsFound().slice(0,st.irsSort?undefined:IRS_SHOWN).map(function(x){return x.id;}),w=ids.join();if(!ids.length||w===irsWant)return;irsWant=w;JUCE.emitEvent('irsMeasure',{ids:ids});}
function onIrsDetails(m){(m&&Array.isArray(m.list)?m.list:[]).forEach(function(x){if(x&&x.id)st.irsInfo[String(x.id)]={decay:+x.decay>0?+x.decay:0,kind:String(x.kind||'')};});if(st.irs)renderLive();}
/* a starred file is kept beside the starred spaces, under its own kind of name */
function irsStarred(id){return (st.favs||[]).indexOf('ir-'+id)>=0;}
function irsStar(id){var on=!irsStarred(id),f='ir-'+id;st.favs=(st.favs||[]).filter(function(x){return x!==f;});if(on)st.favs.push(f);if(JUCE)JUCE.emitEvent('prefs',{favourite:{id:f,on:on}});}
function irsFound(){var w=st.irsQ.toLowerCase().split(/\s+/).filter(Boolean);return st.irsList.filter(function(x){if(st.irsFav&&!irsStarred(x.id))return false;var t=(x.name+' '+x.group).toLowerCase();return w.every(function(y){return t.indexOf(y)>=0;});});}
/* how many files are still to be measured before they can be sorted by length */
function irsTop(){var l=live.querySelector('.irs .scl');if(l)l.scrollTop=0;}
function irsUnknown(found){return st.irsSort?found.filter(function(x){return !st.irsInfo[x.id];}).length:0;}
/* shortest first, once every one is known so that rows don't move about under the pointer;
   a file with no length to go by comes last */
function irsOrdered(found){if(!st.irsSort||irsUnknown(found))return found;
 return found.slice().sort(function(a,b){var d=(st.irsInfo[a.id].decay||1e9)-(st.irsInfo[b.id].decay||1e9);return d||a.name.localeCompare(b.name,undefined,{numeric:true});});}
/* The picture of the one that plays, which the plugin finds beside it (PageMessages::noticePicture)
   or keeps there: chosen here, or a photograph dropped on this window or together with the file. */
function irsPlays(){var u=st.sp===USER?SPACES[USER]:null;return u&&u.file?u:null;}
function irsPicHTML(u){return '<div class="cft irx irp"><i class="'+phc(u)+'" aria-hidden="true"></i><span><b title="'+esc(u.name)+'">Picture of '+esc(u.name)+'</b><small title="'+esc(u.picName)+'">'+(u.picName?esc(u.picName)+(u.picOwn?'':', from its folder'):'None of its own yet. You can drop one here.')+'</small></span>'+
  '<button class="lsm" data-act="irspic" data-fid="irspic">'+(u.picName?'Change picture\u2026':'Add a picture\u2026')+'</button>'+(u.picOwn?'<button class="lsm" data-act="irspicoff" data-fid="irspicoff">Remove</button>':'')+'</div>';}
function irsPic(what){var u=irsPlays();st.irsMsg='';st.irsBad=false;if(u)JUCE.emitEvent('irsPicture',Object.assign({id:u.file},what));}
/* sent as a JPEG file no larger than the largest window needs */
function irsPhoto(f,id){st.irsBad=false;st.irsMsg='Reading '+f.name+'\u2026';
 photoOf(f).then(function(im){var w=im.naturalWidth||im.width,h=im.naturalHeight||im.height,k=Math.min(1,1920/Math.max(w,h)),c=drawnPhoto(im,Math.max(1,Math.round(w*k)),Math.max(1,Math.round(h*k))),d=c.toDataURL('image/jpeg',0.9),at=d.indexOf(';base64,');
   if(at<0)throw new Error();JUCE.emitEvent('irsPicture',{id:id,jpeg:d.slice(at+8)});}).catch(function(){st.irsMsg=f.name+' couldn\u2019t be read as a picture. Drenched reads JPEG, PNG and GIF.';st.irsBad=true;if(!st.irs)errNote=st.note=esc(st.irsMsg);schedule();});}
function irsLoad(id){st.irsWas=st.irsCur;st.irsCur=st.irsAsked=id;st.irsBad=false;st.irsMsg='Loading\u2026';if(JUCE){st.irsLoading=true;JUCE.emitEvent('irsLoad',{id:id});}}
/* a file is chosen and heard, as a row of the space browser is (brwPlay) */
function irsHears(id){return listening(st)&&id===st.irsCur&&(st.sp===USER||st.irsLoading);}
function irsPlay(id){var on=listening(st)&&st.listenOn;if(irsHears(id)){listenStop();return;}st.irsMsg='';st.irsBad=false;if(st.sp!==USER||id!==st.irsCur)irsLoad(id);listen(on);}
function irsHTML(){var found=irsFound(),left=irsUnknown(found),flat=st.irsSort&&!left,last=null,on=st.sp===USER;found=irsOrdered(found);var rows=found.slice(0,IRS_SHOWN).map(function(x){var h=!flat&&x.group!==last?'<h3>'+esc(x.group)+'</h3>':'';last=x.group;
  var d=st.irsInfo[x.id],dt=d?(d.decay?f1(d.decay)+' s':'')+(d.decay&&d.kind?', ':'')+(d.kind||'Can\u2019t be read'):'',fv=irsStarred(x.id),hr=irsHears(x.id);
  return h+'<div class="irw"><button class="irl" data-act="irsplay" data-v="'+esc(x.id)+'" tabindex="-1" aria-pressed="'+hr+'" aria-label="Listen to '+esc(x.name)+'" title="'+(hr?'Stop the test sound':'Play the test sound through it')+'">'+(hr?ICON.stop:ICON.play)+'</button><button class="irr" data-act="irsload" data-v="'+esc(x.id)+'" data-fid="irs-'+esc(x.id)+'"'+(dt?' aria-describedby="ird-'+esc(x.id)+'"':'')+' aria-current="'+(on&&x.id===st.irsCur)+'" title="'+esc(x.name+(flat?', in '+x.group:''))+'">'+esc(x.name)+'</button><span class="ird" id="ird-'+esc(x.id)+'">'+esc(dt)+'</span><button class="irv" data-act="irsfav" data-v="'+esc(x.id)+'" tabindex="-1" aria-pressed="'+fv+'" aria-label="Favourite '+esc(x.name)+'" title="'+(fv?'Remove from Favourites':'Add to Favourites')+'">'+STAR_ICON+'</button></div>';}).join('');
 var none=!JUCE?'Your files are listed inside the plugin.':st.irsReading?'Looking through your files\u2026':st.irsFav&&st.irsList.length&&!st.irsQ.trim()?'No favourites here yet. Click the star at the end of a file, or press '+(MAC?'Cmd':'Ctrl')+'+D on it.':st.irsQ.trim()&&st.irsList.length?'Nothing matches \u201c'+esc(st.irsQ.trim())+'\u201d.':'No impulse responses here yet. Choose the folder yours are in, or load a single file.';
 var said=st.irsMsg?esc(st.irsMsg):st.irsMissing?'That folder isn\u2019t there now. Connect its disk, or choose another.':left&&JUCE?'Measuring to sort them: '+(found.length-left)+' of '+found.length:found.length>IRS_SHOWN?(flat?'The shortest ':'The first ')+IRS_SHOWN+' of '+found.length+(st.irsMore?' or more':'')+'. Search to narrow them down.':st.irsMore?'There are too many to list them all. Choose a folder with fewer.':found.length?found.length+(found.length===1?' IR':' IRs'):'';
 var plays=irsPlays();
 return '<div class="cap scn irs'+(plays?' has':'')+'" role="dialog" aria-modal="true" aria-labelledby="irs-h" tabindex="-1" data-fid="dlg-irs"><div class="cbox"><div class="chd"><h2 id="irs-h">Your own IRs</h2><button class="cx" data-act="irs" aria-label="Close">Close</button></div>'+
  '<p>Impulse response files of your own: WAV, AIFF, FLAC, SOFA or .amb. Files that belong together, such as Hall L and Hall R, are one row. Click a row to play it. Its measured decay goes on the graph, and Undo brings back what you had.</p>'+
  '<div class="prs-new"><input id="irs-q" data-fid="irs-q" type="text" autocomplete="off" spellcheck="false" aria-label="Search your files" placeholder="Search by file or folder name" value="'+esc(st.irsQ)+'"><button class="irb" data-act="irsfavs" aria-pressed="'+st.irsFav+'" title="Show only the files you starred">Favourites</button><button class="irb" data-act="irssort" aria-pressed="'+st.irsSort+'" title="List the files that ring for the shortest time first">By length</button></div>'+
  (rows?'<div class="scl">'+rows+'</div>':'<p class="sce">'+none+'</p>')+
  '<div class="irf" title="'+esc(st.irsFolder)+'">'+(st.irsFolder?'Folder: '+esc(st.irsFolder):'No folder chosen')+'</div>'+(plays?irsPicHTML(plays):'')+
  '<div class="cft irx"><span>Save the reverb you hear as a file</span><button class="lsm" data-act="irssave" data-v="stereo"'+(st.irsSaving?' disabled':'')+'>Stereo</button><button class="lsm" data-act="irssave" data-v="true"'+(st.irsSaving?' disabled':'')+'>True stereo</button></div>'+
  '<div class="cft"><button class="lsm" data-act="irsfolder">'+(st.irsFolder?'Change folder\u2026':'Choose a folder\u2026')+'</button><button class="lsm" data-act="loadir">Load a file\u2026</button><span class="ct'+(st.irsBad?' err':'')+'" role="status">'+said+'</span></div></div></div>';}
/* A and B: copies the snapshot in use over the other, which then can be put back until
   either changes again or the next switch between them. Nothing to copy until they differ */
function abOther(){return st.slot==='A'?'B':'A';}
function abDiffer(){var o=st.slots[abOther()];return !!o&&JSON.stringify(o)!==JSON.stringify(snap(st));}
function abBtn(){var o=abOther();return abDiffer()?'<button class="lsm" data-act="abcopy" data-fid="ab" title="Make snapshot '+o+' the same as '+st.slot+', the one in use">Copy '+st.slot+' to '+o+'</button>':
 st.abWas?'<button class="lsm" data-act="abback" data-fid="ab">Put '+o+' back</button>':'';}
/* whether a preset matches the search: every word is in its name, its space or its group */
function prsFound(x){var t=(x.name+' '+(x.space||'')+' '+(x.group||'')).toLowerCase();return st.prsQ.toLowerCase().split(/\s+/).every(function(w){return t.indexOf(w)>=0;});}
function presetsHTML(){var rows=st.presets.map(function(x,i){if(!prsFound(x))return '';var nm=esc(x.name),bad=!!x.problem,ask=function(attr,l,label,sure){var on=st.prsAsk===attr.slice(10,-1)+':'+x.name;
   return '<button class="lsm'+(on?' ask':'')+'" '+attr+' data-v="'+nm+'" aria-label="'+(on?sure:label)+'">'+(on?'Sure?':l)+'</button>';};
  return '<div class="scr" aria-current="'+(x.name===st.prsCur)+'"><input data-fid="prs-'+i+'" data-prs="'+nm+'" aria-label="Preset '+nm+', name" maxlength="64" spellcheck="false" title="'+nm+'" value="'+nm+'"><span class="scs" title="'+esc(bad?x.problem:x.space)+'">'+esc(bad?x.problem:x.space)+'</span>'+
   '<button class="lsm" data-act="prsload" data-v="'+nm+'" aria-label="Load '+nm+'"'+(bad?' disabled':'')+'>Load</button>'+startBtn(x.name,false,bad)+ask('data-act="prsupdate"','Update','Update '+nm+' to the current settings','Sure? Replace what '+nm+' holds')+ask('data-act="prsdelete"','Delete','Delete '+nm,'Sure? Delete '+nm)+'</div>';}).join('');
 var last='',ready=st.prsReady.map(function(x){if(!prsFound(x))return '';var nm=esc(x.name),h=x.group!==last?'<h3>'+esc(x.group)+'</h3>':'';last=x.group;
  return h+'<div class="scr" aria-current="'+(x.name===st.prsCurReady)+'"><b>'+nm+'</b><span class="scs" title="'+esc(x.space)+'">'+esc(x.space)+'</span><button class="lsm" data-act="prsready" data-v="'+nm+'" aria-label="Load '+nm+'">Load</button>'+startBtn(x.name,true)+'</div>';}).join('');
 var q=st.prsQ.trim(),many=function(v){return (v==='own'?st.presets:st.prsReady).filter(prsFound).length;};
 var own=st.prsTab!=='ready',tab=function(v,l){if(q)l+=' <i>'+many(v)+'</i>';return '<button role="radio" data-act="prstab" data-v="'+v+'" aria-checked="'+(own===(v==='own'))+'">'+l+'</button>';};
 return '<div class="cap scn prs" role="dialog" aria-modal="true" aria-labelledby="prs-h" tabindex="-1" data-fid="dlg-prs"><div class="cbox"><div class="chd"><h2 id="prs-h">Presets</h2><button class="cx" data-act="presets" aria-label="Close">Close</button></div>'+
  '<p>A preset keeps every setting, the space and your mics in a file of its own, so you can load it in any project. Freeze, Bypass, Low CPU, the Scene and anything you have locked stay as they are.</p>'+
  '<div class="prs-new"><input data-fid="prs-name" data-in="prsName" type="text" maxlength="64" autocomplete="off" spellcheck="false" aria-label="Name for the new preset" placeholder="'+esc(spOf(st).name)+'" value="'+esc(st.prsName)+'"><button class="cgo" data-act="prssave">Save new</button></div>'+
  '<div class="prs-find"><div class="seg" role="radiogroup" aria-label="Which presets">'+tab('own','Yours')+tab('ready','Ready-made')+'</div><input id="prs-q" data-fid="prs-q" type="text" autocomplete="off" spellcheck="false" aria-label="Search the presets" placeholder="Search by name or space" value="'+esc(st.prsQ)+'">'+listenBtn(st,'prl')+'</div>'+
  (q&&!many(own?'own':'ready')&&(st.presets.length||st.prsReady.length)?'<p class="sce">Nothing here matches \u201c'+esc(q)+'\u201d.'+(many(own?'ready':'own')?' There are matches in '+(own?'Ready-made':'Yours')+'.':'')+'</p>':own?rows?'<div class="scl">'+rows+'</div>':'<p class="sce">No presets yet. Set up a sound you like, then save it.</p>':ready?'<div class="scl rdy">'+ready+'</div>':'<p class="sce">The ready-made presets are listed inside the plugin.</p>')+
  '<div class="cft">'+(st.prsBack?'<button class="lsm" data-act="prsback">Go back</button>':'')+abBtn()+'<button class="lsm" data-act="prsfolder">Show the folder</button><span class="ct'+(st.prsBad?' err':'')+'" role="status">'+(st.prsMsg?esc(st.prsMsg):st.prsStart||st.prsStartReady?'New '+prsNew()+' open with '+esc(st.prsStart||st.prsStartReady)+'.':'Copy the files to back them up or send them to someone.')+'</span></div></div></div>';}

/* ---- the licence: a trial, then activation online or with a code made on another device ---- */
st.lic=false;st.licOff=false;st.licKey='';st.licCode='';
st.licence={state:'trial',daysLeft:14,name:'',licence:'',machine:'',page:'',busy:false,message:'',error:false,testKey:false};
function onLicence(m){if(!m)return;var was=st.licence.state;st.licence=Object.assign({},st.licence,m);
 if(st.licence.state==='licensed'&&was!=='licensed'){st.licKey='';st.licCode='';st.licOff=false;}schedule();}
function onPasted(m){if(!m||(m.target!=='licKey'&&m.target!=='licCode'))return;st[m.target]=String(m.text||'').trim();renderLive();
 var f=live.querySelector(m.target==='licKey'?'#lic-key':'#lic-code');if(f){f.value=st[m.target];f.focus(ringed());f.selectionStart=f.selectionEnd=f.value.length;}}
function licenceHTML(){var L=st.licence,busy=!!L.busy,dis=busy?' disabled':'',body;
 var msg='<p class="lmsg'+(L.error?' err':'')+'">'+esc(L.message||'')+'</p>';
 if(L.state==='licensed'){
  body='<p>'+(L.name?'Licensed to '+esc(L.name)+' on this computer.':'Licensed on this computer.')+' It works offline from now on.</p>'+
   '<dl class="lkv"><dt>Licence number</dt><dd>'+esc(L.licence)+'</dd><dt>This computer</dt><dd>'+esc(L.machine)+'</dd></dl>'+msg+
   '<div class="cft"><button class="cgo stop" data-act="licoff"'+dis+'>Deactivate this computer</button><span class="ct">Frees one of the licence\u2019s three places, so you can move Drenched to another computer.</span></div>';}
 else{
  body='<p>'+(L.state==='ended'?'The trial has ended, so the reverb is muted and only the dry sound plays. Enter the licence number from your purchase email to bring it back.'
    :days(L.daysLeft)+' of the trial left. Enter the licence number from your purchase email to keep Drenched after that. Each licence works on three computers.')+'</p>'+
   '<label class="ll" for="lic-key">Licence number</label><div class="lrow"><input id="lic-key" data-fid="lic-key" data-in="licKey" autocomplete="off" spellcheck="false" placeholder="XXXXX-XXXXX-XXXXX-XXXXX-XXXXX" value="'+esc(st.licKey)+'"'+dis+'>'+
   '<button class="lsm" data-act="licpaste" data-v="licKey"'+dis+'>Paste</button><button class="cgo" data-act="licgo"'+dis+'>Activate</button></div>'+msg+
   '<button class="ldisc" data-act="licoffline" aria-expanded="'+st.licOff+'">Activate without internet</button>'+
   (st.licOff?'<ol class="lsteps"><li>On any device with internet, open <b>'+esc(L.page)+'</b>'+(JUCE?' <button class="lsm" data-act="licpage">Open</button>':'')+'</li>'+
    '<li>Enter your licence number and this computer\u2019s code:<span class="lcode"><b class="lmono">'+esc(L.machine)+'</b><button class="lsm" data-act="liccopy">Copy</button></span></li>'+
    '<li>Paste the activation code it gives you:<div class="lrow top"><textarea id="lic-code" data-fid="lic-code" data-in="licCode" spellcheck="false" aria-label="Activation code" placeholder="DRN1.\u2026"'+dis+'>'+esc(st.licCode)+'</textarea>'+
    '<button class="lsm" data-act="licpaste" data-v="licCode"'+dis+'>Paste</button><button class="cgo" data-act="liccode"'+dis+'>Use code</button></div></li></ol>':'');}
 var dev=L.testKey?'<p class="ldev">Development build: its activation codes use the published test key, so this copy is not for sale.</p>':'';
 return '<div class="cap lic" role="dialog" aria-modal="true" aria-labelledby="lic-h" tabindex="-1" data-fid="dlg-lic"><div class="cbox"><div class="chd"><h2 id="lic-h">'+(L.state==='licensed'?'Licence':'Activate Drenched')+'</h2><button class="cx" data-act="licence" aria-label="Close">Close</button></div>'+body+dev+'</div></div>';}
function licActivate(){if(JUCE)JUCE.emitEvent('licenceActivate',{licence:st.licKey});else st.licence=Object.assign({},st.licence,{message:'Activation works inside the plugin.',error:true});}
/* ---- Report a bug: what happened, sent to the developer with this setup's details. A crash
   report Drenched saved last time is offered here too, and sent only if the person chooses. ---- */
st.rep=false;st.repText='';st.repMail='';st.repShow=false;
st.report={state:'idle',message:'',crash:false,details:'',steps:'',crashText:''};
/* ---- the tips: a spotlight on one control at a time, with a card beside it. The card is
   drawn like any window; where it and the spot go is measured after the page is drawn
   (tourFit), since every look lays the controls out differently. ---- */
var tourNew=false;
/* a tip's control: the first match on the screen itself, never one in a window (the tour's own,
   or the Spaces window that Tips is closing while the list is made) */
function tourTarget(sc,sel){if(!sc||!sel)return null;var ns=sc.querySelectorAll(sel);for(var k=0;k<ns.length;k++)if(!ns[k].closest('[role="dialog"]'))return ns[k];return null;}
function tourSteps(){var sc=live.firstElementChild,out=[];if(!sc)return out;var has=function(sel){return !!tourTarget(sc,sel);};TIPS.forEach(function(t,i){if(has(t.sel))out.push({i:i,alt:false});else if(t.alt&&has(t.alt.sel))out.push({i:i,alt:true});});return out;}
/* the tip at a step of the tour, with the words and control it shows there */
function tourTip(list,i){var e=list[Math.min(i,list.length-1)],t=TIPS[e.i];return e.alt?Object.assign({},t,t.alt):st.app&&t.app?Object.assign({},t,{b:t.app}):t;}
function openTour(welcome){if(ALONE)return;st.browse=false;st.hint=null;st.tourList=null;st.tour=welcome?-1:0;tourNew=!!welcome;}
function closeTour(){st.tour=null;st.tourList=null;if(tourNew&&JUCE)JUCE.emitEvent('tipsSeen',{});tourNew=false;}
function tourList(){if(!st.tourList)st.tourList=tourSteps();return st.tourList;}
function tourNext(){var n=tourList().length;if(st.tour<0&&n)st.tour=0;else if(st.tour+1<n)st.tour++;else closeTour();}
function tourBack(){if(st.tour>0)st.tour--;}
function tourHTML(){var i=st.tour,list=i<0?null:tourList(),n=list?list.length:0,tip=null,body;
 if(i>=0){if(!n)return '';i=Math.min(i,n-1);tip=tourTip(list,i);}
 if(i<0)body='<div class="tour-pic" aria-hidden="true"></div><h2 id="tour-h">Welcome to Drenched</h2><p>Quick tips point out what each part of the screen does, in the look you\u2019re in. They take about a minute. See them again any time from Tips in the Spaces window, or with the ? key.</p>'+
  '<div class="tour-ft"><button class="tour-b" data-act="tourskip">Not now</button><span class="tour-sp"></span><button class="cgo" data-act="tournext">Show me</button></div>';
 else body='<div class="tour-hd"><h2 id="tour-h">'+tip.t+'</h2><em>'+(i+1)+' of '+n+'</em></div><p>'+tip.b+'</p>'+
  '<div class="tour-ft"><button class="tour-b" data-act="tourskip">Skip</button><span class="tour-sp"></span>'+(i>0?'<button class="tour-b" data-act="tourback">Back</button>':'')+'<button class="cgo" data-act="tournext">'+(i===n-1?'Done':'Next')+'</button></div>';
 return '<div class="tour'+(i<0?' welcome':'')+'" role="dialog" aria-modal="true" aria-labelledby="tour-h" tabindex="-1" data-fid="dlg-tour"><div class="tour-spot" aria-hidden="true"></div><div class="tour-card">'+body+'</div></div>';}
/* The spot takes the control's place on the 1200x760 screen (the screen is scaled, so the
   measurements are scaled back) and the card sits below it, else above, else beside it. A tip
   whose control has gone (a view changed under it) is shown in the middle, without a spot. */
function tourFit(){var d=live.querySelector('.tour');if(!d)return;var sc=live.firstElementChild,spot=d.querySelector('.tour-spot'),card=d.querySelector('.tour-card'),i=st.tour,tip=i>=0&&st.tourList&&st.tourList.length?tourTip(st.tourList,i):null,n=tip?tourTarget(sc,tip.sel):null;
 if(n&&tip.up&&n.parentElement!==sc)n=n.parentElement;
 var sr=sc.getBoundingClientRect(),k=sr.width/W||1,cw=card.offsetWidth,ch=card.offsetHeight,pad=8,S=null;
 if(n){var r=n.getBoundingClientRect();if(r.width>0&&r.height>0){S={l:Math.max(0,(r.left-sr.left)/k-pad),t:Math.max(0,(r.top-sr.top)/k-pad)};S.w=Math.min(W-S.l,r.width/k+2*pad);S.h=Math.min(H-S.t,r.height/k+2*pad);}}
 d.classList.toggle('lit',!!S);
 if(S){spot.style.left=S.l+'px';spot.style.top=S.t+'px';spot.style.width=S.w+'px';spot.style.height=S.h+'px';}
 var m=14,x,y;
 if(!S){x=(W-cw)/2;y=(H-ch)/2;}
 else if(S.t+S.h+m+ch<=H-12){y=S.t+S.h+m;x=S.l+S.w/2-cw/2;}
 else if(S.t-m-ch>=12){y=S.t-m-ch;x=S.l+S.w/2-cw/2;}
 else if(S.l+S.w+m+cw<=W-12){x=S.l+S.w+m;y=S.t+S.h/2-ch/2;}
 else if(S.l-m-cw>=12){x=S.l-m-cw;y=S.t+S.h/2-ch/2;}
 else{x=S.l+S.w/2-cw/2;y=S.t+S.h-m-ch;}
 card.style.left=clamp(x,12,W-12-cw)+'px';card.style.top=clamp(y,12,H-12-ch)+'px';}
function onReport(m){if(!m)return;var was=st.report.state;st.report=Object.assign({},st.report,m);if(st.report.state==='sent'&&was!=='sent')st.repText='';schedule();}
function reportHTML(){var R=st.report,crash=!!R.crash,busy=R.state==='sending',dis=busy?' disabled':'';
 var sent=[R.details,R.steps?'What Drenched last did:\n'+R.steps:'',crash&&R.crashText?'Crash:\n'+R.crashText:''].filter(Boolean).join('\n\n');
 var body=(crash?'<p>Drenched closed unexpectedly on <b>'+esc(R.crash)+'</b> and saved a crash report. Sending it helps get it fixed. If you remember what you were doing, say so below.</p>'
   :'<p>Say what happened and it goes to the developer, with this setup\u2019s details: version, format, host, computer, audio settings, space and look.</p>')+
  '<label class="ll" for="rep-text">'+(crash?'What were you doing, if you remember?':'What were you doing, and what went wrong?')+'</label>'+
  '<div class="lrow top"><textarea id="rep-text" data-fid="rep-text" data-in="repText" placeholder="Step by step: what you did, what you expected, and what happened instead"'+dis+'>'+esc(st.repText)+'</textarea></div>'+
  '<label class="ll" for="rep-mail">Your email, if you\u2019d like a reply (optional)</label>'+
  '<div class="lrow"><input id="rep-mail" data-fid="rep-mail" data-in="repMail" type="text" inputmode="email" autocomplete="email" spellcheck="false" value="'+esc(st.repMail)+'"'+dis+'></div>'+
  '<button class="ldisc" data-act="repshow" aria-expanded="'+st.repShow+'">What\u2019s sent with it</button>'+
  (st.repShow?'<pre class="rpre" tabindex="0" aria-label="What\u2019s sent with it">'+esc(sent||'\u2026')+'</pre>':'')+
  '<p class="lmsg'+(R.state==='failed'?' err':'')+'">'+esc(R.message||'')+'</p>'+
  '<div class="cft"><button class="cgo" data-act="repsend"'+dis+'>'+(crash?'Send crash report':'Send report')+'</button>'+
  '<button class="lsm" data-act="repcopy"'+dis+'>Copy instead</button>'+(crash?'<button class="lsm" data-act="repdismiss"'+dis+'>Don\u2019t send</button>':'')+'</div>';
 return '<div class="cap lic rep" role="dialog" aria-modal="true" aria-labelledby="rep-h" tabindex="-1" data-fid="dlg-rep"><div class="cbox"><div class="chd"><h2 id="rep-h">'+(crash?'Send a crash report':'Report a bug')+'</h2><button class="cx" data-act="report" aria-label="Close">Close</button></div>'+body+'</div></div>';}
function repSend(){var R=st.report;if(!R.crash&&!st.repText.trim()){st.report=Object.assign({},R,{state:'failed',message:'Say what happened first: what you did, what you expected, and what happened instead.'});return;}
 if(JUCE)JUCE.emitEvent('reportSend',{description:st.repText,replyTo:st.repMail,crash:!!R.crash});else st.report=Object.assign({},R,{state:'failed',message:'Reports are sent from inside the plugin.'});}

/* ---- rendering ---- */
/* the standalone app has a strip under the screen (desk.js), and the two are scaled as one */
function strip(){return st.app&&!ALONE?DESK_H:0;}
function scaled(down){var w=live.clientWidth,h=live.clientHeight,all=H+strip(),sc=Math.min(w/W,h/all);return 'translate('+((w-W*sc)/2).toFixed(2)+'px,'+((h-all*sc)/2+down*sc).toFixed(2)+'px) scale('+sc.toFixed(5)+')';}
function fit(){var el=live.firstElementChild,desk=el&&el.nextElementSibling;if(!el)return;
 el.style.transform=scaled(0);if(desk)desk.style.transform=scaled(H);
 var frs=live.querySelectorAll('.sk>.fr');for(var i=0;i<frs.length;i++){var s2=frs[i].firstElementChild;if(s2)s2.style.transform='scale('+(frs[i].clientWidth/W).toFixed(5)+')';}
 if(st.wf||st.eq)drawDisplays();
 lookFit();}
/* Replacing the page blurs an edited field, whose change handler redraws too: that redraw
   waits for this one to finish, as two at once fail. */
var rendering=false,renderAgain=false;
/* The page is brought up to date in place: each element is kept and given its new attributes
   and text, and only what has no counterpart is added or removed. So the control that has the
   keyboard keeps it, a field being typed in keeps its text and selection (it would otherwise
   be blurred, committing half a value, and break an input method's composition), a scrolled
   list keeps its place, a screen reader hears no new control, and a transition or an animation
   runs on. The field being typed in (typed) keeps the value it shows; the one the change handler
   is committing (committed) takes the new, formatted value, as any field not being typed in. */
var committed=null;
function morph(o,m,typed){
 if(o.nodeType!==m.nodeType||o.nodeName!==m.nodeName){o.parentNode.replaceChild(m,o);return;}
 if(o.nodeType===3){if(o.nodeValue!==m.nodeValue)o.nodeValue=m.nodeValue;return;}
 if(o.nodeType!==1)return;
 var i,at;for(i=o.attributes.length-1;i>=0;i--){at=o.attributes[i].name;if(!m.hasAttribute(at)&&!(o===typed&&at==='value'))o.removeAttribute(at);}
 for(i=0;i<m.attributes.length;i++){at=m.attributes[i];if(!(o===typed&&at.name==='value')&&o.getAttribute(at.name)!==at.value)o.setAttribute(at.name,at.value);}
 if(!(o===typed&&o.tagName==='TEXTAREA'))morphKids(o,m,typed);}
function morphKids(o,m,typed){var oc=o.childNodes,mc=Array.prototype.slice.call(m.childNodes),n=Math.min(oc.length,mc.length),i;
 for(i=0;i<n;i++)if(!oc[i].isEqualNode(mc[i]))morph(oc[i],mc[i],typed);// most of the page is as it was, which the browser finds out quickest
 while(o.childNodes.length>mc.length)o.removeChild(o.lastChild);
 for(i=o.childNodes.length;i<mc.length;i++)o.appendChild(mc[i]);}
function renderLive(){if(rendering){renderAgain=true;return;}rendering=true;try{drawLive();rigAfterDraw(live);}finally{rendering=false;}if(renderAgain){renderAgain=false;renderLive();}}
// A look can show a value twice (a readout at the top and the field under its knob). Each copy
// gets its own focus id (ro-decay, ro-decay~2), so a redraw gives focus back to the one being edited.
function uniqueFids(h){var seen={};return h.replace(/ data-fid="([^"]*)"/g,function(m,f){var n=seen[f]=(seen[f]||0)+1;return n===1?m:' data-fid="'+f+'~'+n+'"';});}
// Named areas for screen readers to jump between (space, decay, controls), per look and for Stage.
var REGIONS={anodised:[['.an-top','Space'],['.an-win','Decay'],['.an-deck','Controls']],
 section:[['.se-head','Space'],['.se-right>div:first-child','Decay'],['.se-sched','Controls'],['.se-acts','Actions']],
 catalogue:[['.ca-nav','Space'],['.ca-fig','Decay'],['.ca-list','Controls'],['.ca-mix','Mix and actions']],
 field:[['.fi-sp','Space'],['.fi-heat','Decay'],['.fi-rail','Controls']],
 vitrine:[['.vi-nav','Space'],['.vi-lens','Decay'],['.vi-rail','Controls']],
 signal:[['.si-space','Space'],['.si-bars','Decay'],['.si-rail','Controls'],['.si-vals','More controls']],
 aperture:[['.ap-name','Space'],['.ap-graph','Decay'],['.ap-bar','Controls']],
 contact:[['.co-print','Space'],['.co-fad','Decay'],['.co-list','Controls'],['.co-mix','Mix and actions']],
 strata:[['.st-photo','Space'],['.st-ridges','Decay'],['.st-ctl','Controls'],['.st-acts','Actions']],
 rotunda:[['.rt-nav','Space'],['.rt-round','Decay'],['.rt-mix','Mix'],['.rt-grid','Controls'],['.rt-acts','Actions']],
 material:[['.ma-head','Space'],['.ma-graph','Decay'],['.ma-ctl','Controls']],
 folio:[['.fo-hero','Space'],['.fo-fig','Decay'],['.fo-page>.fo-col:last-child','Controls']],
 stage:[['.stg-top','Space'],['.stg-nums','Readouts'],['.stg-met','Output meters'],['.stg-dec','Decay'],['.stg-ct','Controls']]};
function landmarks(sc){(REGIONS[sc.classList.contains('stage')?'stage':st.skin]||[]).forEach(function(r){var n=sc.querySelector(':scope>'+r[0])||sc.querySelector(r[0]);if(n&&!n.hasAttribute('role')){n.setAttribute('role','region');n.setAttribute('aria-label',r[1]);}});}
// Text that a person sets wider or taller (text spacing, a bigger system font) must not run over its
// neighbours on the fixed 1200 x 760 screen. Each entry is [box, text in it, which way]: while the box overflows,
// the text is set smaller, down to 60 % or the entry's own share. A column that still overflows scrolls instead of spilling.
// While Freeze is on, the ring around it reaches 3 px past the button, and that much doesn't count.
// At the designed sizes nothing overflows, so none of this changes how a look is drawn.
var FIT=[['.si-space','.si-space .nm','h'],['.rt-side','.rt-side h3','h'],['.ma-head h3','.ma-head h3','w'],['.vi-name h3','.vi-name h3','h',0.5],['.an-name b','.an-name b','w'],['.ap-name h3','.ap-name h3','w'],
  ['.ca-long','.ca-long','h'],['.co-cap h3','.co-cap h3','h'],['.st-name h3','.st-name h3','h'],['.fo-title h3','.fo-title h3','h'],['input.ro','input.ro','w']],
 SPILL='.rt-side,.co-right,.fo-col,.si-rail,.vi-rail,.ma-ctl,.fi-rail';
function over(e,m){return m!=='h'&&e.scrollWidth>e.clientWidth+1||m!=='w'&&e.scrollHeight>e.clientHeight+(e.querySelector('[data-act="freeze"][aria-pressed="true"]')?3:1);}
function fitText(){var sc=live.querySelector('.screen');if(!sc)return;
 sc.querySelectorAll('[data-fitted]').forEach(function(t){t.style.fontSize='';t.removeAttribute('data-fitted');});
 FIT.forEach(function(f){sc.querySelectorAll(f[0]).forEach(function(box){if(!over(box,f[2]))return;var t=box.matches(f[1])?box:box.querySelector(f[1]);if(!t)return;
  var fs=parseFloat(getComputedStyle(t).fontSize),min=fs*(f[3]||0.6);while(over(box,f[2])&&fs>min){fs*=0.93;t.style.fontSize=fs.toFixed(2)+'px';t.setAttribute('data-fitted','');}});});
 sc.querySelectorAll(SPILL).forEach(function(c){c.classList.toggle('spill',over(c,'h'));});}
if(document.fonts&&document.fonts.addEventListener)document.fonts.addEventListener('loadingdone',function(){fitText();});
/* What script adds to a page it has drawn goes into the new one before the two are compared, so a redraw
   touches only what has changed. The scale matters most: taken off and put back, it had WebKit (every Mac,
   and Linux) lay out and paint the whole window again, up to a quarter of a second for each step of a drag. */
function finish(sc,desk){if(!sc)return;sc.style.transform=scaled(0);sc.classList.toggle('held',!!drag);landmarks(sc);describeControls(sc);modal(sc);specBars(sc);wfNote(sc);
 if(desk){desk.style.transform=scaled(H);describeControls(desk);if(topDialog(sc))desk.setAttribute('inert','');}
 // each card in Skins keeps its own scale, and a display its size in pixels (a canvas given its size again is wiped)
 var pair=function(sel,f){var was=live.querySelectorAll(sel),now=sc.querySelectorAll(sel);for(var i=0;i<now.length;i++)if(was[i])f(was[i],now[i]);};
 pair('.sk>.fr>.screen',function(o,n){n.style.transform=o.style.transform;});
 pair('canvas[data-cv]',function(o,n){n.width=o.width;n.height=o.height;});
 // the help tag and the tour stay in their places until they are measured again, and More beside a note cut short
 ['.tip','.tour','.tour-spot','.tour-card'].forEach(function(sel){pair(sel,function(o,n){if(o.style.cssText)n.style.cssText=o.style.cssText;['up','dn','lit'].forEach(function(c){n.classList.toggle(c,o.classList.contains(c));});});});
 var was=live.firstElementChild;if(!was||was.className!==sc.className)return;
 pair('.hint-more',function(o,n){if(n.hidden&&(drag||o.getAttribute('data-v')===n.getAttribute('data-v')))n.hidden=o.hidden;});
 // an open list of recordings stays on the side it opened to; put there again, it would open anew at each redraw
 pair('.pc-menu',function(o,n){['up','right'].forEach(function(c){n.parentNode.classList.toggle(c,o.parentNode.classList.contains(c));});});}
function drawLive(){var a=document.activeElement,af=a&&live.contains(a)?a:null,fid=af?af.getAttribute('data-fid'):null,bl=live.querySelector('.brw-list,.scl,.crs'),blt=bl?bl.scrollTop:0;
 var text=!!af&&af.matches('input,textarea'),v=text?af.value:'',s0=text?af.selectionStart:0,s1=text?af.selectionEnd:0,all=text&&s0===0&&s1===v.length,typed=text&&af!==committed&&v!==af.defaultValue?af:null;
 resetIds();var seen=viewState(),html=ALONE?'<div class="sys s-'+st.skin+' screen"'+(STYLE[st.skin]?' style="'+STYLE[st.skin](st)+'"':'')+'></div>':screenHTML(st.skin,seen);if(st.capture)html=html.slice(0,-6)+captureHTML()+'</div>';if(st.desc)html=html.slice(0,-6)+describeHTML()+'</div>';if(st.lic)html=html.slice(0,-6)+licenceHTML()+'</div>';if(st.rep)html=html.slice(0,-6)+reportHTML()+'</div>';if(st.credits)html=html.slice(0,-6)+creditsHTML()+'</div>';if(st.news)html=html.slice(0,-6)+newsHTML()+'</div>';if(st.tag)html=html.slice(0,-6)+tagHTML()+'</div>';if(st.spk)html=html.slice(0,-6)+speakersHTML()+'</div>';if(st.scn)html=html.slice(0,-6)+scenesHTML()+'</div>';if(st.prs)html=html.slice(0,-6)+presetsHTML()+'</div>';if(st.irs)html=html.slice(0,-6)+irsHTML()+'</div>';if(st.eq)html=html.slice(0,-6)+eqHTML()+'</div>';if(st.wf)html=html.slice(0,-6)+wfHTML()+'</div>';if(st.mics)html=html.slice(0,-6)+micsHTML(st)+'</div>';if(st.thru)html=html.slice(0,-6)+thruHTML(st)+'</div>';if(st.look)html=html.slice(0,-6)+lookHTML(st)+'</div>';if(st.skins)html=html.slice(0,-6)+pickerHTML()+'</div>';if(audioShows())html=html.slice(0,-6)+audioHTML(st)+'</div>';if(st.tour!=null)html=html.slice(0,-6)+tourHTML()+'</div>';if(strip())html+=deskHTML(seen);html=uniqueFids(html);
 var t=document.createElement('template');t.innerHTML=html;finish(t.content.children[0],t.content.children[1]);morphKids(live,t.content,typed);
 // a field shows the value it was drawn with, unless it is being typed in
 live.querySelectorAll('input,textarea').forEach(function(f){if(f!==typed&&f!==document.activeElement&&f.value!==f.defaultValue)f.value=f.defaultValue;});
 var kept=!!af&&live.contains(af);
 if(kept&&typed){if(af.value!==v){af.value=v;af.setSelectionRange(s0,s1);}}
 else if(kept&&text&&(af.value!==af.defaultValue||af.value!==v)){af.value=af.defaultValue;if(all)af.select();else af.selectionStart=af.selectionEnd=af.value.length;}
 fitText();fit();drawHeat();syncDisplays();cutNote();menuFit();tourFit();tagFit();noteTimer();
 if(blt){var bl2=live.querySelector('.brw-list,.scl,.crs');if(bl2&&bl2.scrollTop!==blt)bl2.scrollTop=blt;}
 var dl=topDialog();
 if(fid&&!kept){var n=live.querySelector('[data-fid="'+fid+'"]');if(n&&!n.closest('[inert]')){n.focus(ringed());if(n.matches('input,textarea'))n.selectionStart=n.selectionEnd=n.value.length;}}
 // A dialog keeps the keyboard even when the control that had it is redrawn away.
 if(dl&&!dl.contains(document.activeElement)){var d=dl.classList.contains('aud')?dl.querySelector('.cgo'):st.look?dl.querySelector('.lk-v'):st.thru&&dl.classList.contains('thd')?dl.querySelector('.th[tabindex="0"]'):st.browse?live.querySelector('#brw-q'):st.desc&&dl.classList.contains('dsc')?dl.querySelector('#desc-q:not([disabled])'):st.skins?dl.querySelector('.sk[aria-current="true"]'):dl.querySelector('.cgo:not([disabled])')||dl.querySelector('.cx');(d||dl).focus(ringed());}
 // Closed, it gives the keyboard back to the control that opened it; one opened with the mouse to the page, for Tab to go on from there.
 else if(!dl&&opener){var o=live.querySelectorAll(opener.sel),oe=o[opener.i]||o[0],om=opener.mouse;opener=null;if(oe&&!live.contains(document.activeElement)){oe.focus(ringed());if(om)oe.blur();}}
 if(!dl)opener=null;
 // WebKit tells nobody when the control that had the keyboard is drawn away: the hint line stops explaining it
 if(peekFoc&&!live.contains(document.activeElement)){peekFoc=null;setPeek();}
 deskAfter();announce();}
/* ---- windows: an open one is modal. What is behind it is inert, so neither the keyboard nor
   a screen reader reaches it, Tab and Shift+Tab go round the window's own controls, and
   closing it, however it closes, gives the keyboard back to the control that opened it (kept
   as a selector and its place among the matches, as the page is redrawn in between). Opened
   with the mouse and closed without a Tab, it leaves the keyboard to the page: Space is the host's
   play then, and must not press that control again. ---- */
var opener=null;
/* More shows only when the note doesn't fit its strip */
function cutNote(){var m=live.firstElementChild&&live.firstElementChild.querySelector('.hint-more');if(!m||!m.hidden)return;var h=m.previousElementSibling;if(h&&!h.classList.contains('empty')&&(h.scrollWidth>h.clientWidth+1||h.scrollHeight>h.clientHeight+1))m.hidden=false;}
/* the captured positions' menu opens upwards, or to the left, where it would leave the screen */
function menuFit(){var pm=live.querySelector('.pc-menu');if(!pm)return;var sc=live.firstElementChild.getBoundingClientRect(),r=pm.getBoundingClientRect();if(r.bottom>sc.bottom-6)pm.parentNode.classList.add('up');if(r.right>sc.right-6)pm.parentNode.classList.add('right');}
/* A note stays for a while, long enough to read, then the strip goes quiet again; one opened
   with More stays until it is closed. */
var noteShown=null,noteAt=0,noteT=0;
function noteTimer(){if(st.note===noteShown)return;noteShown=st.note;noteAt=Date.now();clearTimeout(noteT);
 if(st.note)noteT=setTimeout(function(){if(st.note===noteShown&&!st.noteOpen){st.note=null;renderLive();}},st.note===errNote?15000:9000);}
function dialogOpen(){return !ALONE&&!!(st.audio||st.mics||st.thru||st.look||st.skins||st.browse||st.capture||st.desc||st.lic||st.rep||st.credits||st.news||st.spk||st.scn||st.prs||st.irs||st.eq||st.wf||st.tour!=null);}
function topDialog(page){var sc=page||live.firstElementChild,d=null;if(sc)for(var c=sc.firstElementChild;c;c=c.nextElementSibling)if(c.getAttribute('role')==='dialog')d=c;return d;}
function modal(sc){var d=topDialog(sc);if(d)for(var c=sc.firstElementChild;c;c=c.nextElementSibling)if(c!==d)c.setAttribute('inert','');}
function tabStops(d){return Array.prototype.filter.call(d.querySelectorAll('button,input,select,textarea,[tabindex]'),function(x){return !x.disabled&&x.getAttribute('tabindex')!=='-1'&&!x.closest('[inert]')&&x.getClientRects().length>0;});}
function refOf(el){if(!el||!el.getAttribute||!live.contains(el))return null;var q=function(n){var v=el.getAttribute(n);return v==null?'':'['+n+'="'+v.replace(/["\\]/g,'\\$&')+'"]';},f=q('data-fid'),sel=f||(q('data-act')+q('data-v')+q('data-k'));
 return sel?{sel:sel,i:Array.prototype.indexOf.call(live.querySelectorAll(sel),el)}:null;}
/* ---- status messages: the notes, a capture's progress, the licence's answers and the
   waterfall's state go to a region outside the redrawn page, so a screen reader hears each
   once; errors go to an assertive one. The meters and the hint are not announced. ---- */
var sayPolite=document.getElementById('say'),sayAlert=document.getElementById('say-err'),saidNote=null,errNote=null,saidCap='',saidLic='',saidRep='',saidWf='',saidApp='';
function plain(html){var t=document.createElement('template');t.innerHTML=html;return t.content.textContent.replace(/\s+/g,' ').trim();}
function say(text,err){var el=err?sayAlert:sayPolite,other=err?sayPolite:sayAlert;if(!el||!text)return;if(other)other.textContent='';
 // the same words again are a new message: a no-break space makes them differ
 el.textContent=el.textContent===text?text+'\u00a0':text;}
function announce(){if(st.note!==saidNote){saidNote=st.note;if(st.note)say(plain(st.note),st.note===errNote);}
 var cs=st.capStatus,c=st.capture?(cs.stage==='working'&&!cs.recording?'Working out the impulse response.':cs.message+(cs.remark?' '+cs.remark:'')):'';if(c!==saidCap){saidCap=c;if(c)say(c,cs.stage==='failed');}
 var L=st.licence,l=st.lic&&L.message||'';if(l!==saidLic){saidLic=l;if(l)say(l,!!L.error);}
 var R=st.report,r=st.rep&&R.message||'';if(r!==saidRep){saidRep=r;if(r)say(r,R.state==='failed');}
 var A=audioShows()&&st.app.message,m=A?A.title+'. '+A.text:'';if(m!==saidApp){saidApp=m;if(m)say(plain(esc(m)),true);}
 if(!st.wf)saidWf='';}
/* ---- motion: a change of space, scene or snapshot settles over a moment rather than jumping.
   The drawing is handed a view of the state whose numbers run from the old values to the new;
   the state itself, and what the host is told, change at once. A drag cuts it short, and
   reduced motion skips it. The old photograph lies over the new for a moment and fades. ---- */
var tw=null,TW_KEYS=['bands','rbands'].concat(Object.keys(P).filter(function(k){return P[k].max>1&&!/^eq\d+[so]$/.test(k)&&k!=='preNote'&&k!=='gateNote'&&k!=='echoNote'&&k!=='shimInt'&&k!=='thing';}));
function reduced(){return !!(window.matchMedia&&window.matchMedia('(prefers-reduced-motion: reduce)').matches);}
function twSnap(){var o={};TW_KEYS.forEach(function(k){var x=st[k];o[k]=Array.isArray(x)?x.slice():x;});return o;}
function twStart(from){if(reduced()||drag)return;
 var keys=TW_KEYS.filter(function(k){var a=from[k],b=st[k];if(a==null||b==null)return false;return Array.isArray(b)?b.some(function(x,i){return Math.abs(x-a[i])>1e-6;}):Math.abs(b-a)>1e-6;});
 if(!keys.length)return;tw={from:from,keys:keys,t0:performance.now(),ms:480,p:0};requestAnimationFrame(twFrame);}
function twFrame(){if(!tw)return;var p=Math.min(1,(performance.now()-tw.t0)/tw.ms);tw.p=1-Math.pow(1-p,3);if(p>=1)tw=null;renderLive();if(tw)requestAnimationFrame(twFrame);}
function viewState(){if(!tw)return st;var v=Object.create(st),e=tw.p;tw.keys.forEach(function(k){var a=tw.from[k],b=st[k];v[k]=Array.isArray(b)?b.map(function(x,i){return a[i]+(x-a[i])*e;}):a+(b-a)*e;});return v;}
var fadeT=0;function fadeFrom(i){var sp=SPACES[i];if(!sp||!sp.img||reduced())return;st.fade={cls:phc(sp)};clearTimeout(fadeT);fadeT=setTimeout(function(){st.fade=null;renderLive();},700);}
var raf=0;function schedule(){if(!raf)raf=requestAnimationFrame(function(){raf=0;renderLive();sync();syncUi();});}
window.schedule=schedule;
window.addEventListener('resize',fit);
if(window.ResizeObserver)new ResizeObserver(fit).observe(live);

/* The window's corner. The plugin follows the mouse itself, and is told when to look. Only the
   button ends it: some hosts take the keyboard from the page for a moment at every press. */
(function(){var c=document.getElementById('corner'),held=false,due=0;
 function tell(what){JUCE.emitEvent('corner',what);}
 function drop(){if(held&&due)tell('moved');held=false;}
 c.addEventListener('pointerdown',function(e){if(e.button!==0)return;held=true;try{c.setPointerCapture(e.pointerId);}catch(_){}e.preventDefault();tell('taken');});
 window.addEventListener('pointermove',function(e){if(!held)return;if(!(e.buttons&1)){drop();return;}
  if(!due)due=requestAnimationFrame(function(){due=0;if(held)tell('moved');});},true);
 ['pointerup','pointercancel'].forEach(function(n){window.addEventListener(n,drop,true);});
 c.addEventListener('dblclick',function(){tell('usual');});})();

/* ---- interaction ---- */
function snap(s){var o={sp:s.sp,bands:s.bands.slice(),rbands:s.rbands.slice(),link:s.link};for(var k in PID)if(k!=='freeze'&&k!=='bypass'&&k!=='lvl')o[k]=s[k];return o;}
/* a new space brings its curve to both sides; the link state stays as it was */
function changeSpace(i){var old=snap(st),sp=SPACES[i],held=[];if(i!==st.sp)fadeFrom(st.sp);st.sp=i;st.bands=sp.bands.slice();st.rbands=sp.bands.slice();st.pre=sp.pre;st.size=100;if(sp.algorithm){st.diff=sp.diff;st.dens=sp.dens;}
 if(st.locks.decay){var f=decayOf(old.bands)/decayOf(sp.bands),sc=function(b){return clamp(b*f,0.1,20);};st.bands=st.bands.map(sc);st.rbands=st.rbands.map(sc);held.push('Decay');}
 if(st.locks.pre){st.pre=old.pre;held.push('Pre-delay');}if(st.locks.size){st.size=old.size;held.push('Size');}
 ['mix','bright','el','dist'].forEach(function(k){if(st.locks[k])held.push(P[k].l);});
 st.hint=null;st.note='<b>'+esc(sp.name)+'</b> loaded.'+(held.length?' Locked and held: '+held.join(', ')+'.':' Lock a value to hold it when you change space.')+(sp.credit?' Recording: '+esc(sp.credit)+', '+esc(sp.licence)+'.':'');return held;}
var drag=null,eqTap=null,knTap=null;
/* the field that types control k's value, nearest the control first; it takes the keyboard with its text selected */
function typeValue(k,near){var sel='input[data-type="'+k+'"]',fs=Array.prototype.slice.call(near.querySelectorAll(sel)).concat(Array.prototype.slice.call(live.querySelectorAll(sel)));
 for(var i=0;i<fs.length;i++)if(fs[i].getClientRects().length&&!fs[i].closest('[inert]')){fs[i].focus(ringed());fs[i].select();clickedIn=fs[i];return true;}return false;}
var MAC=/Mac/.test(navigator.platform||'');
// Only the main button drags: a right press, or a Control click on a Mac, opens the host's menu for a control.
live.addEventListener('pointerdown',function(e){var t=e.target;endDrag();rigUp();tw=null;if(t.closest('input,button,select'))return;if(e.button!==0||(MAC&&e.ctrlKey))return;
 if(rigDown(e)||lookDown(e))return;
 var kn=t.closest('[data-knob]'),lis=t.closest('[data-drag]'),dg=t.closest('svg[data-decay]'),en=t.closest('[data-eqn]'),eg=t.closest('svg[data-eqg]');
 if(en){var es=en.closest('svg'),ei=+en.getAttribute('data-eqn'),alt=(e.altKey||e.ctrlKey)&&eqBell(st,ei),now=Date.now();
  // the page is redrawn between the two clicks, so a double click is counted here: it returns the band to 0 dB
  if(eqTap&&eqTap.i===ei&&now-eqTap.t<400){eqTap=null;eqSet(ei,'g',0);st.note=null;schedule();e.preventDefault();return;}eqTap={i:ei,t:now};
  drag=Object.assign(eqGeom(es),{type:'eq',i:ei,alt:alt,x0:e.clientX,y0:e.clientY,f0:st[eqKey(ei,'f')],g0:st[eqKey(ei,'g')],q0:st[eqKey(ei,'q')],ids:eqIds(ei,alt)});
  st.eqCur=ei;schedule();}
 else if(eg&&!t.closest('[data-act]')){// an empty spot: a double click adds a band there; a single click chooses none
  var gd=eqGeom(eg),gs=gd.w/gd.rect.width,at=eqAt(gd,(e.clientX-gd.rect.left)*gs,(e.clientY-gd.rect.top)*gs),gnow=Date.now();
  if(gd.polar&&(at.r<gd.r0-20||at.r>gd.r1+20))return;
  if(eqTap&&eqTap.i===-1&&gnow-eqTap.t<400){eqTap=null;var ni=eqAdd(at.f,clamp(at.g,-EQ_DB,EQ_DB));if(ni>=0){st.hint=null;renderLive();sync();var nn=live.querySelector('[data-fid="eqn-'+ni+'"]');if(nn)nn.focus(ringed());}e.preventDefault();return;}
  eqTap={i:-1,t:gnow};if(st.eqCur!=null){st.eqCur=null;schedule();}return;}
 else if(kn){var k0=kn.getAttribute('data-knob'),k=vk(st,k0),h=kn.getAttribute('data-h')==='1',know=Date.now();
  // a double click (the page is redrawn between the clicks, so it is counted here) opens the value to type
  if(knTap&&knTap.k===k&&know-knTap.t<400&&Math.abs(e.clientX-knTap.x)<6&&Math.abs(e.clientY-knTap.y)<6){knTap=null;e.preventDefault();typeValue(k0,kn);return;}
  knTap={k:k,t:know,x:e.clientX,y:e.clientY};drag={type:'knob',k:k,h:h,x0:e.clientX,y0:e.clientY,n0:to01(k,getV(st,k)),w:kn.getBoundingClientRect().width*(W/live.firstElementChild.getBoundingClientRect().width),ids:k==='decay'?(st.link?BAND_ID.slice():BAND_ID.concat(RBAND_ID)):[PID[k]]};}
 else if(lis){var sv=lis.closest('svg');drag={type:'lis',rect:sv.getBoundingClientRect(),w:+sv.getAttribute('data-w'),mode:sv.getAttribute('data-mode'),ox:+sv.getAttribute('data-ox'),oy:+sv.getAttribute('data-oy'),sc:+sv.getAttribute('data-sc'),rw:+sv.getAttribute('data-rw'),ids:lis.getAttribute('data-drag')==='src'?[PID.sx]:[PID.dist,PID.lx],src:lis.getAttribute('data-drag')==='src'};}
 else if(dg){var r=dg.getBoundingClientRect(),d={rect:r,l:+dg.getAttribute('data-l'),t:+dg.getAttribute('data-t'),pw:+dg.getAttribute('data-pw'),ph:+dg.getAttribute('data-ph'),ymax:+dg.getAttribute('data-ymax'),w:+dg.getAttribute('data-w'),bars:dg.getAttribute('data-bars')==='1'};
  var sx=(e.clientX-r.left)*d.w/r.width,sy=(e.clientY-r.top)*d.w/r.width;d.polar=dg.getAttribute('data-polar')==='1';d.horiz=dg.getAttribute('data-horiz')==='1';
  if(d.polar){d.cx=+dg.getAttribute('data-cx');d.cy=+dg.getAttribute('data-cy');d.r0=+dg.getAttribute('data-r0');d.r1=+dg.getAttribute('data-r1');var dd=Math.hypot(sx-d.cx,sy-d.cy);if(dd<d.r0-24||dd>d.r1+40)return;var ang=Math.atan2(sy-d.cy,sx-d.cx)*180/Math.PI;d.i=((Math.round((ang+90)/45)%8)+8)%8;}
  else if(d.horiz){d.rh=+dg.getAttribute('data-rh');if(sy<d.t||sy>d.t+d.ph+d.rh)return;d.i=clamp(Math.round((sy-d.t)/d.rh)-1,0,7);}
  else{if(sx<d.l||sx>d.l+d.pw)return;d.i=d.bars?clamp(Math.floor((sx-d.l)/(d.pw/8)),0,7):clamp(Math.round((sx-d.l)/(d.pw/7)),0,7);}
  d.type='decay';d.ids=[bandId(st,d.i)];drag=d;st.lastBand=d.i;applyDecay(e);}
 else return;
 gesture(drag.ids,true);
 try{live.setPointerCapture(e.pointerId);}catch(_){}e.preventDefault();});
function applyDecay(e){var d=drag,sc=d.w/d.rect.width,sx=(e.clientX-d.rect.left)*sc,sy=(e.clientY-d.rect.top)*sc,v;if(d.polar)v=(Math.hypot(sx-d.cx,sy-d.cy)-d.r0)/(d.r1-d.r0)*d.ymax;else if(d.horiz)v=(sx-d.l)/d.pw*d.ymax;else v=(1-(sy-d.t)/d.ph)*d.ymax;v=clamp(v,0.1,d.ymax);curBands(st)[d.i]=Math.round(v*100)/100;st.hint='decay';st.note=null;schedule();}
live.addEventListener('pointermove',function(e){if(rigMove(e)||lookMove(e))return;if(!drag)return;
 if(drag.type==='knob'){if(knTap&&Math.abs(e.clientX-knTap.x)+Math.abs(e.clientY-knTap.y)>3)knTap=null;/* a drag is not the first click of a double click */var k=live.firstElementChild.getBoundingClientRect().width/W,dn=drag.h?(e.clientX-drag.x0)/k/Math.max(drag.w,60):(drag.y0-e.clientY)/k/220;if(e.shiftKey)dn/=10;setParam(st,drag.k,from01(drag.k,drag.n0+dn));schedule();}
 else if(drag.type==='decay')applyDecay(e);
 else if(drag.type==='eq')applyEq(e);
 else if(drag.type==='lis'){var r=drag.rect,kk=drag.w/r.width,px=(e.clientX-r.left)*kk,py=(e.clientY-r.top)*kk;
  if(drag.src){if(drag.mode==='plan')st.sx=clamp(Math.round((px-drag.ox)/(drag.rw*drag.sc)*1000)/10,6,94);st.hint='sx';st.note=null;schedule();return;}
  if(drag.mode==='plan'){st.lx=clamp(Math.round((px-drag.ox)/(drag.rw*drag.sc)*1000)/10,6,94);st.dist=Math.round(distFromM(st,(py-drag.oy)/drag.sc));}else st.dist=Math.round(distFromM(st,(px-drag.ox)/drag.sc));
  st.hint='dist';st.note=null;schedule();}});
function endDrag(){endWheel();lookUp();if(drag){var ids=drag.ids;drag=null;schedule();gesture(ids,false);}}
/* A drag tells the host its controls are held until it ends, however it ends: let go,
   cancelled, the pointer taken (a host dialog, a second touch) or the window left. */
live.addEventListener('pointerup',function(e){rigUp(e);endDrag();});live.addEventListener('pointercancel',function(){rigUp();endDrag();});live.addEventListener('lostpointercapture',function(){rigUp();endDrag();});
window.addEventListener('blur',endDrag);document.addEventListener('visibilitychange',function(){if(document.hidden)endDrag();});
/* A control clicked or dragged does not keep the keyboard. In a host, Space, Home, Delete and
   the arrows are the host's own (play, return to zero, delete), and a control holding the
   keyboard would take them and change the sound instead. Once the click has done its work,
   the keyboard goes back to the page, or to an open window itself, which takes no keys but
   Tab and Escape; a text field keeps it. Tab still reaches every control from the keyboard.
   A value field or a drop-down that was clicked (clickedIn) gives it back too, once a value has been
   entered or chosen there, so that Space plays again; one reached with Tab keeps it. */
var pointing=false,clickedIn=null;
/* Where a key takes the keyboard, a ring shows it. For a control that this page moved it to, WebKit goes by the last
   click or Tab it handled itself, and after a click would show nothing: it is told when the last thing used was a key. */
var byKey=false;
document.addEventListener('keydown',function(){byKey=true;},true);
document.addEventListener('pointerdown',function(){byKey=false;},true);
function ringed(){return byKey?{preventScroll:true,focusVisible:true}:{preventScroll:true};}
/* On Linux a drop-down's open list takes the mouse, and the page never hears the button let go. The
   web view then thinks it is still down and leaves pointerdown out of the next press, so a knob
   dragged straight after would stay where it is. That press gets the one it lacks from here. */
var listTook=false,pressTold=false;
document.addEventListener('pointerdown',function(e){pressTold=true;listTook=e.target.matches('select');},true);
['pointerup','pointercancel'].forEach(function(n){document.addEventListener(n,function(){pressTold=listTook=false;},true);});
document.addEventListener('mousedown',function(e){var told=pressTold;pressTold=false;if(told||!listTook||e.button!==0)return;
 var p=new PointerEvent('pointerdown',{bubbles:true,cancelable:true,composed:true,view:window,pointerId:1,pointerType:'mouse',isPrimary:true,button:0,buttons:1,detail:e.detail,
  clientX:e.clientX,clientY:e.clientY,screenX:e.screenX,screenY:e.screenY,ctrlKey:e.ctrlKey,shiftKey:e.shiftKey,altKey:e.altKey,metaKey:e.metaKey});
 var used=!e.target.dispatchEvent(p);pressTold=false;if(used){e.preventDefault();e.stopPropagation();}},true);
function letGo(){var a=document.activeElement,dl=topDialog();clickedIn=null;if(dl){if(a!==dl)dl.focus(ringed());}else if(a&&a!==document.body&&live.contains(a))a.blur();}
/* A drop-down's list is still open when a quick click ends, and would close if it lost the keyboard
   then. On a Mac the click ends for the page only once the list has closed. */
function pointed(){if(!pointing)return;pointing=false;var a=document.activeElement;if(!a||a===document.body||!live.contains(a)||a.matches(MAC?'input,textarea':'input,textarea,select'))return;letGo();}
/* The control the keyboard was last on: with nothing focused, Tab goes on from there. Chromium does that by
   itself; WebKit starts again from the top once a control has let go. A press starts from where it lands. */
var leftAt=null;
live.addEventListener('focusout',function(e){leftAt=e.target;});
document.addEventListener('pointerdown',function(e){leftAt=null;pointing=true;clickedIn=e.target.closest?e.target.closest('input,select'):null;},true);
document.addEventListener('keydown',function(e){if(e.key==='Tab'){clickedIn=null;if(opener)opener.mouse=false;}},true);
document.addEventListener('pointerup',function(){setTimeout(pointed,0);},true);
document.addEventListener('pointercancel',function(){setTimeout(pointed,0);},true);
/* A value that is clicked is selected whole (focusin), so that what is typed replaces it. WebKit
   then puts the caret where the mouse lets go, and typing would go into the middle of the old
   value: so the click that brought the keyboard (justIn) selects it again and ends there. Text
   the mouse was dragged over stays as it was chosen. */
var justIn=null;
document.addEventListener('mousedown',function(){justIn=null;},true);
document.addEventListener('mouseup',function(e){var f=justIn;justIn=null;if(!f||f!==document.activeElement)return;
 var a=f.selectionStart,b=f.selectionEnd;if(a===b||(a===0&&b===f.value.length)){f.select();e.preventDefault();}},true);
/* ---- The mouse wheel and trackpad. Over a knob, a slider, a decay point or a value field,
   scrolling changes it: up or right raises it, Shift gives fine steps, and each notch of a
   wheel moves it at least one step. Over a wet EQ bell it sets the Q. The host is told the
   control is held from the first turn until the wheel has been still for 400 ms, so automation
   being written takes the move as one gesture. A field in a list that scrolls takes the wheel
   only while it has the keyboard, so the list still scrolls. Ctrl and Cmd are left to the web view. ---- */
var wheel=null;
function endWheel(){if(!wheel)return;var w=wheel;wheel=null;clearTimeout(w.timer);gesture(w.ids,false);}
function scrolls(n){for(;n&&n!==live;n=n.parentElement){if(n.scrollHeight>n.clientHeight+1&&/(auto|scroll)/.test(getComputedStyle(n).overflowY))return true;}return false;}
function inScroller(el){return scrolls(el.parentElement);}
/* what the wheel would change under element t: a parameter key, a band, or a wet EQ band's Q */
function wheelTarget(t){if(!t||!t.closest)return null;var n=t.closest('[data-eqn],[data-node],[data-knob],input[data-type]');if(!n||!live.contains(n))return null;
 if(n.closest('[inert]'))return null;
 if(n.hasAttribute('data-eqn')){var qi=+n.getAttribute('data-eqn');return {id:'q'+qi,eq:qi,ids:[PID[eqKey(qi,'q')]],none:!eqBell(st,qi)};}
 if(n.hasAttribute('data-node')){var bi=+n.getAttribute('data-node');return {id:'b'+bi,band:bi,ids:[bandId(st,bi)]};}
 if(n.matches('input')){if(n.disabled||n.readOnly||(document.activeElement===n&&n.value!==n.defaultValue))return null;if(inScroller(n)&&document.activeElement!==n)return null;
  var ty=n.getAttribute('data-type');if(ty==='band'){var fi=+n.getAttribute('data-i');return {id:'b'+fi,band:fi,ids:[bandId(st,fi)]};}return knobTarget(ty);}
 return knobTarget(n.getAttribute('data-knob'));}
function knobTarget(k){k=vk(st,k);var p=P[k];if(!p||p.max-p.min<=p.st||/^eq\d+[so]$/.test(k)||(k!=='decay'&&!PID[k]))return null;
 return {id:'k'+k,k:k,ids:k==='decay'?(st.link?BAND_ID.slice():BAND_ID.concat(RBAND_ID)):[PID[k]]};}
/* how far a wheel event turns, in hundredths of a notch: a wheel notch is about 100, a
   trackpad sends many small turns. Up or right is positive, whichever way the system scrolls. */
function wheelTurn(e){var sc=e.deltaMode===1?40:e.deltaMode===2?800:1,dx=e.deltaX*sc,dy=e.deltaY*sc;
 // Shift turns a wheel sideways in most browsers; it is still the same wheel turning
 if(e.shiftKey&&!dy){dy=dx;dx=0;}
 var d=Math.abs(dx)>Math.abs(dy)?dx:-dy;
 // natural scrolling (macOS) reverses the deltas; WebKit says so, and a wheel or fingers moving up or right still raise it
 if(e.webkitDirectionInvertedFromDevice)d=-d;
 return d;}
['gesturestart','gesturechange','gestureend'].forEach(function(n){live.addEventListener(n,lookPinch);});
live.addEventListener('wheel',function(e){if(lookWheel(e)||deskWheel(e))return;if(e.ctrlKey||e.metaKey)return;var tg=wheelTarget(e.target);if(!tg)return;e.preventDefault();if(drag||tg.none)return;
 var d=wheelTurn(e);if(!d)return;var fine=e.shiftKey,notch=e.deltaMode!==0||Math.abs(d)>=40;
 if(wheel&&wheel.id!==tg.id)endWheel();
 if(!wheel){wheel={id:tg.id,ids:tg.ids,n:null};gesture(tg.ids,true);}
 clearTimeout(wheel.timer);wheel.timer=setTimeout(endWheel,400);
 if(tg.eq!=null){var qi=tg.eq;eqSet(qi,'q',st[eqKey(qi,'q')]*Math.pow(fine?1.015:1.06,d/100));st.note=null;schedule();return;}
 if(tg.band!=null){var cb=curBands(st),i=tg.band,b0=cb[i];if(wheel.n==null)wheel.n=b0;wheel.n=clamp(wheel.n+d/100*(fine?0.01:0.1),0.1,20);var nb=Math.round(wheel.n*100)/100;
  if(notch&&nb===b0)nb=clamp(b0+(d>0?0.01:-0.01),0.1,20);cb[i]=nb;st.lastBand=i;st.hint='decay';st.note=null;schedule();return;}
 var k=tg.k,p=P[k],v0=getV(st,k);if(wheel.n==null)wheel.n=to01(k,v0);wheel.n=clamp(wheel.n+d/100*(fine?0.002:0.02),0,1);
 var nv=from01(k,wheel.n);
 // a notch always moves a step, even where fine steps are smaller than the control's own
 if(notch&&(d>0?nv<=v0:nv>=v0)){nv=clamp(v0+(d>0?p.st:-p.st),p.min,p.max);wheel.n=to01(k,nv);}
 setParam(st,k,nv);schedule();},{passive:false});

/* Keys are heard on the whole document, so an open window still hears Tab and Escape when the
   keyboard is on the window itself. A key the page has no use for (and any with Ctrl, Alt or
   Cmd held) is left alone here, not prevented: it is the host's (see hostKey below). */
var VALUE_FIELD='input[data-type],input[data-spk],input[data-rig],input[data-tempo]';
document.addEventListener('keydown',function(e){var t=e.target,keys={ArrowUp:1,ArrowRight:1,ArrowDown:-1,ArrowLeft:-1,PageUp:10,PageDown:-10};
 if(e.key==='Tab'&&!e.ctrlKey&&!e.altKey&&!e.metaKey){var dw=topDialog();
  if(!dw){var all=leftAt&&live.contains(leftAt)&&document.activeElement===document.body?tabStops(live):[],on=all[all.indexOf(leftAt)+(e.shiftKey?-1:1)];if(on&&all.indexOf(leftAt)>=0){e.preventDefault();on.focus({focusVisible:true});}return;}
  var ts=tabStops(dw),ae=document.activeElement,ti=ts.indexOf(ae);
  if(!ts.length){e.preventDefault();dw.focus(ringed());return;}
  // on something of the window's that isn't a control, such as a list a web view lets the keyboard scroll, the next one is the one after it
  if(ti<0&&ae!==dw&&dw.contains(ae)&&ts.some(function(x){return ae.compareDocumentPosition(x)&(e.shiftKey?2:4);}))return;
  // from the window itself, or past either end, round to the other end
  if(ti<0||(e.shiftKey?ti===0:ti===ts.length-1)){e.preventDefault();ts[e.shiftKey?ts.length-1:0].focus(ringed());}return;}
 // Escape in a field that has been edited puts back the value it had; a second Escape goes on to close
 if(e.key==='Escape'&&t.matches&&t.matches(VALUE_FIELD+',input[data-scn],input[data-prs]')&&(t.value!==t.defaultValue||(t===clickedIn&&!dialogOpen()))){t.value=t.defaultValue;if(t===clickedIn)letGo();else t.select();e.preventDefault();return;}
 if(e.key==='Escape'&&st.tag){tagEsc=tagKey();hideTag();e.preventDefault();return;}
 if(e.key==='Escape'&&st.posOpen&&!dialogOpen()){var inMenu=t.closest&&t.closest('.pc');st.posOpen=false;e.preventDefault();renderLive();var pb=live.querySelector('.pc-b');if(pb&&inMenu)pb.focus(ringed());return;}
 if(e.key==='Escape'&&st.noteOpen&&!dialogOpen()){st.noteOpen=null;e.preventDefault();renderLive();return;}
 if(st.tour!=null&&!e.ctrlKey&&!e.metaKey&&!e.altKey&&(e.key==='ArrowRight'||e.key==='ArrowLeft')&&!(t.matches&&t.matches('input,textarea'))){if(e.key==='ArrowRight')tourNext();else tourBack();e.preventDefault();renderLive();sync();syncUi();return;}
 if(e.key==='?'&&!e.ctrlKey&&!e.metaKey&&!e.altKey&&!dialogOpen()&&!(t.matches&&t.matches('input,textarea'))){openTour(false);e.preventDefault();renderLive();return;}
 if(e.key==='Escape'&&dialogOpen()){if(st.tour!=null)closeTour();else if(st.audio)st.audio=false;else if(st.look)lookClose();else if(st.skins||st.browse){st.skins=false;st.browse=false;}else if(st.wf)st.wf=false;else if(st.mics)st.mics=false;else if(st.thru)st.thru=false;else if(st.eq)st.eq=false;else if(st.prs)st.prs=false;else if(st.irs)st.irs=false;else if(st.scn)st.scn=false;else if(st.spk)st.spk=false;else if(st.credits)st.credits=false;else if(st.news)st.news=false;else if(st.rep)st.rep=false;else if(st.lic)st.lic=false;else if(st.desc)st.desc=false;else st.capture=false;e.preventDefault();renderLive();sync();return;}
 // Undo and Redo, but in a text field, which has its own; with nothing to undo the key is left for the host
 if((e.ctrlKey||e.metaKey)&&!e.altKey&&!(t.matches&&t.matches('input,textarea'))){var zk=e.key.toLowerCase(),hs=zk==='z'?(e.shiftKey?'redo':'undo'):zk==='y'&&!e.shiftKey&&!MAC?'redo':'';
  if(hs&&st[hs]&&JUCE){JUCE.emitEvent(hs,{});e.preventDefault();return;}}
 if(deskKey(e))return;
 if((e.ctrlKey||e.metaKey)&&!e.altKey&&!e.shiftKey&&(e.key==='d'||e.key==='D')&&st.browse&&t.closest&&t.closest('.brw')){e.preventDefault();var fr=browseResults(st).rows,fc=fr[clamp(st.brwCur||0,0,Math.max(0,fr.length-1))];if(fc&&!e.repeat){starSpace(fc.i);renderLive();brwReveal();}return;}
 if((e.ctrlKey||e.metaKey)&&!e.altKey&&!e.shiftKey&&e.key==='Enter'&&st.browse&&t.id==='brw-q'){e.preventDefault();var hr=browseResults(st).rows,hc=hr[clamp(st.brwCur||0,0,Math.max(0,hr.length-1))];if(hc&&!hc.sp.missing&&!e.repeat){brwPlay(hc.i);renderLive();sync();syncUi();}return;}
 if((e.ctrlKey||e.metaKey)&&!e.altKey&&!e.shiftKey&&(e.key==='d'||e.key==='D')&&st.irs&&t.matches&&t.matches('.irr')){e.preventDefault();if(e.repeat)return;var fl=Array.prototype.slice.call(live.querySelectorAll('.irr')),fi=fl.indexOf(t);irsStar(t.getAttribute('data-v'));renderLive();
  /* unstarred out of the Favourites, the next one takes the keyboard */
  var fn=live.querySelectorAll('.irr'),fx=fn[Math.min(fi,fn.length-1)]||live.querySelector('#irs-q');if(fx)fx.focus({focusVisible:true});return;}
 if((e.ctrlKey||e.metaKey)&&!e.altKey&&!e.shiftKey&&e.key==='Enter'&&st.irs&&t.matches&&t.matches('.irr')){e.preventDefault();if(!e.repeat){irsPlay(t.getAttribute('data-v'));renderLive();sync();syncUi();}return;}
 if(e.ctrlKey||e.metaKey||e.altKey||!t.matches)return;
 if(lookKey(e)||thruKey(e))return;
 // after a click the keyboard is on the window itself: typing in one with a list searches it
 if(e.key&&e.key.length===1&&e.key!==' '&&t===topDialog()){var sf=t.querySelector('#brw-q,#irs-q,#prs-q');if(sf){sf.focus(ringed());sf.selectionStart=sf.selectionEnd=sf.value.length;clickedIn=sf;}return;}
 if(e.key==='Enter'&&t===clickedIn&&t.matches(VALUE_FIELD)){e.preventDefault();t.blur();letGo();return;}
 if(rigKey(e))return;
 var pm=t.closest('.pc-menu');if(pm&&(e.key==='ArrowDown'||e.key==='ArrowUp'||e.key==='Home'||e.key==='End')){var pit=Array.prototype.slice.call(pm.querySelectorAll('.pc-i')),pc=pit.indexOf(t),pn=e.key==='Home'?0:e.key==='End'?pit.length-1:clamp(pc+(e.key==='ArrowDown'?1:-1),0,pit.length-1);if(pit[pn])pit[pn].focus(ringed());e.preventDefault();return;}
 if(st.irs&&(e.key==='ArrowDown'||e.key==='ArrowUp')&&(t.id==='irs-q'||t.matches('.irr'))){var ir=Array.prototype.slice.call(live.querySelectorAll('.irr')),ii=ir.indexOf(t)+(e.key==='ArrowDown'?1:-1),to=ii<0?live.querySelector('#irs-q'):ir[Math.min(ii,ir.length-1)];if(to&&!(t.id==='irs-q'&&e.key==='ArrowUp'))to.focus({focusVisible:true});e.preventDefault();return;}
 var bw=st.browse&&t.closest&&t.closest('.brw');
 if(bw){var R=browseResults(st),n=R.rows.length,bc=clamp(st.brwCur||0,0,Math.max(0,n-1)),mv={ArrowDown:1,ArrowUp:-1,PageDown:8,PageUp:-8}[e.key];
  if(mv){if(n){st.brwCur=clamp(bc+mv,0,n-1);renderLive();brwReveal();}e.preventDefault();return;}
  if(e.key==='Enter'&&t.id==='brw-q'){e.preventDefault();if(!n)return;var br=R.rows[bc];
   if(e.shiftKey){st.brwSim=br.i;st.brwCur=0;renderLive();brwReveal();}
   else{var bm=opener&&opener.mouse;st.browse=false;changeSpace(br.i);renderLive();sync();syncUi();var ob=live.querySelector('[data-act="browse"]');if(ob&&!bm)ob.focus(ringed());}return;}}
 if(e.key==='Enter'&&t.id==='lic-key'){e.preventDefault();licActivate();renderLive();return;}
 if(e.key==='Enter'&&t.id==='desc-q'){e.preventDefault();clearTimeout(descT);st.descWords=t.value;descApply();renderLive();return;}
 if(e.key==='Enter'&&t.matches('input[data-in="prsName"]')){e.preventDefault();st.prsName=t.value;presetSave();renderLive();return;}
 if(e.key==='Enter'&&t.matches('input[data-scn],input[data-prs]')){e.preventDefault();t.blur();if(t===clickedIn)letGo();return;}
 if(t.matches('.sk')&&(e.key==='Enter'||e.key===' ')){e.preventDefault();t.click();return;}
 // a captured position marked on a drawing is an SVG button: Enter and Space press it
 if(t.matches('svg [data-act]')&&(e.key==='Enter'||e.key===' ')){e.preventDefault();t.dispatchEvent(new MouseEvent('click',{bubbles:true,cancelable:true}));return;}
 if(t.matches('[data-knob]')){var k=vk(st,t.getAttribute('data-knob')),p=P[k];if(st.tag&&(keys[e.key]||e.key==='Home'||e.key==='End'))st.tagVal=true;if(e.key==='Home')setParam(st,k,p.min);else if(e.key==='End')setParam(st,k,p.max);else if(keys[e.key]){
   // a step only ever moves the way it was pressed, even from a value rounding takes back
   var v0=getV(st,k),nv=from01(k,to01(k,v0)+keys[e.key]*(e.shiftKey?0.002:0.02));if(keys[e.key]>0?nv>v0:nv<v0)setParam(st,k,nv);}else return;e.preventDefault();schedule();}
 else if(t.matches('[data-eqn]')){var qi=+t.getAttribute('data-eqn'),fine=e.shiftKey,ek=e.key;st.eqCur=qi;
  if(ek==='ArrowLeft'||ek==='ArrowRight')eqSet(qi,'f',st[eqKey(qi,'f')]*Math.pow(2,(ek==='ArrowRight'?1:-1)/(fine?48:12)));
  else if(ek==='ArrowUp'||ek==='ArrowDown')eqSet(qi,'g',st[eqKey(qi,'g')]+(ek==='ArrowUp'?1:-1)*(fine?0.1:0.5));
  else if((ek==='PageUp'||ek==='PageDown')&&eqBell(st,qi))eqSet(qi,'q',st[eqKey(qi,'q')]*Math.pow(fine?1.015:1.12,ek==='PageUp'?1:-1));
  else if(ek==='Backspace')eqSet(qi,'g',0);
  else if(ek==='s'||ek==='S'){eqSolo(qi);e.preventDefault();schedule();return;}
  // Delete removes the band; the keyboard moves to the next one on the graph
  else if(ek==='Delete'){var was=eqShown(st),wi=was.indexOf(qi),nb=was[wi+1]!=null?was[wi+1]:was[wi-1];eqRemove(qi);st.hint=null;e.preventDefault();renderLive();sync();var nd=nb!=null?live.querySelector('[data-fid="eqn-'+nb+'"]'):null;if(nd)nd.focus(ringed());else{var ab=live.querySelector('[data-act="eqadd"]');if(ab)ab.focus(ringed());}return;}
  else if(ek==='Home'||ek==='End'){var sh=eqShown(st),nx=ek==='End'?sh[sh.length-1]:sh[0];st.eqCur=nx;renderLive();var nn=live.querySelector('[data-fid="eqn-'+nx+'"]');if(nn)nn.focus(ringed());e.preventDefault();return;}
  else return;st.note=null;e.preventDefault();schedule();}
 else if(t.matches('[data-node]')){var i=+t.getAttribute('data-node');if(e.key==='ArrowLeft'||e.key==='ArrowRight'){var ni=clamp(i+(e.key==='ArrowRight'?1:-1),0,7);st.lastBand=ni;e.preventDefault();renderLive();var n2=live.querySelector('[data-fid="nd-'+ni+'"]');if(n2)n2.focus(ringed());return;}
  var dk={ArrowUp:0.1,ArrowDown:-0.1,PageUp:1,PageDown:-1}[e.key];if(dk||e.key==='Home'||e.key==='End'){var cb=curBands(st);cb[i]=e.key==='Home'?0.1:e.key==='End'?20:clamp(Math.round((cb[i]+(e.shiftKey&&Math.abs(dk)<1?dk/10:dk))*100)/100,0.1,20);st.lastBand=i;st.hint='decay';st.note=null;e.preventDefault();schedule();}}
 else if(t.matches('[data-drag="src"]')){if(e.key==='ArrowLeft'||e.key==='ArrowRight')st.sx=clamp(st.sx+(e.key==='ArrowRight'?3:-3),6,94);else if(e.key==='Home'||e.key==='End')st.sx=e.key==='Home'?6:94;else return;st.hint='sx';st.note=null;e.preventDefault();schedule();}
 else if(t.matches('[data-drag]')){if(e.key==='ArrowUp'||e.key==='ArrowDown')st.dist=clamp(st.dist+(e.key==='ArrowDown'?2:-2),0,100);else if(e.key==='ArrowLeft'||e.key==='ArrowRight')st.lx=clamp(st.lx+(e.key==='ArrowRight'?3:-3),6,94);else if(e.key==='Home'||e.key==='End')st.dist=e.key==='Home'?0:100;else return;st.hint='dist';st.note=null;e.preventDefault();schedule();}});
/* ---- The host's own keys. Space plays, Home returns to zero, and so on, with Drenched's window
   in front as well. A Mac's web view hands every key the page hasn't used back to the host itself.
   On Windows and Linux it drops them, so each goes to the plugin instead, which gives it to the
   host's window (HostKeys.cpp). The page keeps what belongs to it: anything typed in a field, Tab, Enter
   and Space on a control they press, the keys that scroll a list the keyboard is in, and copying
   selected text. Delete and Backspace alone go no further either: pressed with a mic or a band of
   the EQ in mind, they would delete something in the host. A key passed on going down is passed on
   coming up, or when the window loses the keyboard with it held. ---- */
var HOST_KEY=/^(Key[A-Z]|Digit\d|F([1-9]|1\d|2[0-4])|Arrow(Up|Down|Left|Right)|Page(Up|Down)|Home|End|Insert|Delete|Backspace|Enter|Escape|Space|Numpad(\d|Enter|Add|Subtract|Multiply|Divide|Decimal)|Minus|Equal|Bracket(Left|Right)|Semicolon|Quote|Backquote|Backslash|IntlBackslash|Comma|Period|Slash)$/;
var hostHeld={};
function hostKey(code,num,down,repeat,e){JUCE.emitEvent('hostKey',{code:code,keyCode:num,down:down,repeat:repeat,shift:!!e.shiftKey,ctrl:!!e.ctrlKey,alt:!!e.altKey,meta:!!e.metaKey});}
function pageKeeps(e){var t=document.activeElement||document.body,k=e.key,held=e.ctrlKey||e.altKey||e.metaKey;
 if(!HOST_KEY.test(e.code)||e.isComposing||e.keyCode===229||(e.getModifierState&&e.getModifierState('AltGraph')))return true;
 if(t.matches('input,textarea,select'))return true;
 if((k==='Enter'||k===' ')&&!held&&t.closest('button,a[href],[data-act],[role="option"]'))return true;
 if(!held&&(k===' '||/^(Arrow|Page|Home$|End$)/.test(k))&&scrolls(t))return true;
 if((e.ctrlKey||e.metaKey)&&(e.code==='KeyC'||e.code==='Insert')&&String(window.getSelection()))return true;
 return e.altKey&&!e.ctrlKey&&(e.code==='F4'||e.code==='Space');/* closing the window and its menu are the system's */}
window.addEventListener('keydown',function(e){if(!JUCE||e.defaultPrevented)return;var a=document.activeElement||document.body;
 if((e.key==='Delete'||e.key==='Backspace')&&!e.ctrlKey&&!e.altKey&&!e.metaKey){if(!a.matches('input,textarea'))e.preventDefault();return;}
 // the standalone app has no host to give a key to: its space bar plays the test sound, as a DAW's plays the song
 var space=st.app&&e.key===' '&&!e.ctrlKey&&!e.altKey&&!e.metaKey&&!e.shiftKey;
 if(MAC&&!space)return;
 // a drop-down that was clicked, and closed again without a choice, still has the keyboard
 if(a===clickedIn&&a.matches('select'))letGo();
 if(pageKeeps(e))return;
 e.preventDefault();if(st.app){if(space&&!e.repeat&&!capBusy()){listenToggle();renderLive();}return;}
 hostKey(e.code,e.keyCode,true,e.repeat||e.code in hostHeld,e);hostHeld[e.code]=e.keyCode;});
window.addEventListener('keyup',function(e){if(!(e.code in hostHeld))return;var n=hostHeld[e.code];delete hostHeld[e.code];hostKey(e.code,n,false,false,e);});
window.addEventListener('blur',function(){var was=hostHeld;hostHeld={};for(var c in was)hostKey(c,was[c],false,false,{});});
/* The numbers in what someone typed, however they write them: "1,5" or "1.5", ".5", a minus
   or dash for negative and, where a value can reach thousands, "12,000" or "12 000". */
function typedNumbers(raw,thousands){var t=raw.replace(/[\u2212\u2013]/g,'-');
 if(thousands)t=t.replace(/(\d)[, \u00a0\u202f](?=\d{3}(?!\d))/g,'$1');
 if(!/\d\.\d/.test(t))t=t.replace(/(\d),(?=\d)/g,'$1.');
 return (t.match(/-?(\d+(\.\d*)?|\.\d+)/g)||[]).map(parseFloat);}
/* What typed value v is multiplied by for the unit it was typed in, if not the field's own.
   The high cut shows kHz, so a bare number too small to be Hz, but not too big to be kHz, is kHz. */
function typedScale(ty,raw,v){if(/^(pre|gate|attack|dDel|duckRet|echoT|spkDelay)$/.test(ty))return /\d\s*s(ec(ond)?s?)?\b/i.test(raw)&&!/ms|millisec/i.test(raw)?1000:1;
 if(ty==='decay'||ty==='band')return /ms|millisec/i.test(raw)?0.001:1;
 if(/^(hicut|locut|xover|mono|eq\d+f)$/.test(ty))return /k/i.test(raw)?1000:ty==='hicut'&&v<P.hicut.min&&v*1000<=P.hicut.max&&!/hz/i.test(raw)?1000:1;return 1;}
function onChange(e){var t=e.target;
 if(rigChange(t)||deskChange(t))return;
 if(t.matches('select[data-snd]')){soundPick(t.value);renderLive();return;}
 if(t.matches('input[data-spk]')){var si=+t.getAttribute('data-spk'),lv=t.getAttribute('data-f')==='l',sr=t.value,sn=typedNumbers(sr),cur=speakerOf(st,si).slice();
  if(lv)cur[0]=/off/i.test(sr)?SPK_LEVEL.min:sn.length?clamp(Math.round(sn[0]*10)/10,SPK_LEVEL.min,SPK_LEVEL.max):cur[0];else if(sn.length)cur[1]=clamp(Math.round(sn[0]*typedScale('spkDelay',sr,sn[0])*10)/10,SPK_DELAY.min,SPK_DELAY.max);
  setSpeaker(si,cur);renderLive();syncUi();return;}
 if(t.matches('input[data-scn]')){var rn=+t.getAttribute('data-scn'),nv=t.value.trim();if(nv)sceneAct('rename',rn,nv.slice(0,64));renderLive();return;}
 if(t.matches('input[data-prs]')){presetRename(t.getAttribute('data-prs'),t.value);renderLive();return;}
 if(!t.matches('input[data-type]'))return;var ty=t.getAttribute('data-type'),raw=t.value,nums=typedNumbers(raw,!!P[ty]&&P[ty].max>=1000);
 if((ty==='lx'||ty==='sx')&&/cent/i.test(raw)){setParam(st,ty,50);st.note=null;renderLive();sync();return;}
 // synced, the pre-delay takes a note ("1/8 dotted", "1/4T"), or milliseconds as the note nearest them
 if(ty==='pre'&&preSynced(st)){var tn=typedNote(raw);if(tn<0&&nums.length)tn=preNearestNote(nums[nums.length-1]*typedScale('pre',raw,nums[nums.length-1]),st.bpm);if(tn>=0){st.preNote=tn;st.hint='preNote';}st.note=null;renderLive();sync();return;}
 // so does the gate, and Off is off
 if(ty==='gate'&&gateSynced(st)){var gn=typedNote(raw);if(gn<1&&nums.length)gn=preNearestNote(nums[nums.length-1]*typedScale('gate',raw,nums[nums.length-1]),st.bpm);if(/off/i.test(raw)){st.gateNote=0;st.gate=0;st.hint='gate';}else if(gn>=1){st.gateNote=gn;st.hint='gateNote';}st.note=null;renderLive();sync();return;}
 // and the time between echoes, which has no off
 if(ty==='echoT'&&echoSynced(st)){var en=typedNote(raw);if(en<1&&nums.length)en=preNearestNote(nums[nums.length-1]*typedScale('echoT',raw,nums[nums.length-1]),st.bpm);if(en>=1){st.echoNote=en;st.hint='echoNote';}st.note=null;renderLive();sync();return;}
 if(!nums.length){if(/off/i.test(raw)&&P[ty]&&(P[ty].min===0||ty==='dLvl'))setParam(st,ty,P[ty].min);st.note=null;renderLive();sync();return;}var v=nums[nums.length-1];v*=typedScale(ty,raw,v);
 if(ty==='band'){var i=+t.getAttribute('data-i');curBands(st)[i]=clamp(v,0.1,20);st.lastBand=i;st.hint='decay';}
 else if(ty==='dist'){st.dist=Math.round(distFromM(st,v));st.hint='dist';}
 else if((ty==='lx'||ty==='sx')&&/left|right/i.test(raw)){setParam(st,ty,50+(/left/i.test(raw)?-v:v)/2);}
 // a group moved "2 left", "3 nearer" or turned "30 left": the word gives the side
 else if(/^g\d[xt]$/.test(ty)&&/left|right/i.test(raw))setParam(st,ty,/left/i.test(raw)?-Math.abs(v):Math.abs(v));
 else if(/^g\dy$/.test(ty)&&/near|forw|front|back/i.test(raw))setParam(st,ty,/back/i.test(raw)?Math.abs(v):-Math.abs(v));
 else setParam(st,ty,v);
 st.note=null;renderLive();sync();}
/* the field being committed takes its new, formatted value when the page is redrawn */
live.addEventListener('change',function(e){committed=e.target;try{onChange(e);}finally{committed=null;}if(e.target===clickedIn&&e.target.matches('select'))letGo();});
live.addEventListener('input',function(e){var k=e.target.getAttribute&&e.target.getAttribute('data-in');if(st.tag&&e.target.matches('input.ro')){st.tagVal=true;renderLive();}if(k==='licKey'||k==='licCode'||k==='repText'||k==='repMail'||k==='prsName')st[k]=e.target.value;
 if(k==='descWords'){st.descWords=e.target.value;clearTimeout(descT);descT=setTimeout(descPreview,250);var go=live.querySelector('[data-act="describego"]');if(go)go.disabled=!e.target.value.trim()||!!st.descBusy;}
 if(e.target.id==='brw-q'){var ss=e.target.selectionStart;st.brwQ=e.target.value;st.brwCur=0;renderLive();var q=live.querySelector('#brw-q');if(q&&q!==e.target){q.focus(ringed());q.selectionStart=q.selectionEnd=ss;}brwReveal();}
 if(e.target.id==='prs-q'){st.prsQ=e.target.value;st.prsAsk='';var pl=live.querySelector('.prs .scl');if(pl)pl.scrollTop=0;renderLive();}
 if(e.target.id==='irs-q'){var is=e.target.selectionStart;st.irsQ=e.target.value;var il=live.querySelector('.irs .scl');if(il)il.scrollTop=0;renderLive();var iq=live.querySelector('#irs-q');if(iq&&iq!==e.target){iq.focus(ringed());iq.selectionStart=iq.selectionEnd=is;}irsAsk();}});
/* ---- the hint line: the control under the pointer, or the one with the keyboard. A note left
   by an action shows first; moving on to another control once it has been read puts it away. ---- */
var peekHov=null,peekFoc=null;
function peekOf(el){return el&&el.closest&&live.contains(el)?controlOf(el):null;}
function controlOf(el){if(el.closest('.tip'))return st.tag?st.tag.p:null;
 var n=el.closest('[data-node],[data-knob],input[data-type],[data-drag],[data-eqn],[data-act],[data-help],svg[data-decay]');if(!n||n.closest('[role="dialog"]'))return null;
 if(n.hasAttribute('data-help'))return {act:n.getAttribute('data-help')};/* no button, but it has a sentence as they do */
 if(n.hasAttribute('data-node'))return {k:'decay',band:+n.getAttribute('data-node')};
 if(n.hasAttribute('data-knob'))return {k:n.getAttribute('data-knob')};
 if(n.hasAttribute('data-type')){var ty=n.getAttribute('data-type');return ty==='band'?{k:'decay',band:+n.getAttribute('data-i')}:P[ty]?{k:ty}:null;}
 if(n.hasAttribute('data-drag'))return {k:n.getAttribute('data-drag')==='src'?'sx':'dist'};
 if(n.hasAttribute('data-eqn'))return {eq:+n.getAttribute('data-eqn')};
 if(n.matches('svg[data-decay]'))return {k:'decay',band:st.lastBand};
 var a=n.getAttribute('data-act');if(a==='note')return null;return a==='lock'||a==='toggle'?{act:a,k:n.getAttribute('data-k')}:{act:a,v:n.getAttribute('data-v')};}
function setPeek(){var p=peekHov||peekFoc;if(JSON.stringify(p)===JSON.stringify(st.peek||null))return;st.peek=p;
 if(p&&st.note&&!st.noteOpen&&Date.now()-noteAt>1500)st.note=null;tagPlan();renderLive();}
live.addEventListener('pointerover',function(e){if(drag)return;peekSrc=e.target;peekVis=true;peekHov=peekOf(e.target);setPeek();});
live.addEventListener('pointerleave',function(){peekHov=null;peekVis=false;setPeek();});
live.addEventListener('focusin',function(e){if(e.target.matches('input.ro')){e.target.select();justIn=e.target;}peekSrc=e.target;peekVis=!!peekHov||e.target.matches(':focus-visible');peekFoc=peekOf(e.target);setPeek();});
live.addEventListener('focusout',function(e){var to=e.relatedTarget;if(!to||!live.contains(to)){peekFoc=null;setPeek();}
 if(st.posOpen&&to&&!to.closest('.pc')){st.posOpen=false;renderLive();}});
// the window lost the keyboard: WebKit tells the field that has it in the page nothing but a blur of its own
window.addEventListener('blur',function(){peekFoc=null;setPeek();});
/* ---- the help tag: the catalogue's sentence beside the control the pointer rests on or the
   keyboard has, after 0.7 s (0.1 s while moving on from one tag to the next), the same words the
   strip shows. It never covers its control: above it, else below. Drawn as part of the screen
   (tagHTML, placed by tagFit after the morph), so it scales with the page and redraws with the
   value while the control is adjusted; then it shrinks to the name and value. Escape hides it
   and nothing else; Help tags in the Spaces window turns them off (prefs, kept per computer).
   Each tag carries two quiet buttons, Hide this tip (that control's tag, kept per computer in
   st.tipsHidden) and Hide all tips (Help tags off). A control whose tag is hidden shows only a
   small Show tip marker in its place, and the Spaces window brings back every hidden one. ---- */
var peekSrc=null,peekVis=false,tagT=0,tagWarm=0,tagEsc=null,tagEl=null;
function tagKey(){return peekVis&&!drag&&st.helpTags!==false?helpKey(st.peek):null;}
function tagPlan(){clearTimeout(tagT);var key=tagKey();if(tagEsc&&tagEsc!==key)tagEsc=null;
 if(!key||tagEsc===key){if(st.tag)tagT=setTimeout(hideTag,150);return;}
 if(st.tag&&st.tag.key===key)return;
 var el=peekSrc&&peekSrc.closest?peekSrc.closest('[data-knob],input[data-type],[data-act],[data-help]'):null;if(!el)return;
 var d=(st.tag||Date.now()-tagWarm<1500)?100:700;
 tagT=setTimeout(function(){if(tagKey()!==key)return;tagEl=tagAnchor(el);st.tag={key:key,p:st.peek,hid:tipHidden(key)};st.tagVal=false;tagWarm=Date.now();renderLive();},d);}
/* the whole control, not the part of it under the pointer: a numeric control's knob and its value share one tag */
function tagAnchor(el){var k=el.getAttribute('data-knob')||el.getAttribute('data-type'),top=el.closest('.nc')||el;if(k)for(var q=top.parentElement;q&&q!==live;q=q.parentElement)if(q.getAttribute&&q.getAttribute('data-knob')===k)top=q;return top;}
function hideTag(){clearTimeout(tagT);if(!st.tag)return;st.tag=null;tagEl=null;tagWarm=Date.now();renderLive();}
function tipHidden(key){return (st.tipsHidden||[]).indexOf(key)>=0;}
function tipsSave(){if(JUCE)JUCE.emitEvent('prefs',{hiddenTips:(st.tipsHidden||[]).slice()});}
/* the buttons are for the pointer (the tag is aria-hidden); the keyboard has Escape, and Help tags in the Spaces window */
function tagHTML(){var h=helpFor(viewState(),st.tag.p);if(!h)return '';var v=st.tagVal||drag||wheel;
 if(st.tag.hid)return v?'':'<div class="tip hid" aria-hidden="true"><button data-act="tagshow" tabindex="-1" title="Show the help tag for this control again">Show tip</button></div>';
 return '<div class="tip'+(v?' val':'')+'" aria-hidden="true"><div class="t1"><span class="tn">'+esc(h.n)+'</span>'+(h.val?'<span class="tv">'+esc(h.val)+'</span>':'')+'</div><div class="t2">'+esc(h.tip)+'</div>'+
  '<div class="t3"><button data-act="taghide" data-v="one" tabindex="-1" title="Stop showing this tag; the strip still explains the control">Hide this tip</button><button data-act="taghide" data-v="all" tabindex="-1" title="Turn help tags off; Help tags in the Spaces window turns them back on">Hide all tips</button></div></div>';}
function tagFit(){var d=live.querySelector('.tip');if(!d)return;var sc=live.firstElementChild,el=tagEl&&live.contains(tagEl)?tagEl:null;
 var sr=sc.getBoundingClientRect(),k=sr.width/W||1,r=el?el.getBoundingClientRect():null;
 if(!r||r.width<=0||r.height<=0){d.style.display='none';return;}
 d.style.display='';
 var x=(r.left-sr.left)/k,y=(r.top-sr.top)/k,w=r.width/k,h=r.height/k,tw=d.offsetWidth,th=d.offsetHeight,gap=10,pad=8;
 var up=y-th-gap>=pad,left=clamp(x+w/2-tw/2,pad,W-tw-pad),top=up?y-th-gap:Math.min(y+h+gap,H-th-pad);
 d.style.left=left.toFixed(1)+'px';d.style.top=top.toFixed(1)+'px';d.style.setProperty('--ax',clamp(x+w/2-left,12,tw-12).toFixed(1)+'px');
 d.classList.toggle('up',up);d.classList.toggle('dn',!up);}
/* every control's aria-describedby points at its sentence, tags on or off (the sentences are in
   #help-desc, outside the page that is redrawn) */
function describeControls(sc){var els=sc.querySelectorAll('[data-knob][role="slider"],input[data-type],button[data-act],[data-act][role],[data-help]');
 for(var i=0;i<els.length;i++){var el=els[i];if(el.closest('[role="dialog"]'))continue;var key=helpKey(controlOf(el));if(key)el.setAttribute('aria-describedby','hd-'+key.replace(':','-'));}}
function describeAll(){var box=document.getElementById('help-desc');if(!box)return;box.innerHTML=Object.keys(HELP).map(function(k){var h=HELP[k];return '<span id="hd-'+k.replace(':','-')+'">'+esc(h.tip||(h.v?Object.keys(h.v).map(function(v){return h.v[v];}).join(' '):''))+'</span>';}).join('');}
describeAll();
live.addEventListener('click',function(e){var b=e.target.closest('[data-act]');
 if(!b){var was=st.posOpen;st.posOpen=false;if(st.browse&&!st.look&&!e.target.closest('.brw .cbox')){st.browse=false;renderLive();}else if(was)renderLive();return;}
 var a=b.getAttribute('data-act'),v=b.getAttribute('data-v'),wasOpen=dialogOpen(),from=refOf(b),before=twSnap();if(a!=='browse'&&a!=='pick'&&a!=='helptags'&&a!=='tipsshow'&&a.indexOf('brw')!==0&&a.indexOf('look')!==0)st.browse=false;if(a!=='posmenu')st.posOpen=false;clearTimeout(tagT);var was=st.tag;st.tag=null;
 // What's new opens the window an entry is about, in its own place
 if(a==='newsgo'){st.news=false;a=v;v=null;}
 if(rigAct(a,v)||lookAct(a,v)||thruAct(a,v)||deskAct(a,v)){}else switch(a){
  case 'mode':st.mode=v;st.note=v==='stage'?'<b>Stage view</b> for post: large numerals, channel meters and locks, on the same tokens.':'<b>Studio view</b>: the space and its decay lead.';st.hint=null;break;
  case 'slot':if(v!==st.slot){st.slots[st.slot]=snap(st);var nx=st.slots[v]||snap(st);Object.keys(nx).forEach(function(k){st[k]=Array.isArray(nx[k])?nx[k].slice():nx[k];});st.slot=v;st.abWas=null;st.hint=null;st.note='<b>Snapshot '+v+'.</b> Changes now go to '+v+'. Switch back to compare; Presets can copy '+v+' over '+(v==='A'?'B':'A')+'.';
   // switching back undoes it, so it is no step of its own for Undo
   if(JUCE)JUCE.emitEvent('historyPause',{on:true});sync();syncUi();if(JUCE)JUCE.emitEvent('historyPause',{on:false});}break;
  case 'undo':case 'redo':if(st[a]&&JUCE)JUCE.emitEvent(a,{});break;
  case 'freeze':st.freeze=!st.freeze;st.hint=null;st.note=null;break;
  case 'bypass':st.bypass=!st.bypass;st.hint=null;st.note=st.bypass?'<b>Bypassed.</b> Only the dry sound plays, in time.':'<b>Reverb back on.</b>';break;
  case 'toggle':var tk=b.getAttribute('data-k');st[tk]=st[tk]>=0.5?0:1;st.hint=tk;st.note=null;
   // sync turned on from milliseconds starts on the note nearest them at this tempo
   if(tk==='preSync'&&st.preSync>=0.5&&preNoteIdx(st)<1)st.preNote=preNearestNote(st.pre,st.bpm);break;
  case 'note':st.noteOpen=st.noteOpen===v?null:v;break;
  case 'brwlvl':st.lvl=st.lvl>0?0:1;st.hint='lvl';st.note=null;break;
  // on, it starts on the note nearest the gate there was, or a quarter note when it was off
  case 'decaybeats':{var db=decayBeats(st);if(!db){st.hint=null;st.note=forApp('<b>No tempo from the host yet.</b> Play the song, or type the decay you want.','<b>No tempo is set.</b> Set one at the bottom of the window, or type the decay you want.');break;}
   setDecayBeats(st,db);st.hint=null;st.note='<b>The tail rings for '+db+(db===1?' beat':' beats')+'</b> at '+bpmText(st.bpm)+'. Click again for the next length.';break;}
  case 'gatesync':st.gateNote=gateSynced(st)?0:st.gate>0?preNearestNote(st.gate,st.bpm):12;st.hint=gateSynced(st)?'gateNote':'gate';st.note=null;break;
  case 'echosync':st.echoNote=echoSynced(st)?0:preNearestNote(st.echoT,st.bpm);st.hint=echoSynced(st)?'echoNote':'echoT';st.note=null;break;
  case 'ducksc':st.duckSc=st.duckSc>0?0:1;st.hint='duckSc';st.note=null;break;
  case 'shimint':st.shimInt=(shimIdx(st)+1)%SHIM_INTS.length;st.hint='shimInt';st.note=null;break;
  case 'adv':st.adv=!st.adv;st.hint=null;st.note=st.adv?'<b>All parameters</b> opens in place, so the space and graph stay in view.':null;break;
  case 'match':st.hint=null;if(JUCE){JUCE.emitEvent('match',{});st.note='<b>Match a room.</b> Choose a recording made in the room you want to match: a voice, a band or a drum kit, with pauses where the sound stops and the room rings on.';}else st.note='<b>Match a room</b> listens to a recording made in a room and sets the decay to match it.';break;
  /* unlinking first gives the right the curve it already plays, so nothing changes at that moment */
  case 'dlink':st.hint=null;if(st.link){st.rbands=st.bands.slice();sync();st.link=false;st.side='L';st.note='<b>Unlinked.</b> The left and right now decay at their own curves. Choose a side and drag its points; the other side shows faintly.';}
   else{st.link=true;st.side='L';st.note='<b>Linked.</b> Both sides decay at the left curve again.';}break;
  case 'dside':st.side=v==='R'?'R':'L';st.hint=null;st.note='<b>'+sideName(st)+' side.</b> The graph, its points and the values now edit the '+sideName(st).toLowerCase()+' decay; the '+(st.side==='R'?'left':'right')+' shows faintly.';break;
  case 'lock':var lk=b.getAttribute('data-k');st.locks[lk]=!st.locks[lk];st.hint=null;st.note=(st.locks[lk]?'<b>Locked.</b> ':'<b>Unlocked.</b> ')+P[lk].l+(st.locks[lk]?' now holds when you change space.':' follows each space again.');break;
  case 'wetonly':st.wetOnly=!st.wetOnly;st.hint=null;st.note=st.wetOnly?'<b>Reverb only.</b> The dry sound is muted while you listen here. It is never saved, and a bounce plays your mix.':null;break;
  case 'advgroup':st.advGroup=v;live.querySelectorAll('.adv').forEach(function(e){e.scrollTop=0;});break;
  case 'view':st.view=v;break;
  case 'browse':if(st.browse)st.browse=false;else openBrowser();break;
  case 'brwsort':st.brwSort=brwSortNext(st.brwSort,v);brwTop();break;
  case 'brwkind':st.brwKind=v;brwTop();break;
  case 'brwword':st.brwWords=brwWordNext(st.brwWords,v);brwTop();break;
  case 'brwsim':st.brwSim=v==='off'?null:+v;st.brwCur=0;break;
  case 'brwmorph':var mx=SPACES[+v];if(mx&&canMorphTo(st,+v)){var was=morphOf(st)===+v;st.morphId=was?'':mx.id;st.note=was?'<b>No morph space.</b> Morph plays the chosen space alone.':'<b>Morphs to '+esc(mx.name)+'.</b> Turn up Morph in All parameters to move there.';}break;
  case 'brwfav':starSpace(+v);break;
  case 'brwget':if(JUCE)JUCE.emitEvent('spaceGet',{id:v});break;
  case 'brwclear':st.brwQ='';st.brwKind='all';st.brwWords=[];st.brwCur=0;break;
  case 'findir':st.browse=false;st.hint=null;if(JUCE){JUCE.emitEvent('loadIr',{keep:true});st.note='Choose the file this session used. Your decay and other settings stay as they are.';}else st.note='<b>Find</b> opens a file chooser in the plugin.';break;
  case 'loadir':st.browse=false;st.irs=false;st.hint=null;if(JUCE){JUCE.emitEvent('loadIr',{});st.note='Choose a WAV, AIFF, FLAC or SOFA impulse response: mono, stereo, true stereo, surround up to 9.1.6, or B-format. If it is split by channel, such as Hall L and Hall R, select all its files.';}else st.note='<b>Load your own IR</b> opens a file chooser in the plugin.';break;
  case 'news':if(st.news)st.news=false;else openNews();st.browse=false;st.hint=null;break;
  case 'credits':st.credits=!st.credits;st.browse=false;st.hint=null;break;
  case 'loadclear':st.loadOver=0;st.loadNear=0;st.loadLog=[];st.note='The CPU warning is cleared. Nothing was changed for you.';break;
  case 'report':st.rep=!st.rep;st.browse=false;st.hint=null;if(st.rep){st.report.message='';st.report.state='idle';if(JUCE)JUCE.emitEvent('reportOpen',{});}break;
  case 'repshow':st.repShow=!st.repShow;break;
  case 'repsend':repSend();break;
  case 'repcopy':if(JUCE){JUCE.emitEvent('copyReport',{description:st.repText,crash:!!st.report.crash});st.report=Object.assign({},st.report,{state:'idle',message:'Copied. Paste it into an email to whoever sent you Drenched.'});}else st.report=Object.assign({},st.report,{state:'failed',message:'Copying works inside the plugin.'});break;
  case 'repdismiss':if(JUCE)JUCE.emitEvent('reportDismissCrash',{});st.report=Object.assign({},st.report,{crash:false,crashText:''});st.rep=false;break;
  case 'speakers':st.spk=!st.spk;st.browse=false;st.hint=null;break;
  case 'spkreset':st.speakers=[];st.spkSolo=[];break;
  case 'spkmute':var mi=+b.getAttribute('data-i'),mv=speakerOf(st,mi).slice();mv[2]=!mv[2];setSpeaker(mi,mv);break;
  case 'spksolo':var oi=+b.getAttribute('data-i');st.spkSolo=st.spkSolo.indexOf(oi)>=0?st.spkSolo.filter(function(k){return k!==oi;}):st.spkSolo.concat(oi);break;
  case 'scenes':st.scn=!st.scn;st.browse=false;st.hint=null;break;
  case 'irs':st.irs=!st.irs;st.browse=false;st.hint=null;st.irsQ='';st.irsMsg='';st.irsBad=false;if(st.irs&&JUCE)JUCE.emitEvent('irsOpen',{});break;
  case 'irsload':irsLoad(v);break;
  case 'irsplay':irsPlay(v);break;
  case 'irsfav':irsStar(v);break;
  case 'irsfavs':st.irsFav=!st.irsFav;break;
  case 'irssort':st.irsSort=!st.irsSort;irsTop();break;
  case 'irssave':if(st.irsSaving)break;st.irsBad=false;if(JUCE){st.irsSaving=true;st.irsMsg='Saving\u2026';JUCE.emitEvent('irsSave',{trueStereo:v==='true'});}else st.irsMsg='Files are saved inside the plugin.';break;
  case 'irspic':irsPic({choose:true});break;
  case 'irspicoff':irsPic({remove:true});break;
  case 'irsfolder':st.irsMsg='';st.irsBad=false;if(JUCE)JUCE.emitEvent('irsFolder',{});else st.irsMsg='The folder chooser opens inside the plugin.';break;
  case 'presets':st.prs=!st.prs;st.prsQ='';st.browse=false;st.hint=null;st.prsMsg='';st.prsBad=false;st.prsAsk='';if(st.prs&&JUCE)JUCE.emitEvent('presetsOpen',{});break;
  case 'prssave':presetSave();break;
  case 'prsload':presetAct('Load',v);break;
  case 'prsready':presetAct('Ready',v);break;
  case 'prsstart':case 'prsstartready':presetStart(v,a==='prsstartready');break;
  case 'abcopy':var ao=abOther();st.abWas=st.slots[ao];st.slots[ao]=snap(st);st.prsAsk='';st.prsBad=false;st.prsMsg='Snapshot '+ao+' is now the same as '+st.slot+'.';break;
  case 'abback':if(st.abWas){st.slots[abOther()]=st.abWas;st.abWas=null;st.prsAsk='';st.prsBad=false;st.prsMsg='Snapshot '+abOther()+' is as it was.';}break;
  case 'prsback':presetAct('Back','');break;
  case 'prstab':st.prsTab=v;st.prsAsk='';break;
  case 'prsupdate':case 'prsdelete':if(st.prsAsk!==a+':'+v){st.prsAsk=a+':'+v;break;}presetAct(a==='prsupdate'?'Update':'Delete',v);break;
  case 'prsfolder':if(JUCE)JUCE.emitEvent('presetsFolder',{});else{st.prsMsg='The folder opens inside the plugin.';st.prsBad=false;}break;
  case 'eq':st.eq=!st.eq;st.eqMsg='';st.eqWait=null;st.browse=false;st.hint=null;break;
  case 'graph':st.graph=v==='eq'?'eq':'decay';st.hint=null;st.note=v==='eq'?'<b>Wet EQ on the display.</b> Drag a point for frequency and gain, double-click an empty spot to add a band, choose a point for its shape, Solo and Remove.':null;break;
  case 'eqadd':st.eqMsg='';eqAdd();st.hint=null;break;
  case 'eqshape':eqSet(+b.getAttribute('data-i'),'s',+v);st.hint=null;st.note=null;break;
  case 'eqsolo':eqSolo(+b.getAttribute('data-i'));break;
  case 'eqremove':eqRemove(+b.getAttribute('data-i'));st.hint=null;break;
  case 'wf':st.wf=!st.wf;st.browse=false;st.hint=null;break;
  case 'wfview':st.wfView=v;break;
  case 'wfout':st.wf=false;st.hint=null;JUCE.emitEvent('displayWindow',{view:wfView()[0]});break;
  case 'eqreset':st.eqMsg='';eqReset();break;
  case 'eqtame':eqTame();break;
  case 'scstore':sceneAct('store',0,'');st.hint=null;st.note='<b>Stored.</b> '+forApp('Automate Scene to recall it on the cut.','Recall brings it back.');break;
  case 'scupdate':sceneAct('store',+v,'');st.hint=null;st.note='<b>'+esc((sceneOf(+v)||{}).name||'Scene '+v)+'</b> now holds the current settings.';break;
  case 'screcall':sceneAct('recall',+v,'');break;
  case 'scdelete':sceneAct('delete',+v,'');st.hint=null;st.note='<b>Scene '+v+' deleted.</b> The others keep their numbers'+forApp(', so their automation still works.','.');break;
  case 'capture':st.capture=!st.capture;st.hint=null;if(st.capture&&!capBusy()&&st.capStatus.stage!=='failed'){if(st.capStatus.unseen)st.capStatus.unseen=false;else st.capStatus=capStage('idle','');}break;
  case 'describe':st.desc=!st.desc;st.hint=null;if(st.desc){if(!st.descWords.trim()&&DESCRIBED>=0)st.descWords=SPACES[DESCRIBED].words;descSent=null;descPreview();}break;
  case 'describego':descApply();break;
  case 'photo':st.hint=null;if(JUCE){JUCE.emitEvent('describePhoto',{});st.note='Choose a JPEG, PNG or GIF picture of the room. It is read on this computer.';}else st.note='<b>Photograph</b> opens a file chooser in the plugin.';break;
  case 'capopt':var ck=b.getAttribute('data-k'),cw=ck==='where'||ck==='method';if(CAP_OPTS[ck]&&!capBusy()){if(cw&&st.cap[ck]!==v)st.capStatus=capStage('idle','');st.cap[ck]=cw?v:+v;}break;
  case 'capstart':capStart();break;
  case 'capsave':if(JUCE)JUCE.emitEvent('saveSweep',{speakers:st.cap.speakers,sweepSeconds:st.cap.sweep,tailSeconds:st.cap.tail});else capFail('The sweep is saved from inside the plugin.');break;
  case 'capload':if(JUCE)JUCE.emitEvent('useRecording',{method:st.cap.method});else capFail('Recordings are loaded inside the plugin.');break;
  case 'capstop':if(dropRec)dropStop();else if(capInput==='waits'){capInputDone();st.capStatus=capStage('idle','');}else if(JUCE)JUCE.emitEvent('cancelCapture',{});break;
  case 'licence':st.lic=!st.lic;st.hint=null;if(st.lic){st.licence.message='';if(JUCE)JUCE.emitEvent('licenceOpen',{});}break;
  case 'licgo':licActivate();break;
  case 'liccode':if(JUCE)JUCE.emitEvent('licenceCode',{code:st.licCode});break;
  case 'licoff':if(JUCE)JUCE.emitEvent('licenceDeactivate',{});break;
  case 'licoffline':st.licOff=!st.licOff;break;
  case 'licpage':if(JUCE)JUCE.emitEvent('licencePage',{});break;
  case 'liccopy':if(JUCE)JUCE.emitEvent('copyText',{text:st.licence.machine});st.licence.message='Computer code copied.';st.licence.error=false;break;
  case 'licpaste':if(JUCE)JUCE.emitEvent('pasteText',{target:v});break;
  case 'pick':st.browse=false;changeSpace(+v);break;
  /* another captured position of the same room: the engine lets the old one ring out while
     the new one takes the sound; standing still does nothing */
  case 'posmenu':st.posOpen=!st.posOpen;break;
  case 'pos':if(+v!==st.sp){var ps=SPACES[+v],held=changeSpace(+v);if(ps&&ps.position)st.note='<b>'+esc(ps.position)+(ps.atM!=null?', '+f1(ps.atM)+' m from the stage':'')+'.</b> '+esc(ps.mics)+(ps.mics?', ':'')+esc(ps.name)+'. '+(held.length?'Locked and held: '+held.join(', ')+'.':'The old position rings out while this one takes the sound.');}break;
  case 'prev':changeSpace((st.sp+SPACES.length-1)%SPACES.length);break;
  case 'next':changeSpace((st.sp+1)%SPACES.length);break;
  case 'listen':listenToggle();break;
  case 'brwplay':brwPlay(+v);brwAt(+v);break;
  case 'skins':st.skins=!st.skins;break;
  case 'tips':openTour(false);break;
  case 'taghide':if(!was)break;if(v==='all'){st.helpTags=false;st.hint=null;if(JUCE)JUCE.emitEvent('prefs',{helpTags:false});st.note='<b>Help tags off.</b> To bring them back, open the Spaces window and click Help tags.';}
   else{if(!tipHidden(was.key))(st.tipsHidden=st.tipsHidden||[]).push(was.key);tipsSave();st.note='<b>Tip hidden.</b> Rest on the control and click Show tip to bring it back, or bring back every hidden tip from the Spaces window.';}
   tagEsc=was.key;tagWarm=Date.now();break;
  case 'tagshow':if(!was)break;st.tipsHidden=(st.tipsHidden||[]).filter(function(k){return k!==was.key;});tipsSave();st.tag={key:was.key,p:was.p,hid:false};st.tagVal=false;tagWarm=Date.now();break;
  case 'tipsshow':var nh=(st.tipsHidden||[]).length;st.tipsHidden=[];tipsSave();st.helpTags=true;if(JUCE)JUCE.emitEvent('prefs',{helpTags:true});st.note=nh?'<b>'+nh+(nh===1?' hidden tip is':' hidden tips are')+' back.</b> Help tags are on.':'<b>Help tags on.</b>';break;
  case 'helptags':st.helpTags=st.helpTags===false;st.hint=null;if(JUCE)JUCE.emitEvent('prefs',{helpTags:st.helpTags});st.note=st.helpTags?'<b>Help tags on.</b> Rest on a control, or give it the keyboard, to read what it does beside it.':'<b>Help tags off.</b> The strip still describes the control under the pointer.';break;
  case 'tournext':tourNext();break;
  case 'tourback':tourBack();break;
  case 'tourskip':closeTour();break;
  case 'skin':if(SKINS.some(function(x){return x.id===v;})){st.skin=v;st.note='<b>'+esc(skinOf(v).name)+'.</b> Click the Drenched name to change the look again.';st.hint=null;}st.skins=false;break;
 }
 // the control that opened a window gets the keyboard back when it closes (see drawLive)
 var closed=wasOpen&&!dialogOpen();if(!wasOpen&&dialogOpen()){opener=from;if(opener)opener.mouse=e.detail>0;}
 twStart(before);renderLive();sync();syncUi();
 if(closed)return;
 if(a==='browse'&&st.browse){brwFocus();brwReveal();}
 else if(a==='brwsim'||a==='brwclear'||a==='brwmorph'){brwFocus();brwReveal();}
 else if(a==='brwfav'||a==='brwplay')brwFocus();
 else if(a==='irsfavs'||a==='irssort')irsAsk();
 else if(a==='irs'&&st.irs){var iq0=live.querySelector('#irs-q');if(iq0)iq0.focus(ringed());}
 else if(a==='skins'&&st.skins){var sk=live.querySelector('.skins .sk[aria-current="true"]');if(sk)sk.focus(ringed());}
 else if(a==='capture'&&st.capture){var cf=live.querySelector('.cap .cgo');if(cf)cf.focus(ringed());}
 else if(a==='describe'&&st.desc){var df=live.querySelector('#desc-q:not([disabled])');if(df)df.focus(ringed());}
 else if(a==='speakers'&&st.spk){var sf=live.querySelector('.spkd input');if(sf)sf.focus(ringed());}
 else if(a==='eq'&&st.eq){var ef=live.querySelector('.eqd [data-eqn="'+(st.eqCur!=null?st.eqCur:eqShown(st)[0])+'"]')||live.querySelector('.eqd [data-act="eqadd"]');if(ef)ef.focus(ringed());}
 else if(a==='eqadd'){var na=live.querySelector('[data-fid="eqn-'+st.eqCur+'"]');if(na)na.focus(ringed());}
 else if(a==='eqremove'){var ra=live.querySelector('[data-act="eqadd"]')||live.querySelector('[data-eqn]');if(ra)ra.focus(ringed());}
 else if(a==='eqshape'||a==='eqsolo'){var sa=live.querySelector('[data-act="'+a+'"][data-i="'+b.getAttribute('data-i')+'"]'+(v!=null?'[data-v="'+v+'"]':''));if(sa)sa.focus(ringed());}
 else if((a==='mics'||a==='pos')&&st.mics){var mf=(st.micSel&&live.querySelector('[data-fid="mic-'+st.micSel+'"]'))||live.querySelector('.rmd [data-act="micadd"]');if(mf)mf.focus(ringed());}
 else if(a==='micpick'){var mp=live.querySelector('[data-fid="mic-'+v+'"]');if(mp)mp.focus(ringed());}
 else if(a==='micadd'&&st.micSel){var ma=live.querySelector('[data-fid="mic-'+st.micSel+'"]');if(ma)ma.focus(ringed());}
 else if(a==='thru'&&st.thru){var tf=live.querySelector('.thd .th[tabindex="0"]');if(tf)tf.focus(ringed());}
 else if(a==='audio'&&st.audio){var au=live.querySelector('.aud .cgo');if(au)au.focus(ringed());}
 else if(a==='wf'&&st.wf){var wfc=live.querySelector('.wfd .cx');if(wfc)wfc.focus(ringed());}
 else if(a==='look'&&v==null){var lk=st.look?live.querySelector('.lk-v'):st.browse?live.querySelector('#brw-q'):null;if(lk)lk.focus(ringed());}
 else if(a==='report'&&st.rep){var rf=live.querySelector('#rep-text');if(rf)rf.focus(ringed());}
 else if(a==='licence'&&st.lic){var lf=live.querySelector('#lic-key')||live.querySelector('.lic .cgo');if(lf)lf.focus(ringed());}
 else if(a==='posmenu'){var pi=st.posOpen?live.querySelector('.pc-menu [aria-checked="true"]')||live.querySelector('.pc-menu .pc-i'):live.querySelector('.pc-b');if(pi)pi.focus(ringed());}
 else if(a==='pos'){var pb=live.querySelector('.pc-b');if(pb)pb.focus(ringed());}
 else if(a==='capstart'||a==='capstop'){var cg=live.querySelector('.cap .cgo:not([disabled])')||live.querySelector('.cap .cx');if(cg)cg.focus(ringed());}
 else{var same=live.querySelector('[data-act="'+a+'"]'+(v!=null?'[data-v="'+CSS.escape(v)+'"]':'')+(a==='lock'||a==='toggle'||a==='capopt'?'[data-k="'+b.getAttribute('data-k')+'"]':''));if(same)same.focus(ringed());}});
/* the host may hand us a context menu on right click; the interface has none */
live.addEventListener('contextmenu',function(e){e.preventDefault();});

rigEnv.live=live;rigEnv.JUCE=JUCE;rigEnv.render=renderLive;rigEnv.sync=sync;rigEnv.syncUi=syncUi;rigEnv.schedule=schedule;rigEnv.typed=typedNumbers;rigEnv.play=brwPlay;rigEnv.still=reduced;rigEnv.turn=wheelTurn;
rigEnv.mac=MAC;rigEnv.capture=capFollow;rigEnv.closeTips=closeTour;rigEnv.note=function(html,bad){st.hint=null;st.note=html;if(bad)errNote=html;};
/* ---- start ---- */
/* Without the plugin (a browser preview) a few recorded spaces stand in for the library, as
   the plugin would pass them from library/library.json: the rooms captured from more than
   one place, so the positions can be seen, and one open-air and one underground space, so
   their drawings can be seen. The tunnel was captured in B-format, so it plays the mics at its
   spot (the plugin sets spatial for each room it has the B-format file of). */
var PREVIEW_CREDIT={credit:'Hyunkook Lee and Connor Millns, Applied Psychoacoustics Lab, University of Huddersfield: MAIR library (2017)',licence:'CC BY 4.0',source:'https://github.com/APL-Huddersfield/MAIR-Library-and-Renderer',kind:'hall',img:'hall',pic:'stpauls',place:'Concert hall, University of Huddersfield',mat:'Size estimated from the recording',date:'MAIR library, 2017',no:'Hall 01',W:13.6,D:19,H:7.5,pre:0,room:'stpauls'};
var PREVIEW_LIBRARY=[
 Object.assign({id:'stpauls-ortf',name:'St Paul\u2019s Hall, ORTF',rec:'ORTF pair, 3.9 m from the stage, true stereo',bands:[2.11,2.48,2.53,2.35,2.16,1.88,1.35,0.72],position:'Stage front',mics:'ORTF pair',atM:3.9},PREVIEW_CREDIT),
 Object.assign({id:'stpauls-spaced',name:'St Paul\u2019s Hall, Spaced omnis',rec:'Spaced omni pair, 3.9 m from the stage, true stereo',bands:[2.18,2.44,2.51,2.36,2.14,1.83,1.34,0.79],position:'Stage front',mics:'Spaced omnis',atM:3.9},PREVIEW_CREDIT),
 Object.assign({id:'stpauls-decca',name:'St Paul\u2019s Hall, Decca tree',rec:'Decca tree, 3.9 m from the stage, true stereo',bands:[2.43,2.43,2.44,2.31,2.16,1.84,1.34,0.72],position:'Stage front',mics:'Decca tree',atM:3.9},PREVIEW_CREDIT),
 Object.assign({id:'stpauls-back',name:'St Paul\u2019s Hall, Back of stage',rec:'Decca tree, sources at the back of the stage, true stereo',bands:[3.16,2.4,2.49,2.34,2.15,1.85,1.37,0.84],position:'Players at the back of the stage',mics:'Decca tree'},PREVIEW_CREDIT),
 Object.assign({id:'stpauls-hall',name:'St Paul\u2019s Hall, In the hall',rec:'Rear-facing cardioids, 7 m from the stage',bands:[2.45,2.47,2.5,2.39,2.09,1.81,1.34,0.77],position:'In the hall',mics:'Rear-facing cardioids',atM:7},PREVIEW_CREDIT),
 {id:'detmold-konzerthaus',name:'Detmold Konzerthaus, Front stalls',no:'Hall 04',rec:'Dummy head (binaural), front stalls, sources 4 m apart, true stereo',kind:'hall',img:'hall',pic:'detmold-konzerthaus',place:'Concert hall, about 600 seats, Detmold University of Music',mat:'Size estimated from the recording',date:'Detmold SRIR database, 2020',credit:'Sebastia Vicenc Amengual Gari, Banu Sahin, Dusty Eddy and Malte Kob, Detmold University of Music: Detmold SRIR database (2020)',licence:'CC BY 4.0',source:'https://zenodo.org/records/4116247',bands:[2.07,1.8,1.6,1.59,1.6,1.51,1.3,0.87],W:15.4,D:21.6,H:8.5,pre:0,room:'detmold-konzerthaus',position:'Front stalls',mics:'Dummy head'},
 {id:'detmold-konzerthaus-mid',name:'Detmold Konzerthaus, Mid hall',no:'Hall 04',rec:'Dummy head (binaural), middle of the hall, sources 8 m apart, true stereo',kind:'hall',img:'hall',pic:'detmold-konzerthaus',place:'Concert hall, about 600 seats, Detmold University of Music',mat:'Size estimated from the recording',date:'Detmold SRIR database, 2020',credit:'Sebastia Vicenc Amengual Gari, Banu Sahin, Dusty Eddy and Malte Kob, Detmold University of Music: Detmold SRIR database (2020)',licence:'CC BY 4.0',source:'https://zenodo.org/records/4116247',bands:[1.86,1.78,1.57,1.57,1.58,1.45,1.26,0.84],W:12.3,D:17.3,H:6.8,pre:0,room:'detmold-konzerthaus',position:'Middle of the hall',mics:'Dummy head'},
 {id:'wdr-large-ortf',name:'WDR Gro\u00dfer Sendesaal, ORTF',no:'Hall 07',rec:'ORTF pair of cardioids',kind:'hall',img:'hall',pic:'wdr-large',place:'Broadcast concert hall (Klaus-von-Bismarck-Saal), WDR, Cologne',mat:'Size estimated from the recording',date:'WDR studios compilation, 2012',credit:'P. Stade, B. Bernsch\u00fctz and M. R\u00fchl, TH K\u00f6ln: WDR broadcast studios impulse response compilation (2012)',licence:'CC BY 4.0',source:'https://zenodo.org/records/3930833',bands:[1.31,1.64,1.69,1.76,1.87,1.86,1.45,0.92],W:24.4,D:34.2,H:13.4,pre:0,room:'wdr-large',position:'Main microphones',mics:'ORTF pair'},
 {id:'wdr-large-ab',name:'WDR Gro\u00dfer Sendesaal, Spaced omnis',no:'Hall 07',rec:'Large AB pair of omnis',kind:'hall',img:'hall',pic:'wdr-large',place:'Broadcast concert hall (Klaus-von-Bismarck-Saal), WDR, Cologne',mat:'Size estimated from the recording',date:'WDR studios compilation, 2012',credit:'P. Stade, B. Bernsch\u00fctz and M. R\u00fchl, TH K\u00f6ln: WDR broadcast studios impulse response compilation (2012)',licence:'CC BY 4.0',source:'https://zenodo.org/records/3930833',bands:[1.39,1.61,1.7,1.78,1.86,1.84,1.46,1.0],W:19.1,D:26.7,H:10.5,pre:0,room:'wdr-large',position:'Main microphones',mics:'Spaced omnis'},
 {id:'edinburgh-tunnel',spatial:true,name:'Innocent Railway Tunnel, Edinburgh',no:'Space 06',rec:'B-format decoded to a supercardioid pair, mid tunnel, 10 m from the source',kind:'underground',img:'underground',pic:'innocent-tunnel',place:'Railway tunnel of 1831, 517 m long, now a footpath, Edinburgh',mat:'Size estimated from the recording',date:'OpenAIR library',credit:'Andrew Chadwick and Simon Shelley: OpenAIR library (www.openairlib.net)',licence:'CC BY 4.0',source:'https://www.openair.hosted.york.ac.uk/?page_id=525',bands:[2.4,1.77,1.48,1.52,1.44,1.16,0.87,0.56],W:13.8,D:19.3,H:7.6,pre:0},
 {id:'trollers-gill',name:'Troller\'s Gill',no:'Space 13',rec:'B-format decoded to a supercardioid pair, facing a four-loudspeaker array',kind:'outdoor',img:'outdoor',pic:'trollers-gill',place:'Narrow limestone gorge with steep cliffs, open air, Yorkshire Dales',mat:'Size estimated from the recording',date:'OpenAIR library',credit:'Andrew Chadwick and Simon Shelley: OpenAIR library (www.openairlib.net)',licence:'CC BY 4.0',source:'https://www.openair.hosted.york.ac.uk/?page_id=745',bands:[0.51,0.56,0.44,0.39,0.36,0.34,0.35,0.28],W:9.8,D:13.7,H:5.4,pre:0}
];
/* ---- files dropped on the window: an impulse response goes to the plugin in pieces, which
   keeps a copy and loads it. Nothing dropped may open in place of the interface. ---- */
var DROP_TYPES=/\.(wav|wave|amb|aif|aiff|flac|sofa)$/i,DROP_REC=/\.(wav|wave|amb|aif|aiff|flac|ogg|m4a|mp3|mp4|caf|aac|wma)$/i,DROP_PRESET=/\.drenchedpreset$/i,DROP_PHOTO=/\.(jpe?g|png|gif|webp|bmp)$/i,DROP_MAX=512*1024*1024,DROP_PIECE=3*1024*1024,dropping=null,dropDepth=0,dropVeil=document.getElementById('drop');
function hasFiles(e){if(ALONE)return false;var t=e.dataTransfer&&e.dataTransfer.types;return !!t&&Array.prototype.indexOf.call(t,'Files')>=0;}
function capWaits(){return st.capture&&st.cap.where==='away';} // for a recording to be dropped
function showDrop(on){if(!dropVeil)return;if(on)dropVeil.firstElementChild.textContent=capWaits()?'Drop the recording to turn it into a space':st.irs&&irsPlays()?'Drop a picture for the space that plays, or an impulse response to load it':'Drop an impulse response or a preset to load it';dropVeil.classList.toggle('on',on);}
document.addEventListener('dragenter',function(e){e.preventDefault();if(!hasFiles(e))return;dropDepth++;showDrop(true);});
document.addEventListener('dragover',function(e){e.preventDefault();if(e.dataTransfer)e.dataTransfer.dropEffect=hasFiles(e)?'copy':'none';});
document.addEventListener('dragleave',function(e){if(!hasFiles(e))return;if(--dropDepth<=0){dropDepth=0;showDrop(false);}});
document.addEventListener('drop',function(e){e.preventDefault();dropDepth=0;showDrop(false);var fs=e.dataTransfer&&e.dataTransfer.files;if(!ALONE&&fs&&fs.length)dropFiles(fs);});
/* Presets someone sent, kept in the presets folder; one alone is loaded. An impulse response
   dropped with it is played if the plugin answers that the preset's own is missing (onPresets),
   and until the plugin has read it (dropPair) that one isn't announced as missing. */
var dropWith=null,dropPair=false,dropSize=0,dropMany=false,dropPic=null; // dropPic: a photograph dropped with an impulse response, for it
function dropBytes(fs){return fs.reduce(function(all,f){return all+f.size;},0);}
function dropName(fs){return fs[0].name+(fs.length<2?'':' and '+(fs.length>2?fs.length-1+' more':fs[1].name));}
function dropPresets(ps,irs){var n=ps.length===1?ps[0].name:'These presets';dropWith=null;
 if(!JUCE){st.note='Dropping a preset adds it in the plugin.';schedule();return;}
 if(dropBytes(ps)>DROP_PIECE||ps.length>200){dropBad(n,ps.length===1?'is too large to be a preset.':'are too many at once. Drop fewer.');schedule();return;}
 Promise.all(ps.map(function(p){return p.text();})).then(function(ts){
   dropWith={irs:irs,many:ps.length>1};st.wf=st.mics=st.thru=st.eq=st.irs=st.scn=st.spk=st.credits=st.news=st.rep=st.desc=st.skins=st.audio=false;st.look=null;if(st.tour!=null)closeTour();st.prs=true;st.prsTab='own';st.prsQ='';st.prsMsg='';st.prsBad=false;st.prsAsk='';
   JUCE.emitEvent('presetAdd',{files:ps.map(function(p,i){return {name:p.name.replace(/\.[^.]+$/,''),text:ts[i]};})});schedule();},
  function(){dropBad(n,'couldn\u2019t be read.');schedule();});}
/* What is wrong with a dropped file, on the main display and in the Presets window, which may
   be open over it and asks for files to be dropped. more is the plugin's own words. */
function dropBad(n,why,more){more=more?' '+more:'';errNote=st.note='<b>'+esc(n)+'</b> '+why+esc(more);if(st.prs){st.prsMsg=n+' '+why.replace(/<[^>]*>/g,'')+more;st.prsBad=true;}}
function dropBusy(next){return (dropMany?'are':'is')+' still being read. Drop the '+next+' once '+(dropMany?'they have':'it has')+' loaded.';}
/* Several impulse responses dropped at once are taken for the files of one, split by channel:
   the plugin knows by their names, or says why they aren't. */
function dropFiles(fs){var photo=null,ps=[],irs=[];for(var k=0;k<fs.length;k++){if(DROP_PRESET.test(fs[k].name))ps.push(fs[k]);else if(DROP_TYPES.test(fs[k].name))irs.push(fs[k]);else if(!photo&&DROP_PHOTO.test(fs[k].name))photo=fs[k];}
 st.hint=null;st.browse=false;
 if(ps.length){dropPresets(ps,irs);return;}
 if(capWaits()){dropRecording(fs);return;}
 irs=st.prs&&lostAmong(irs)||irs;
 if(!irs.length&&photo){var u=st.irs?irsPlays():null;if(u){irsPhoto(photo,u.file);schedule();}else dropPhoto(photo);return;}
 if(!irs.length)dropBad(fs[0].name,'isn\u2019t an impulse response Drenched can load. Drop a WAV, AIFF, FLAC or SOFA file, a preset, or a photograph of a room.');
 else if(dropping)dropBad(dropping,dropBusy('next file'));
 else if(dropBytes(irs)>DROP_MAX)dropBad(dropName(irs),(irs.length>1?'are':'is')+' too large to drop. Use <b>Your own IRs</b> in Spaces instead.');
 else if(!JUCE)st.note='Dropping a file loads it in the plugin.';
 else{sendDropped(irs,!!(spOf(st)&&spOf(st).missing));dropPic=photo?{f:photo,drop:dropId}:null;}
 schedule();}
/* On the Capture window while it is set to a recorder or phone, a file is what that recorded,
   and several are what each of its inputs did, which the plugin tells by their names. */
function dropRecording(fs){if(capBusy())return;var f=[];for(var k=0;k<fs.length;k++)if(DROP_REC.test(fs[k].name))f.push(fs[k]);
 if(!f.length)capFail(fs[0].name+' isn\u2019t a recording Drenched can read. Use WAV, AIFF or FLAC.');
 else if(dropping)capFail(dropping+' '+dropBusy('recording'));
 else if(dropBytes(f)>DROP_MAX)capFail(dropName(f)+(f.length>1?' are':' is')+' too large to drop. Use Load the recording.');
 else if(!JUCE)capFail('Recordings are loaded inside the plugin.');
 else sendDropped(f,false,st.cap.method);
 schedule();}
/* A web view without createImageBitmap has it from a data: address, because a canvas may not
   give back what an image from any other one put there. */
function photoOf(f){return window.createImageBitmap?createImageBitmap(f):new Promise(function(ok,no){var r=new FileReader();r.onerror=no;r.onload=function(){var im=new Image();im.onload=function(){ok(im);};im.onerror=no;im.src=r.result;};r.readAsDataURL(f);});}
function drawnPhoto(im,w,h){var c=document.createElement('canvas');c.width=w;c.height=h;var g=c.getContext('2d');g.imageSmoothingEnabled=true;g.imageSmoothingQuality='high';g.drawImage(im,0,0,w,h);return c;}
/* A photograph is scaled here to the 224 by 224 the plugin's scene model looks at, so only
   150 KB crosses to the plugin, and nothing leaves the computer. */
function dropPhoto(f){var n=f.name.replace(/\.[^.]+$/,'');
 if(!JUCE){st.note='Dropping a photograph describes the room in the plugin.';schedule();return;}
 st.descBusy=n;st.note='<b>Looking at '+esc(n)+'</b> for the kind of room it shows.';schedule();
 photoOf(f).then(function(im){var d=drawnPhoto(im,224,224).getContext('2d').getImageData(0,0,224,224).data,rgb=new Uint8Array(224*224*3);for(var i=0,j=0;i<d.length;i+=4){rgb[j++]=d[i];rgb[j++]=d[i+1];rgb[j++]=d[i+2];}
   JUCE.emitEvent('describePhoto',{name:n,rgb:base64(rgb)});},
  function(){st.descBusy=null;errNote=st.note='<b>'+esc(f.name)+'</b> couldn\u2019t be read as a picture. Drenched reads JPEG, PNG and GIF.';schedule();});}
function onDropFailed(m){var rec=dropRec,n=m&&m.name||'The file';dropping=dropPic=null;dropId=0;dropRec=dropPair=false;st.hint=null;
 if(rec)capFail(m&&m.why?String(m.why):n+(m&&m.large?(dropMany?' are':' is')+' too large to drop here. Use Load the recording.':' didn\u2019t reach the plugin whole. Drop '+(dropMany?'them':'it')+' again.'));
 else if(m&&m.why)dropBad('Those files','aren\u2019t one impulse response.',String(m.why)); // which it names where it matters, and the reason has to fit on the line
 else dropBad(n,m&&m.large?(dropMany?'are':'is')+' too large to drop here. Use <b>Your own IRs</b> in Spaces instead.':'didn\u2019t reach the plugin whole. Drop '+(dropMany?'them':'it')+' again.');schedule();}
/* A dropped file has been read. The state that follows says so on the main display; this is
   for the Presets window, and for a file that something chosen since has left without a use. */
function onDropRead(m){if(!m||typeof m!=='object')return;var n=String(m.name||'The file'),late=' isn\u2019t playing, because something else was chosen while it was read. It is in Your own IRs in Spaces.',pic=dropPic&&dropPic.drop===+m.drop?dropPic.f:null;dropPair=false;if(pic){dropPic=null;if(!m.error&&m.plays&&m.id)irsPhoto(pic,String(m.id));}
 if(!m.error&&!m.plays){st.hint=null;st.note='<b>'+esc(n)+'</b>'+late;}
 if(st.prs){var lost=st.prsCur&&st.prsLost;st.prsBad=!!m.error;st.prsMsg=m.error?'That didn\u2019t load. '+m.error:!m.plays?n+late:
   n+' plays now'+(lost&&lost.bytes>0&&dropSize!==lost.bytes?', though it isn\u2019t the file the preset was saved with':'')+'.'+(lost?' Choose Update to keep it with the preset.':'');}
 schedule();}
function base64(bytes){var s='';for(var i=0;i<bytes.length;i+=0x8000)s+=String.fromCharCode.apply(null,bytes.subarray(i,i+0x8000));return btoa(s);}
/* A session whose file is missing keeps its settings when a file is dropped, as Find does. */
var dropId=0,dropRec=false; // the file being sent, and whether it is a recording for Capture a space: method says of what
function dropStop(){JUCE.emitEvent('dropIr',{stage:'cancel',id:dropId});dropping=null;dropId=0;dropRec=false;st.capStatus=capStage('idle','Stopped.');}
function sendDropped(fs,keep,method){var id=Date.now()%1e9,n=dropName(fs),all=dropBytes(fs),sent=0,k=0,at=0,start={stage:'start',id:id,name:n,size:all,keep:keep};dropping=n;dropMany=fs.length>1;dropSize=all;dropId=id;dropRec=!!method;if(dropRec)start.recording=method;
 if(dropMany)start.files=fs.map(function(f){return {name:f.name,size:f.size};}); // their bytes follow one another
 JUCE.emitEvent('dropIr',start);
 if(dropRec){st.capStatus=capStage('working','Reading '+n+'\u2026');st.capStatus.recording=true;}else st.note='Reading <b>'+esc(n)+'</b>\u2026';if(st.prs){st.prsMsg='Reading '+n+'\u2026';st.prsBad=false;}
 (function next(){if(dropId!==id)return;if(dropRec){st.capStatus.progress=sent/all;capMove();}while(k<fs.length&&at>=fs[k].size){k++;at=0;}if(k===fs.length){JUCE.emitEvent('dropIr',{stage:'end',id:id});dropping=null;return;}
  var f=fs[k],end=Math.min(f.size,at+DROP_PIECE);
  f.slice(at,end).arrayBuffer().then(function(b){if(dropId!==id)return;JUCE.emitEvent('dropIr',{stage:'piece',id:id,data:base64(new Uint8Array(b))});sent+=end-at;at=end;next();},
   function(){if(dropId!==id)return;var rec=dropRec;JUCE.emitEvent('dropIr',{stage:'cancel',id:id});dropping=null;dropRec=dropPair=false;if(rec)capFail(f.name+' couldn\u2019t be read.');else dropBad(f.name,'couldn\u2019t be read.');schedule();});})();}
var init=null;
try{var d=window.__JUCE__&&window.__JUCE__.initialisationData&&window.__JUCE__.initialisationData.drenched;if(d&&d.length)init=d[0];}catch(_){}
if(init&&init.display){displayAlone();if(WF_VIEWS.some(function(v){return v[0]===init.display;}))st.wfView=init.display;}
if(init){setLibrary(init.library);Object.assign(st,{sp:0,bands:SPACES[0].bands.slice(),rbands:SPACES[0].bands.slice(),pre:SPACES[0].pre});applyFromHost(init);if(init.licence)Object.assign(st.licence,init.licence);if(init.report){Object.assign(st.report,init.report);if(init.report.crash)st.rep=true;}st.bits=+init.bits||64;if(init.prefs&&init.prefs.helpTags===false)st.helpTags=false;if(init.prefs&&Array.isArray(init.prefs.hiddenTips))st.tipsHidden=init.prefs.hiddenTips.filter(function(k){return typeof k==='string'&&HELP[k];});if(init.prefs&&Array.isArray(init.prefs.favourites))st.favs=init.prefs.favourites.filter(function(k){return typeof k==='string';});if(init.prefs&&SOUNDS.some(function(x){return x[0]===init.prefs.sound;}))st.sound=init.prefs.sound;st.about={version:String(init.version||''),build:+init.build||0};st.newsSeen=+(init.prefs&&init.prefs.news)||0;
 // nothing is new to someone who starts here
 if(init.tipsSeen===false)newsRead();st.newsFrom=st.newsSeen;if(init.tipsSeen===false&&!st.rep)openTour(true);}
else{setLibrary(PREVIEW_LIBRARY);Object.assign(st,{bpm:120,sp:0,bands:SPACES[0].bands.slice(),rbands:SPACES[0].bands.slice(),pre:SPACES[0].pre});}
if(init&&init.missing>0){st.gone=true;errNote=st.note=esc(GONE);}
if(init&&init.app){st.app=init.app;for(var hk in HELP)if(HELP[hk].app)Object.assign(HELP[hk],HELP[hk].app);describeAll();}
try{var hs=(location.hash||'').slice(1);if(SKINS.some(function(x){return x.id===hs;}))st.skin=hs;if(/[?&]tips\b/.test(location.search))openTour(true);}catch(_){}
Object.assign(lastSent,paramValues(st));Object.assign(lastUi,uiState(st));
renderLive();
if(JUCE){JUCE.addEventListener('state',applyFromHost);JUCE.addEventListener('history',onHistory);JUCE.addEventListener('irs',onIrs);JUCE.addEventListener('irsDetails',onIrsDetails);JUCE.addEventListener('meters',onMeters);JUCE.addEventListener('tempo',onTempo);JUCE.addEventListener('capture',onCapture);JUCE.addEventListener('licence',onLicence);JUCE.addEventListener('report',onReport);JUCE.addEventListener('pasted',onPasted);JUCE.addEventListener('matched',onMatched);JUCE.addEventListener('analysis',onAnalysis);JUCE.addEventListener('dropFailed',onDropFailed);JUCE.addEventListener('dropRead',onDropRead);JUCE.addEventListener('described',onDescribed);JUCE.addEventListener('spectrum',onSpectrum);JUCE.addEventListener('ringing',onRinging);JUCE.addEventListener('spots',onSpots);JUCE.addEventListener('newer',onNewer);JUCE.addEventListener('recent',onRecent);JUCE.addEventListener('listening',onListening);JUCE.addEventListener('library',onLibrary);JUCE.addEventListener('presets',onPresets);JUCE.addEventListener('app',onApp);JUCE.emitEvent('ready',{});deskStart();if(st.rep)JUCE.emitEvent('reportOpen',{});
 // after a reload the plugin has forgotten which displays were open, so it is told again
 dispOpen=false;syncDisplays();}
if(document.fonts&&document.fonts.ready)document.fonts.ready.then(fit);
})();
