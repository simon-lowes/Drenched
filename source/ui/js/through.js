/* Drenched Through: a window to choose what the sound is played through on its way into the space,
   a telephone, a kitchen radio, a closed door (app.js opens it). THINGS in engine.js names them.
   Each has a picture, an illustration made for Drenched. Keep this file ASCII. */
'use strict';

st.thru=false;st.thruMsg='';
var THRU_ACROSS=6;/* tiles in a row, which Up and Down go by */
var thruAt=0;/* the tile the arrow keys have come to; 0: the one chosen */

function thruTile(i,on,at){var t=THINGS[i];
 return '<button class="th" data-act="thing" data-v="'+i+'" data-fid="thing-'+i+'" aria-pressed="'+(i===on)+'" tabindex="'+(i===at?0:-1)+'" title="'+esc(t[2])+'"><i style="background-image:url(spaces/things/thing-'+t[1]+'.webp)"></i><span>'+esc(t[0])+'</span></button>';}
function thruWall(from,to,on,at){var h='';for(var i=from;i<to;i++)h+=thruTile(i,on,at);return h;}
/* the amount, between what little and all of it are for this thing: a door goes from open to shut */
function thruAmount(s,t){var ends=t[3]||['A touch','All the way'];
 return '<div class="th-a"><span>'+ends[0]+'</span>'+slideEl(s,'thingAmt')+'<span>'+ends[1]+'</span>'+roEl(s,'thingAmt','',true)+'</div><button class="lk-b" data-act="thingoff">Off</button>';}
function thruHTML(s){var on=thingOf(s),t=THINGS[on],at=thruAt||on||1,plays=listening(s);
 return '<div class="cap thd" role="dialog" aria-modal="true" aria-labelledby="th-h" tabindex="-1" data-fid="dlg-thru"><div class="cbox"><div class="chd"><h2 id="th-h">Through</h2><p>What the sound comes out of, or what stands in its way, before the space hears it. The dry sound comes through it too.</p><button class="cx" data-act="thru" aria-label="Close">Close</button></div>'+
  '<h3 id="th-1">Loudspeakers</h3><div class="th-w" role="group" aria-labelledby="th-1">'+thruWall(1,THINGS_IN_THE_WAY,on,at)+'</div>'+
  '<h3 id="th-2">In the way</h3><div class="th-w" role="group" aria-labelledby="th-2">'+thruWall(THINGS_IN_THE_WAY,THINGS.length,on,at)+'</div>'+
  '<div class="cft"><p class="ct'+(s.thruMsg?' bad':'')+'">'+(s.thruMsg?esc(s.thruMsg):on?esc(t[2]):'Nothing: the sound goes into the space as it is.')+'</p>'+(on?thruAmount(s,t):'')+
   '<label class="th-s" title="A dry recording to try it with, heard while your DAW is stopped">Test sound<select data-fid="th-snd" data-snd="1">'+SOUNDS.map(function(x){return '<option value="'+x[0]+'"'+(x[1]===soundName(s)?' selected':'')+'>'+x[1]+'</option>';}).join('')+'</select></label>'+
   '<button class="cgo" data-act="thingplay" aria-pressed="'+plays+'">'+(plays?ICON.stop+'Stop':ICON.play+'Hear it')+'</button></div></div></div>';}

/* The arrow keys go from tile to tile, which are one stop for Tab; true when the key was for them. */
function thruKey(e){var t=e.target,i,to;if(!st.thru||!t.matches||!t.matches('.th'))return false;
 i=+t.getAttribute('data-v');to={ArrowLeft:i-1,ArrowRight:i+1,ArrowUp:i-THRU_ACROSS,ArrowDown:i+THRU_ACROSS,Home:1,End:THINGS.length-1}[e.key];
 if(to==null)return false;
 e.preventDefault();if(to<1||to>=THINGS.length)return true;
 thruAt=to;rigEnv.render();var n=rigEnv.live.querySelector('.th[data-v="'+to+'"]');if(n)n.focus({preventScroll:true,focusVisible:true});return true;}

/* data-act buttons; true when handled. The thing already chosen, pressed again, is taken away. */
function thruAct(a,v){
 switch(a){
  case 'thru':st.thru=!st.thru;st.thruMsg='';thruAt=0;return true;
  case 'thing':thruAt=+v;st.thing=thingOf(st)===+v?0:+v;if(st.thing&&!(st.thingAmt>0))st.thingAmt=100;st.hint='thing';st.note=null;return true;
  case 'thingoff':thruAt=thingOf(st);st.thing=0;st.hint='thing';st.note=null;return true;
  case 'thingplay':rigEnv.play(st.sp);return true;}
 return false;}
