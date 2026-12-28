/* What only the standalone app shows, as in a plug-in the host sees to it: the strip along the
   bottom of its window, with the input, a test sound, the session and the output, and the Audio
   settings window (app.js draws both). AppDesk.h is the app's end of it. Keep this file ASCII. */
'use strict';

st.app=null;/* what the app says of itself (AppDesk::state); null in a plug-in */
st.audio=false;/* Audio settings is open */
st.mic=-60;/* how loud the input is */
var DESK_H=36;/* the strip's height, by which the app's window is taller at the design's size (WindowSize.h) */
var deskOpen=null;/* whether the app takes Audio settings to show; null until the page has started */
var deskWorn='',deskGround='';/* the look, and its ground, that the app's title bar was last told of */
var deskSaid=0;/* the last thing the app said of the session that has been shown */

function deskSend(what,more){if(rigEnv.JUCE)rigEnv.JUCE.emitEvent('app',Object.assign({do:what},more));}

/* ---- the strip: what comes in, a sound in its place, the session, and what goes out ---- */
function deskSwitch(a,fid,words){return '<button class="sw" role="switch" aria-checked="'+(a.input!=='off')+'" data-act="appin" data-fid="'+fid+'"><i></i>'+words+'</button>';}
function deskLevel(s){return s.app.input==='on'?'<span class="dk-m" aria-hidden="true"><i data-m="mic"'+barAt('width',meterPct(s.mic))+'></i></span>':'';}
function deskBtn(act,words,more){return '<button class="dk-b" data-act="'+act+'" data-fid="'+act+'"'+(more||'')+'>'+words+'</button>';}
function deskName(words,cls){return '<em'+(cls?' class="'+cls+'"':'')+' title="'+esc(words)+'">'+esc(words)+'</em>';}
function deskHTML(s){var a=s.app,plays=listening(s),back=!!(a.session&&a.session.back);
 return '<div class="sys s-'+s.skin+' desk" role="region" aria-label="Input, session and output"'+(STYLE[s.skin]?' style="'+STYLE[s.skin](s)+'"':'')+'>'+
  '<div class="dk-e">'+deskSwitch(a,'app-in','<span>Input</span>'+(a.input==='off'?'<em aria-hidden="true">Off</em>':deskName(a.input==='asking'?'Waiting for macOS':a.heard||'None')))+deskLevel(s)+'</div>'+
  '<div><button class="dk-b" data-act="listen" data-v="app" data-fid="app-play" aria-pressed="'+plays+'">'+(plays?ICON.stop:ICON.play)+'Test sound</button><select data-fid="app-snd" data-snd="1" aria-label="Test sound to play">'+soundOptions(s)+'</select></div>'+
  '<div role="group" aria-label="Session">'+deskBtn('appnew','New session')+deskBtn('appopen','Open\u2026')+deskBtn('appsave','Save\u2026')+deskBtn('appback','Go back',' aria-disabled="'+!back+'"')+'</div>'+
  '<div class="dk-e out">'+(a.output?deskName(a.output)+'<span>'+khz(a.rate)+'</span>':deskName('No audio output','bad'))+deskBtn('audio','Audio settings',' aria-haspopup="dialog" aria-expanded="'+!!s.audio+'"')+'</div></div>';}
function khz(rate){return +(rate/1000).toFixed(3)+' kHz';}
/* Audio settings is open and shows: while the tips do, it waits for them to be closed */
function audioShows(){return st.audio&&st.tour==null;}

/* ---- Audio settings. What isn't picked is the system's own or the device's, also when that changes. ---- */
function audioPick(what,options,now,label){return '<select '+(label?'aria-label="'+label+'"':'id="aud-'+what+'"')+' data-fid="aud-'+what+'" data-app="'+what+'">'+options.map(function(o){return '<option value="'+esc(o[0])+'"'+(String(o[0])===String(now)?' selected':'')+'>'+esc(o[1])+'</option>';}).join('')+'</select>';}
function audioRow(what,label,inner,hint,second){return '<div class="cr"><label class="cl" for="aud-'+what+'">'+label+'</label><div class="aud-c">'+inner+'</div>'+(second?'<div class="aud-c">'+second+'</div>':'')+(hint?'<small>'+hint+'</small>':'')+'</div>';}
/* the outputs or the inputs, and the channels to pick from; a picked one that is away stays in the list */
function audioDevices(c,side,label){var names=c[side+'s'],now=c[side],own=c[side+'System'],pairs=c[side+'Options'];
 return audioPick(side,[['','The system\u2019s own'+(own?' ('+own+')':'')]].concat(names.map(function(n){return [n,n];}),now&&names.indexOf(now)<0?[[now,now+' (not connected)']]:[]),now)+
  (pairs.length>1?audioPick(side+'Channels',pairs.map(function(p){return [p.v,p.name];}),c[side+'Channels'],label+' channels'):'');}
function audioRows(s){var a=s.app,c=a.audio,ownRate=!c.rate&&a.rate?' ('+khz(a.rate)+')':'';
 function long(n){return n+' samples'+(a.rate?', '+(n/a.rate*1000).toFixed(1)+' ms':'');}
 return audioRow('output','Output',audioDevices(c,'output','Output'),
   !a.output?'There is no audio output, so nothing can be heard.':!c.output?'Headphones take over as soon as the system switches to them.':c.output===a.output?'Drenched goes back to it whenever it is connected.':esc(c.output)+' can\u2019t be used now, so Drenched plays through '+esc(a.output)+'.')+
  audioRow('input','Input',audioDevices(c,'input','Input'),
   a.input==='asking'?'macOS is asking whether Drenched may hear it.':!c.inputs.length?'There is no audio input. Connect a microphone or an audio interface, and it appears here.':'It plays through the space and out of the output. Use headphones, or a microphone hears the speakers and they may howl.',
   deskSwitch(a,'aud-in','<span>Hear the input</span>')+deskLevel(s))+
  audioRow('rate','Sample rate',audioPick('rate',[[0,'The device\u2019s own'+ownRate]].concat(c.rates.map(function(r){return [r,khz(r)];})),c.rate),'Leave it as it is unless another program needs a certain rate.')+
  audioRow('buffer','Buffer',audioPick('buffer',[[0,'The device\u2019s own'+(!c.buffer&&a.buffer?' ('+long(a.buffer)+')':'')]].concat(c.buffers.map(function(n){return [n,long(n)];})),c.buffer),'A smaller one answers sooner. A larger one is safer against crackles.')+
  (c.drivers.length>1?audioRow('driver','Driver',audioPick('driver',c.drivers.map(function(d){return [d,d];}),c.driver),c.drivers.some(function(d){return /exclusive/i.test(d);})?'Exclusive Mode answers soonest, but keeps the device from other programs.':''):'');}
function audioHTML(s){var a=s.app,m=a.message,plays=listening(s);
 return '<div class="cap aud" role="dialog" aria-modal="true" aria-labelledby="aud-h" tabindex="-1" data-fid="dlg-audio"><div class="cbox"><div class="chd"><h2 id="aud-h">Audio settings</h2><button class="cx" data-act="audio" aria-label="Close">Close</button></div>'+
  (m?'<div class="aud-m"><b>'+esc(m.title)+'</b>'+m.text.split('\n\n').map(function(p){return '<p>'+esc(p)+'</p>';}).join('')+'</div>':'')+
  (a.audio?audioRows(s):'<p class="aud-w">Looking for audio devices\u2026</p>')+
  '<div class="cft"><label class="th-s">Test sound<select data-fid="aud-snd" data-snd="1">'+soundOptions(s)+'</select></label><button class="cgo" data-act="listen" data-v="aud" aria-pressed="'+plays+'">'+(plays?ICON.stop+'Stop':ICON.play+'Hear it')+'</button></div></div></div>';}

/* data-act buttons; true when handled. The app answers, and the page shows its answer (onApp). */
function deskAct(a,v){
 switch(a){
  case 'appin':deskSend('input',{on:st.app.input==='off'});return true;
  case 'appnew':deskSend('new');return true;
  case 'appopen':deskSend('open');return true;
  case 'appsave':deskSend('save');return true;
  case 'appback':if(st.app.session&&st.app.session.back)deskSend('back');return true;
  case 'audio':st.audio=!st.audio;return true;}
 return false;}

/* Command on a Mac, Control elsewhere: N, O and S for the session, and the comma for Audio settings,
   as in the system's own apps; true when the key was one of them. */
function deskKey(e){var act={n:'appnew',o:'appopen',s:'appsave',',':'audio'}[e.key.toLowerCase()],mac=rigEnv.mac;
 if(!st.app||!act||e.altKey||e.shiftKey||e.metaKey!==mac||e.ctrlKey===mac)return false;
 e.preventDefault();if(e.repeat)return true;
 if(e.target.matches('input,textarea'))e.target.blur();/* what was being typed counts */
 if(act==='audio'){rigEnv.closeTips();st.audio=true;}else deskAct(act);
 rigEnv.render();return true;}

/* a choice in Audio settings; true when it was one */
function deskChange(t){if(!t.matches('select[data-app]'))return false;
 var what=t.getAttribute('data-app'),v=what==='rate'||what==='buffer'?+t.value:t.value;
 if(st.app.audio)st.app.audio[what]=v;
 deskSend('pick',{what:what,choice:v});rigEnv.render();return true;}

/* ---- the app and the page, told of one another ---- */
/* what the app says: a new message of it opens Audio settings, one about the session goes to the strip */
function onApp(m){var was=st.app||{},message=m.message,said=m.session&&m.session.said,capture;st.app=m;
 if(message&&!(was.message&&was.message.title===message.title&&was.message.text===message.text))st.audio=true;
 capture=rigEnv.capture();
 if(m.input==='on'&&was.input!=='on'&&!capture)rigEnv.note('<b>Your input is on.</b> Use headphones, or a microphone hears the speakers and they may howl.');
 else if(m.input==='off'&&/^<b>Your input is on/.test(st.note||''))st.note=null;
 if(said&&said.n!==deskSaid){deskSaid=said.n;rigEnv.note('<b>'+esc(said.title)+'</b> '+esc(said.text),said.failed);}
 rigEnv.schedule();}
/* once the page is ready: what was said before it opened is not news */
function deskStart(){if(!st.app)return;
 deskOpen=!!st.app.audio;deskSaid=st.app.session&&st.app.session.said?st.app.session.said.n:0;if(st.app.message)st.audio=true;
 rigEnv.schedule();}
/* after each drawing: whether Audio settings shows, however it opened or closed, and the look's ground for the title bar */
function deskAfter(){if(!st.app)return;var i,g,worn,shows=audioShows(),lists=rigEnv.live.querySelectorAll('select[data-app],select[data-snd]');
 // a drop-down that has been used keeps its choice, whatever the page says since
 for(i=0;i<lists.length;i++){var o=lists[i].querySelector('option[selected]');if(o&&!o.selected)o.selected=true;}
 if(deskOpen===null)return;
 if(deskOpen!==shows){deskOpen=shows;if(!deskOpen&&st.app.message){delete st.app.message;deskSend('seen');}deskSend('audio',{open:deskOpen});}
 worn=st.skin+(STYLE[st.skin]?STYLE[st.skin](st):'');if(worn===deskWorn)return;
 deskWorn=worn;g=getComputedStyle(rigEnv.live.firstElementChild).getPropertyValue('--g').trim().replace(/^#(.)(.)(.)$/,'#$1$1$2$2$3$3');
 if(g!==deskGround&&/^#[0-9a-f]{6}$/i.test(g)){deskGround=g;deskSend('wear',{ground:g});}}
