/* Drenched mics: the rig of virtual mics placed in a modelled room, and the Mics window that
   shows it (app.js opens it). The plugin keeps the rig in the session and plays it
   (source/plugin/RigState.cpp); the page sends it changes as one 'rig' message of ops and
   shows the rig the plugin sends back. Without the plugin (a browser preview) the same ops are
   applied here, so the window can be tried.

   Room metres as the engine has them (source/engine/include/drenched/MicRig.h): x across the
   room, y away from the stage, z up. Azimuth 0 faces the stage and positive turns towards +x.
   A mic's pattern runs from 0 (omni) through 0.5 (cardioid) to 1 (figure-eight). The plan draws
   the stage at the top, so +y is down the screen. Keep this file ASCII. */
'use strict';

var RIG_MAX_MICS=256,RIG_MAX_GROUPS=16,RIG_SLOTS=4;
/* Named patterns, by the engine's pattern value. Plain technique words only. */
var MIC_PATTERNS=[['Omni',0],['Wide cardioid',0.3],['Cardioid',0.5],['Supercardioid',0.63],['Figure-eight',1]];
/* A group's side for Close/Far, as RigState keeps it. */
var MIC_SIDES=[['neutral','Neither'],['close','Close'],['far','Far']];

function rigEmpty(){return {version:1,rev:0,groups:[],mics:[],arrays:[]};}
function rigCopy(r){return JSON.parse(JSON.stringify(r||rigEmpty()));}
function rigGroup(r,id){for(var i=0;i<r.groups.length;i++)if(r.groups[i].id===id)return r.groups[i];return null;}
function rigMic(r,id){for(var i=0;i<r.mics.length;i++)if(r.mics[i].id===id)return r.mics[i];return null;}
function rigFreeId(r,stem){for(var n=1;;n++){var id=stem+n;if(!rigGroup(r,id)&&!rigMic(r,id))return id;}}
function patternName(p){for(var i=0;i<MIC_PATTERNS.length;i++)if(Math.abs(MIC_PATTERNS[i][1]-p)<0.005)return MIC_PATTERNS[i][0];return 'Pattern '+Math.round(p*100)+'%';}

/* Whether the space playing hears mics: modelled rooms, and recorded rooms captured in
   B-format and your own B-format files, where every mic stands at the captured spot (atSpot)
   and only turns, changes pattern, pans and delays. Other recorded rooms, your other files and
   algorithms keep the rig but play as they always did. */
function atSpot(sp){return !!sp&&!!sp.spatial&&(!!sp.recorded||sp.kind==='user');}
function micsPlay(sp){return !!sp&&!sp.algorithm&&(atSpot(sp)||(!sp.recorded&&sp.kind!=='user'));}
var SPOT_REACH=1.5; /* spotMoveMetres in ImpulseResponseSynth.h */
var SPOT_FIXED='In this room every mic stands at the captured spot. Turn it with [ and ], or set its aim, tilt and pattern.';
/* A room recorded in stereo may have been captured in B-format too, as another of its recordings: the
   place in SPACES of the first of those, where mics play, or -1. */
function spotTwin(sp){if(!sp||atSpot(sp))return -1;var w=roomSpaces(sp).filter(function(i){return atSpot(SPACES[i]);});return w.length?w[0]:-1;}
function micsSilentWhy(sp){if(!sp)return '';if(sp.algorithm)return 'Algorithms have no room to place mics in. Your mics return when you choose a room.';
 if(sp.kind==='user')return 'Your own impulse response is one fixed recording, so mics can\u2019t be placed in it. A B-format file gets mics at its captured spot. Your mics return when you choose a modelled room.';
 if(spotTwin(sp)>=0)return 'This recording was made in stereo, so it plays as it was captured. Another recording of the same room has Spot mics: your mics play there.';
 return 'This room was recorded in stereo, so it plays as it was captured. Your mics play in the modelled rooms and in recorded rooms marked Spot mics, and return when you choose one.';}

/* The room as the engine builds it (ImpulseResponseSynth.cpp, listening positions): its size
   at the Size setting, where the sound starts and where the main pair listens. */
function roomGeom(s){var sp=spOf(s),ss=s.size/100,W=sp.W*ss,D=sp.D*ss,H=sp.H*ss,roomy=D>=1.3;
 var sy=roomy?clamp(D*0.12,0.5,4):Math.min(0.5,0.4*D),spread=Math.min(1.5,W*0.15),sx=clamp(s.sx/100*W,Math.min(spread+0.3,W/2),Math.max(W-spread-0.3,W/2));
 var near=Math.min(1.5,D*0.15),ld=near+clamp(s.dist,0,100)/100*(D*0.85-near);
 var ly=roomy?clamp(ld,sy+0.5,Math.max(sy+0.5,D-0.3)):0.5*(sy+D),lx=clamp(s.lx/100*W,Math.min(0.6,W/2),Math.max(W-0.6,W/2));
 return {W:W,D:D,H:H,src:[sx,sy],main:[lx,ly,Math.min(1.4,H*0.5)],spot:atSpot(sp)};}

/* Where a mic stands, in metres: free mics where they were put, the others (and every mic in a
   room played from its captured spot) at the main pair. */
function micWhere(m,g){var a=m.anchor||{};if(a.free&&!g.spot)return [+a.free.x||0,+a.free.y||0,+a.free.z||0];var t=0.5*(clamp(+m.pan||0,-1,1)+1);
 return [g.main[0]-0.3+0.6*t,g.main[1],g.main[2]];}

/* Where lane `slot`'s automation (Mic group N across, along and turn) takes its mics, as the engine
   moves them (moveLanes() in ImpulseResponseSynth.cpp): turned about their middle in the floor
   plan, then moved, kept inside the room. At a captured spot they only turn, unless this build lets
   them move there (spotMoves): then up to SPOT_REACH metres from the spot. Returns
   {id:[x,y,z,az]} for the mics of that lane, or null while the lane is where it was put. */
function laneMove(s){var o={};for(var k=1;k<=RIG_SLOTS;k++){var x=+s['g'+k+'x']||0,y=+s['g'+k+'y']||0,t=+s['g'+k+'t']||0;
 if(Math.abs(x)>=0.005||Math.abs(y)>=0.005||Math.abs(t)>=0.05)o[k]={x:x,y:y,t:t};}return o;}
function movedMics(s,r,g){var mv=laneMove(s),out={},any=false;
 Object.keys(mv).forEach(function(k){var m=mv[k],ids={};r.groups.forEach(function(x){if(x.slot===+k)ids[x.id]=1;});
  var ms=r.mics.filter(function(mc){return ids[mc.group];});if(!ms.length)return;any=true;
  var ws=ms.map(function(mc){var w=micWhere(mc,g);return [clamp(w[0],0,g.W),clamp(w[1],0,g.D),w[2]];}),cx=0,cy=0;
  ws.forEach(function(w){cx+=w[0]/ws.length;cy+=w[1]/ws.length;});
  var a=m.t*Math.PI/180,c=Math.cos(a),sn=Math.sin(a),inside=function(v,n){var e=Math.min(0.05,0.5*n);return clamp(v,e,n-e);};
  ms.forEach(function(mc,i){var w=ws[i],dx=w[0]-cx,dy=w[1]-cy,az=(+mc.aim.az||0)+m.t;az=((az+180)%360+360)%360-180;
   var d=Math.hypot(m.x,m.y),q=d>SPOT_REACH?SPOT_REACH/d:1;
   out[mc.id]=g.spot?(s.spotMoves?[inside(w[0]+m.x*q,g.W),inside(w[1]+m.y*q,g.D),w[2],az]:[w[0],w[1],w[2],az]):[inside(cx+dx*c-dy*sn+m.x,g.W),inside(cy+dx*sn+dy*c+m.y,g.D),w[2],az];});});
 return any?out:null;}

/* ---- ops, applied here as RigState applies them: all of a message or none of it ---- */
function rigApply(rig,ops){var r=rigCopy(rig),changed=false;
 function fail(code,msg){var e=new Error(msg);e.code=code;throw e;}
 function num(v,lo,hi){v=+v;if(!isFinite(v))fail('BAD_PAYLOAD','Not a number.');return clamp(v,lo,hi);}
 function aim(m,a){if(!a)return;if(a.az!=null){var z=(num(a.az,-1e9,1e9)+180)%360;if(z<0)z+=360;m.aim.az=z-180;}if(a.el!=null)m.aim.el=num(a.el,-90,90);}
 function anchor(m,a){if(!a)return;if(a.free)m.anchor={free:{x:num(a.free.x,0,400),y:num(a.free.y,0,400),z:num(a.free.z,0,120)}};else if(a.main)m.anchor={main:true};}
 function fields(t,f){if(!f)return;var isMic=!!t.anchor;
  if(f.name!=null)t.name=String(f.name).replace(/[\u0000-\u001f<>]/g,'').slice(0,40);
  if(!isMic){if(f.role!=null)t.role=String(f.role);if(f.closeFar!=null)t.closeFar=String(f.closeFar);
   if(f.output!=null){if(f.output!=='own'&&f.output!=='main')fail('BAD_PAYLOAD','A group\u2019s output must be main or own.');t.output=f.output;}return;}
  if(f.group!=null){if(!rigGroup(r,f.group))fail('UNKNOWN_ID','There is no group "'+f.group+'" in the rig.');t.group=f.group;}
  if(f.pattern!=null)t.pattern=num(f.pattern,0,1);if(f.pan!=null)t.pan=num(f.pan,-1,1);if(f.delayMs!=null)t.delayMs=num(f.delayMs,0,50);
  if(f.polarity!=null)t.polarity=!!f.polarity;if(f.solo!=null)t.solo=!!f.solo;}
 (ops||[]).forEach(function(op){var t;
  switch(op.op){
   case 'add':if(op.group){var gs=op.group;if(rigGroup(r,gs.id)||rigMic(r,gs.id))fail('ID_TAKEN','Something in the rig already has the id "'+gs.id+'".');
     if(r.groups.length>=RIG_MAX_GROUPS)fail('LIMIT','A rig holds up to '+RIG_MAX_GROUPS+' groups.');
     t={id:gs.id,name:gs.name||gs.id,role:gs.role||'custom',slot:null,closeFar:gs.closeFar||'neutral',output:gs.output==='own'?'own':'main'};r.groups.push(t);if(gs.slot!=null)slot(t,gs.slot);}
    else if(op.mic){var ms=op.mic;if(rigGroup(r,ms.id)||rigMic(r,ms.id))fail('ID_TAKEN','Something in the rig already has the id "'+ms.id+'".');
     if(r.mics.length>=RIG_MAX_MICS)fail('LIMIT','A rig holds up to '+RIG_MAX_MICS+' mics.');if(!rigGroup(r,ms.group))fail('UNKNOWN_ID','There is no group "'+ms.group+'" in the rig.');
     t={id:ms.id,group:ms.group,anchor:{main:true},aim:{az:0,el:0},pattern:0.5,pan:0,profile:'pattern',delayMs:0,polarity:false,solo:false};
     anchor(t,ms.anchor);aim(t,ms.aim);fields(t,ms);if(ms.name!=null)t.name=String(ms.name).slice(0,40);r.mics.push(t);}
    else fail('BAD_PAYLOAD','This version of Drenched can only add a group or a mic.');changed=true;break;
   case 'set':t=rigMic(r,op.id)||rigGroup(r,op.id);if(!t)fail('UNKNOWN_ID','There is nothing called "'+op.id+'" in the rig.');fields(t,op.fields);changed=true;break;
   case 'move':t=rigMic(r,op.id);if(!t)fail('UNKNOWN_ID','There is no mic "'+op.id+'" in the rig.');anchor(t,op.anchor);aim(t,op.aim);changed=true;break;
   case 'remove':t=rigMic(r,op.id);if(t)r.mics=r.mics.filter(function(m){return m.id!==op.id;});
    else if((t=rigGroup(r,op.id))){r.groups=r.groups.filter(function(x){return x.id!==op.id;});r.mics=r.mics.filter(function(m){return m.group!==op.id;});}
    else fail('UNKNOWN_ID','There is nothing called "'+op.id+'" in the rig.');changed=true;break;
   case 'assignGroup':t=rigGroup(r,op.group);if(!t)fail('UNKNOWN_ID','There is no group "'+op.group+'" in the rig.');slot(t,op.slot);changed=true;break;
   case 'dragBegin':case 'dragEnd':break;
   default:fail('BAD_PAYLOAD','This version of Drenched can\u2019t do "'+op.op+'" to a rig.');}});
 function slot(g,s){if(s==null){g.slot=null;return;}s=Math.round(+s);if(!(s>=1&&s<=RIG_SLOTS))fail('BAD_PAYLOAD','A slot is 1 to '+RIG_SLOTS+'.');
  r.groups.forEach(function(x){if(x!==g&&x.slot===s)x.slot=null;});g.slot=s;}
 if(changed)r.rev=(+r.rev||0)+1;return r;}

/* The mic's polar pattern as a closed curve of radius R, aimed up the screen (towards the stage). */
function micPolar(p,R){var d='';for(var t=0;t<=360;t+=10){var a=t*Math.PI/180,r=Math.abs((1-p)+p*Math.cos(a))*R,x=r*Math.sin(a),y=-r*Math.cos(a);d+=(t?'L':'M')+x.toFixed(1)+' '+y.toFixed(1);}return d+'Z';}
function micGlyph(m,R){var p=clamp(+m.pattern||0,0,1);return '<path class="mg-pol" d="'+micPolar(p,R)+'"/>'+(p>0.02?'<path class="mg-aim" d="M0 0V'+(-R-6)+'"/>':'')+'<circle class="mg-cap" r="2.2"/>';}
function micMini(m){return '<svg class="mg-mini" width="22" height="22" viewBox="-11 -11 22 22" aria-hidden="true"><g transform="rotate('+micTurn(m.aim.az).toFixed(0)+')">'+micGlyph(m,8)+'</g></svg>';}

function micLabel(r,m){return m.name||('Mic '+(r.mics.indexOf(m)+1));}
function groupName(g){return g.name||g.id;}
function micAria(r,m,w,spot){var g=rigGroup(r,m.group);return micLabel(r,m)+', '+(g?groupName(g)+' group, ':'')+(spot?'at the captured spot':f1(w[0])+' metres across, '+f1(w[1])+' from the stage')+', aimed '+Math.round(m.aim.az)+' degrees, '+patternName(m.pattern).toLowerCase();}

/* The plan: the room to scale seen from above, the stage on the left and the room running away
   from it to the right, so a long hall fills the window. Facing the stage, the room's right (+x)
   is towards the top. The source, the main pair and every mic are drawn where the engine hears
   them; a mic is its polar pattern, aimed. */
var PLAN_W=640,PLAN_H=430;
function planMap(g){var m=30,sc=Math.min((PLAN_W-2*m)/g.D,(PLAN_H-2*m-20)/g.W),ox=(PLAN_W-g.D*sc)/2,oy=m+(PLAN_H-2*m-20-g.W*sc)/2;
 return {sc:sc,ox:ox,oy:oy,X:function(y){return ox+y*sc;},Y:function(x){return oy+(g.W-x)*sc;}};}
function micTurn(az){return (+az||0)-90;}
function micPlan(s,r,sel){var g=roomGeom(s),pm=planMap(g),sc=pm.sc,X=pm.X,Y=pm.Y,x0=X(0),x1=X(g.D),y0=Y(g.W),y1=Y(0);
 var big=Math.max(g.W,g.D),stp=big>40?10:big>16?5:big>6?2:1,o='';
 for(var gy=stp;gy<g.D-0.01;gy+=stp)o+='<path class="rp-grid" d="M'+X(gy).toFixed(1)+' '+y0.toFixed(1)+'V'+y1.toFixed(1)+'"/>';
 for(var gx=stp;gx<g.W-0.01;gx+=stp)o+='<path class="rp-grid" d="M'+x0.toFixed(1)+' '+Y(gx).toFixed(1)+'H'+x1.toFixed(1)+'"/>';
 o+='<rect class="rp-wall" x="'+x0.toFixed(1)+'" y="'+y0.toFixed(1)+'" width="'+(x1-x0).toFixed(1)+'" height="'+(y1-y0).toFixed(1)+'"/>';
 o+='<text class="rp-t" x="'+x0.toFixed(1)+'" y="'+(y0-8).toFixed(1)+'">Stage</text>';
 var S=[X(g.src[1]),Y(g.src[0])],M=[X(g.main[1]),Y(g.main[0])],ear=0.3*sc,many=r.mics.length>12,R=many?10:14;
 o+='<g class="rp-src" aria-hidden="true"><circle cx="'+S[0].toFixed(1)+'" cy="'+S[1].toFixed(1)+'" r="6"/><path d="M'+(S[0]-3).toFixed(1)+' '+S[1].toFixed(1)+'h6M'+S[0].toFixed(1)+' '+(S[1]-3).toFixed(1)+'v6"/></g><text class="rp-t" x="'+S[0].toFixed(1)+'" y="'+(S[1]+20).toFixed(1)+'" text-anchor="middle">Source</text>';
 o+='<g class="rp-main" aria-hidden="true"><circle cx="'+M[0].toFixed(1)+'" cy="'+(M[1]-ear).toFixed(1)+'" r="3"/><circle cx="'+M[0].toFixed(1)+'" cy="'+(M[1]+ear).toFixed(1)+'" r="3"/></g>'+
  (g.spot&&r.mics.length?'<text class="rp-t rp-sp" x="'+M[0].toFixed(1)+'" y="'+(M[1]+ear+R+18).toFixed(1)+'" text-anchor="middle">':'<text class="rp-t" x="'+(M[0]-10).toFixed(1)+'" y="'+(M[1]+4).toFixed(1)+'" text-anchor="end">')+(g.spot?'Captured spot':'Main pair')+'</text>';
 var mv=movedMics(s,r,g);
 if(mv)r.mics.forEach(function(mc){var n=mv[mc.id];if(!n)return;var w=micWhere(mc,g),bx=X(clamp(w[1],0,g.D)),bxy=Y(clamp(w[0],0,g.W)),nx=X(n[1]),ny=Y(n[0]);
  o+='<g class="mg-mv" aria-hidden="true">'+(Math.hypot(nx-bx,ny-bxy)>2?'<path class="rp-mv" d="M'+bx.toFixed(1)+' '+bxy.toFixed(1)+'L'+nx.toFixed(1)+' '+ny.toFixed(1)+'"/>':'')+
   '<g transform="translate('+nx.toFixed(1)+' '+ny.toFixed(1)+') rotate('+micTurn(n[3]).toFixed(1)+')">'+micGlyph(mc,R)+'</g></g>';});
 r.mics.forEach(function(mc,i){var w=micWhere(mc,g),x=X(clamp(w[1],0,g.D)),y=Y(clamp(w[0],0,g.W)),cur=mc.id===sel,lab=String(i+1)+(cur?' '+micLabel(r,mc):'');
  o+='<g class="mg'+(cur?' sel':'')+(mc.solo?' solo':'')+'" data-mic="'+esc(mc.id)+'" data-fid="mic-'+esc(mc.id)+'" tabindex="'+(cur||(!sel&&i===0)?0:-1)+'" role="button" aria-pressed="'+cur+'" aria-label="'+esc(micAria(r,mc,w,g.spot))+'" transform="translate('+x.toFixed(1)+' '+y.toFixed(1)+')">'+
   '<circle class="mg-hit" r="'+(R+8)+'"/><g transform="rotate('+micTurn(mc.aim.az).toFixed(1)+')">'+micGlyph(mc,R)+'</g><text class="mg-lab" x="'+(cur?R+13:R+5)+'" y="4">'+esc(lab)+'</text></g>';});
 var sb=stp*sc,by=PLAN_H-14;
 o+='<path class="rp-d" d="M14 '+(by-4)+'v4h'+sb.toFixed(1)+'v-4"/><text class="rp-t" x="'+(20+sb).toFixed(1)+'" y="'+(by+1)+'">'+stp+' m</text>';
 o+='<text class="rp-t" x="'+(PLAN_W-14)+'" y="'+(by+1)+'" text-anchor="end">'+f1(g.D)+' m from the stage, '+f1(g.W)+' m across, ceiling '+f1(g.H)+' m</text>';
 return '<svg class="rp" width="'+PLAN_W+'" height="'+PLAN_H+'" viewBox="0 0 '+PLAN_W+' '+PLAN_H+'" data-rp="1" role="group" aria-label="Plan of the room, the stage on the left. Choose a mic, then arrow keys move it and [ and ] turn it.">'+o+'</svg>';}

/* The channels the host gives lane `slot`'s own output ("3-4"), or '' while that output is off. A plugin
   format with no group outputs (an Audio Unit, the standalone app) sends none, and the window offers none. */
function groupOut(s,slot){var o=s.groupOuts||[];return slot!=null&&o[slot-1]?String(o[slot-1]):'';}
/* A group's header: its name, the lane it plays through and, in a lane, the lane's level and mute
   (host parameters, so automatable), its side for Close/Far and whether it plays on the lane's
   own output (a separate track in the DAW) instead of in the main mix. */
function groupHead(s,r,g){var n=r.mics.filter(function(m){return m.group===g.id;}).length,sl=g.slot,gid=esc(g.id),own=sl!=null&&g.output==='own',ch=groupOut(s,sl);
 var lane='<select class="rg-slot" data-rig="slot" data-g="'+gid+'" aria-label="'+esc(groupName(g))+' plays through"><option value=""'+(sl==null?' selected':'')+'>Main mix</option>';
 for(var k=1;k<=RIG_SLOTS;k++)lane+='<option value="'+k+'"'+(sl===k?' selected':'')+'>Group '+k+'</option>';lane+='</select>';
 var side='<select class="rg-cfs" data-rig="side" data-g="'+gid+'" aria-label="'+esc(groupName(g))+' for Close/Far"'+(sl==null?' disabled':'')+'>'+MIC_SIDES.map(function(x){return '<option value="'+x[0]+'"'+((g.closeFar||'neutral')===x[0]?' selected':'')+'>'+x[1]+'</option>';}).join('')+'</select>';
 var lv='';if(sl!=null){var lk='g'+sl+'l',mk='g'+sl+'m';lv=roEl(s,lk,'rg-lv')+'<button class="rg-tg" data-act="toggle" data-k="'+mk+'" aria-pressed="'+(s[mk]>=0.5)+'" aria-label="Mute '+esc(groupName(g))+'">M</button>';}
 var out=sl==null||!(s.groupOuts&&s.groupOuts.length)?'':'<div class="rg-o"><button class="rg-tg rg-out" data-act="grpout" data-v="'+gid+'" aria-pressed="'+own+'" aria-label="Play '+esc(groupName(g))+' on its own output, Mic group '+sl+'">Own output</button>'+
  '<small'+(own&&!ch?' class="rg-warn"':'')+'>'+(!own?'Plays in the main mix.':ch?'Plays on channels '+esc(ch)+', a track of its own in your DAW.':'Mic group '+sl+' output is off in your DAW, so it plays in the main mix for now.')+'</small></div>';
 var spot=roomGeom(s).spot,fld=function(k,lab,off){var el=roEl(s,'g'+sl+k,'rg-mvf');return '<label class="rg-f'+(off?' off':'')+'"><span>'+lab+'</span>'+(off?el.replace('<input ','<input disabled '):el)+'</label>';};
 var move=sl==null?'':'<div class="rg-mv">'+fld('x','Across',spot&&!s.spotMoves)+fld('y','Along',spot&&!s.spotMoves)+fld('t','Turn',false)+
  '<small>'+(spot&&s.spotMoves?'At a captured spot the group moves up to 1.5 m from it; its early sound then comes from a model of the room.':spot?'At a captured spot the group can only turn.':'Moves the whole group'+forApp('; automate it in your DAW.','.'))+'</small></div>';
 return '<div class="rg-h"><b>'+esc(groupName(g))+'</b><small>'+n+(n===1?' mic':' mics')+'</small>'+lane+side+lv+'<button class="rg-x" data-act="grpremove" data-v="'+gid+'" aria-label="Remove the '+esc(groupName(g))+' group and its mics">\u00d7</button></div>'+move+out;}

function micRow(r,m,sel){var cur=m.id===sel,id=esc(m.id);
 return '<div class="rg-r'+(cur?' cur':'')+'"><button class="rg-pick" data-act="micpick" data-v="'+id+'" aria-pressed="'+cur+'"><span class="rg-n">'+(r.mics.indexOf(m)+1)+'</span>'+micMini(m)+'<span class="rg-nm">'+esc(micLabel(r,m))+'<small>'+esc(patternName(m.pattern))+(m.polarity?', inverted':'')+'</small></span></button>'+
  '<button class="rg-tg" data-act="micsolo" data-v="'+id+'" aria-pressed="'+!!m.solo+'" aria-label="Solo '+esc(micLabel(r,m))+'">S</button></div>';}

function micInspector(s,r,m){if(!m)return '<div class="rg-in"><p class="rg-none">'+(r.mics.length?'Choose a mic to set it.':'No mics yet. Add one: it '+(roomGeom(s).spot?'stands at the captured spot':'starts at the main pair')+', as a cardioid facing the stage.')+'</p></div>';
 var g=roomGeom(s),w=micWhere(m,g),id=esc(m.id),f=function(k,lab,v,unit){return '<label class="rg-f"><span>'+lab+'</span><input data-rig="'+k+'" data-v="'+id+'" data-fid="rf-'+k+'" value="'+esc(v)+'" inputmode="decimal" aria-label="'+lab+(unit?', '+unit:'')+'"></label>';};
 var pat='<select data-rig="pattern" data-v="'+id+'" aria-label="Pattern">'+MIC_PATTERNS.map(function(p){return '<option value="'+p[1]+'"'+(Math.abs(p[1]-m.pattern)<0.005?' selected':'')+'>'+p[0]+'</option>';}).join('')+(MIC_PATTERNS.some(function(p){return Math.abs(p[1]-m.pattern)<0.005;})?'':'<option selected>'+esc(patternName(m.pattern))+'</option>')+'</select>';
 var grp='<select data-rig="group" data-v="'+id+'" aria-label="Group">'+r.groups.map(function(x){return '<option value="'+esc(x.id)+'"'+(x.id===m.group?' selected':'')+'>'+esc(groupName(x))+'</option>';}).join('')+'</select>';
 var pan=Math.round((+m.pan||0)*100),panTxt=pan===0?'C':(pan<0?'L'+(-pan):'R'+pan);
 return '<div class="rg-in"><div class="rg-ih">'+f('name','Name',micLabel(r,m))+grp+pat+'</div>'+
  '<div class="rg-fs">'+(g.spot?'':f('y','From stage, m',f1(w[1]),'metres')+f('x','Across, m',f1(w[0]),'metres')+f('z','Height, m',f1(w[2]),'metres'))+f('az','Aim, \u00b0',Math.round(m.aim.az),'degrees')+
  f('el','Tilt, \u00b0',Math.round(m.aim.el),'degrees')+f('pan','Pan',panTxt,'L100 to R100')+f('delay','Delay, ms',f1(+m.delayMs||0),'milliseconds')+'</div>'+
  '<div class="rg-ia"><button class="rg-b" data-act="micinvert" data-v="'+id+'" aria-pressed="'+!!m.polarity+'">Invert polarity</button><button class="rg-b" data-act="micremove" data-v="'+id+'">Remove</button></div></div>';}

/* The other spots a recorded room was captured at, which the plugin downloads when one is chosen
   (it says which it has, and how a download is going, in its spots event). */
function spotsWanted(sp){var room=sp&&sp.recorded&&atSpot(sp)?sp.id:'';if(st.spotsAsked!==room){st.spotsAsked=room;if(rigEnv.JUCE)rigEnv.JUCE.emitEvent('spots',{room:room});}}
function onSpots(x){if(!x||typeof x!=='object')return;st.spots=x;rigEnv.render();}
function spotMB(b){return (Math.max(0.1,(+b||0)/1e6)).toFixed(1)+' MB';}
function spotRow(sp){var x=st.spots;if(!x||x.room!==sp.id||!Array.isArray(x.spots)||!x.spots.length)return '';
 var ch=String(x.chosen||''),cur=null;x.spots.forEach(function(o){if(o.id===ch)cur=o;});
 var sel='<select data-rig="spot" data-fid="rg-spot" aria-label="Captured spot"><option value=""'+(ch?'':' selected')+'>'+esc(x.bundled||'Built-in spot')+' (built in)</option>'+
  x.spots.map(function(o){return '<option value="'+esc(o.id)+'"'+(o.id===ch?' selected':'')+'>'+esc(o.name)+(o.have?'':' ('+spotMB(o.bytes)+' download)')+'</option>';}).join('')+'</select>';
 var why='';
 if(cur&&cur.error)why='<b>'+esc(cur.name)+' didn\u2019t download.</b> '+esc(cur.error)+' <button class="rg-b" data-act="spotget" data-v="'+esc(cur.id)+'">Try again</button>';
 else if(cur&&cur.going)why='Downloading '+esc(cur.name)+': '+Math.floor(100*(+cur.done||0)/Math.max(1,+cur.bytes||1))+'%. The built-in spot plays until it arrives.';
 else if(cur&&!cur.have&&!x.canDownload)why='Extra spots can be downloaded from a later update. The built-in spot plays until then.';
 else if(cur&&!cur.have)why='<button class="rg-b" data-act="spotget" data-v="'+esc(cur.id)+'">Download '+esc(cur.name)+'</button> The built-in spot plays until it arrives.';
 else if(cur&&x.playing!==ch)why='Loading '+esc(cur.name)+'\u2026';
 return '<div class="rg-spot"><label class="rg-f"><span>Spot</span>'+sel+'</label><small role="status">'+(why||(x.spots.length+' more spots were captured in this room. Choose one to stand your mics there.'))+'</small></div>';}

/* the way there from a stereo recording of the same room (app.js moves, as the positions menu does) */
function twinRow(sp){var i=spotTwin(sp);if(i<0)return '';var x=SPACES[i];
 return '<div class="rg-spot rg-twin"><button class="rg-b" data-act="pos" data-v="'+i+'">Switch to '+esc(x.name)+'</button><small>Every mic stands where it was captured'+(x.atM!=null?', '+f1(x.atM)+' m from the stage':'')+', and you choose where each one points.</small></div>';}

function micsHTML(s){var r=s.rig||rigEmpty(),sp=spOf(s),plays=micsPlay(sp),_w=spotsWanted(sp),sel=r.mics.some(function(m){return m.id===s.micSel;})?s.micSel:null,m=sel?rigMic(r,sel):null;
 var list=r.groups.map(function(g){return groupHead(s,r,g)+r.mics.filter(function(x){return x.group===g.id;}).map(function(x){return micRow(r,x,sel);}).join('');}).join('');
 var solo=r.mics.some(function(x){return x.solo;}),full=r.mics.length>=RIG_MAX_MICS;
 return '<div class="cap rmd" role="dialog" aria-modal="true" aria-labelledby="rm-h" tabindex="-1" data-fid="dlg-mics"><div class="cbox"><div class="chd"><h2 id="rm-h">Mics<small>'+esc(sp.name)+'</small></h2><button class="cx" data-act="mics" aria-label="Close">Close</button></div>'+
  '<p>'+(plays&&atSpot(sp)?(sp.kind==='user'?'Your file was captured in B-format at one spot':'This room was captured in B-format at one spot')+', so every mic stands there: turn each one and choose its pattern, as many as your computer can play. Mics in Main mix are heard together in place of the main pair; a group in Group 1 to 4 gets its own level and mute'+forApp(', which your host can automate.','.'):plays?'Place mics in the room, as many as your computer can play. Mics in Main mix are heard together in place of the main pair; a group in Group 1 to 4 gets its own level and mute'+forApp(', which your host can automate','')+', and Close/Far balances close groups against far ones.':esc(micsSilentWhy(sp)))+'</p>'+
  (plays?spotRow(sp):twinRow(sp))+
  '<div class="rg"><div class="rg-plan'+(plays?'':' off')+'">'+micPlan(s,r,sel)+'</div><div class="rg-side">'+
  '<div class="rg-top"><b>'+r.mics.length+(r.mics.length===1?' mic':' mics')+'</b>'+(solo?'<small>Solo: only soloed mics play</small>':'')+'<button class="rg-b" data-act="grpadd"'+(r.groups.length>=RIG_MAX_GROUPS?' disabled':'')+'>Add group</button><select class="rg-arr" data-rig="array" aria-label="Add a ready-made array"'+(full||r.groups.length>=RIG_MAX_GROUPS?' disabled':'')+'><option value="">Add array\u2026</option>'+MIC_ARRAYS.map(function(a){var off=spotSame(sp,a);return '<option value="'+a[0]+'"'+(off?' disabled':'')+'>'+a[1]+(off?' (modelled rooms)':'')+'</option>';}).join('')+'</select><button class="cgo" data-act="micadd" aria-describedby="rg-cost"'+(full?' disabled':'')+'>Add mic</button></div>'+
  (plays&&!full?'<small class="rg-cost" id="rg-cost">'+costLine(s,r)+'</small>':'')+
  undoRow(s)+'<div class="rg-list" role="group" aria-label="Mics by group">'+(list||'<p class="rg-none">No groups yet. Add mic makes one.</p>')+'</div>'+micInspector(s,r,m)+'</div></div>'+
  '<div class="cft"><span class="ct">'+(plays&&atSpot(sp)?'Choose a mic and use [ and ] to turn it (Shift for 5 degree steps). With no mics, the main pair plays as before.':plays?'Drag a mic to move it, or choose it and use the arrow keys (Shift for 10 cm steps); [ and ] turn it. With no mics, the main pair plays as before.':'Your rig is kept with the session.')+'</span>'+
  '<label class="rg-cf"><span>Close/Far</span>'+roEl(s,'cf')+'</label></div></div></div>';}

/* ---- the window's actions (app.js calls these, and hands over what they need from inside it in rigEnv) ---- */
var rigEnv={live:null,JUCE:null,render:function(){},sync:function(){},syncUi:function(){},schedule:function(){},typed:function(){return [];},play:function(){},still:function(){return true;},turn:function(){return 0;}};
var rigSeq=0,rigPending=0,rigAckSeen=0,rigDrag=null;

/* Applies ops here at once, then sends them; the plugin's own rig, when it comes back, is the one
   kept. Ops that can't be applied change nothing and say why. */
function rigSend(ops){var next;try{next=rigApply(st.rig,ops);}catch(err){st.hint=null;st.note='<b>That didn\u2019t change the mics.</b> '+esc(err.message);return false;}
 var base=+st.rig.rev||0;st.rig=next;st.rigUndo=null;if(rigEnv.JUCE){rigPending=++rigSeq;rigEnv.JUCE.emitEvent('rig',{seq:rigSeq,base:base,ops:ops});}return true;}

/* What the plugin sends: its answer to the last message, and the rig it keeps. While a message of
   ours is unanswered, or a mic is being dragged, the page's own copy stands. */
function rigFromHost(u){var a=u.rigAck;
 if(a&&typeof a==='object'&&a.seq!=null){var sq=+a.seq||0;if(sq>=rigPending)rigPending=0;
  if(!a.ok&&a.code&&sq>rigAckSeen){st.hint=null;st.note='<b>That didn\u2019t change the mics.</b> '+esc(a.message||'')+(a.fix?' '+esc(a.fix):'');}if(sq>rigAckSeen)rigAckSeen=sq;}
 if(u.rig&&typeof u.rig==='object'&&Array.isArray(u.rig.groups)&&Array.isArray(u.rig.mics)&&!rigPending&&!rigDrag)st.rig=u.rig;}

/* The group a new mic goes in: the one chosen, else the selected mic's, else the last; null
   when there is none yet and Add mic makes a Main group. */
function rigTarget(r){var sel=rigMic(r,st.micSel);
 if(st.micGroup&&rigGroup(r,st.micGroup))return rigGroup(r,st.micGroup);if(sel)return rigGroup(r,sel.group);return r.groups.length?r.groups[r.groups.length-1]:null;}

/* ---- what a mic costs before it's added. Mics cost nothing while playing on their own: those
   in Main mix share the main reverb, and a group in Group 1 to 4 runs one reverb of its own
   however many mics it holds. So a mic costs only when it starts a group's reverb, about one
   main reverb's share of what this Drenched uses now. It warns near the limit and never
   refuses (S, 2026-12-06). ---- */
function rigLanes(r){var on={};r.mics.forEach(function(m){var g=rigGroup(r,m.group);if(g&&g.slot!=null)on[g.slot]=1;});return on;}
/* the words for starting lane `slot`, or '' when it already runs */
function laneCost(s,r,slot){var lanes=rigLanes(r);if(slot==null||lanes[slot])return '';
 var n=Object.keys(lanes).length,c=s.load,known=c&&c.valid&&!c.paused&&c.mean>=0.5,pc=function(v){return Math.max(1,Math.round(v))+'%';};
 var t=known?'starts Group '+slot+'\u2019s own reverb: about +'+pc(c.mean/(1+n))+' CPU while it plays':'starts Group '+slot+'\u2019s own reverb, about as much CPU again as the main reverb';
 var worst=known?c.worst*(n+2)/(n+1):0;
 if(s.loadOver||worst>=80)t+='. That is likely to make audio run late on this computer; you can still add it, or put the mic in a group in Main mix';
 else if(s.loadNear||worst>=50)t+='. That takes this Drenched near its limit; you can still add it, or put the mic in a group in Main mix';
 return t+'.';}
function costLine(s,r){var g=rigTarget(r),t=g?laneCost(s,r,g.slot):'';
 if(t)return 'Next mic '+t;
 return 'Next mic: no extra CPU while playing. It shares '+(g&&g.slot!=null?'Group '+g.slot+'\u2019s':'the main')+' reverb.';}

function rigNewMic(){var r=st.rig,ops=[],g=roomGeom(st),tg=rigTarget(r),grp=tg?tg.id:null,cost=tg?laneCost(st,r,tg.slot):'';
 if(!grp){grp=rigFreeId(r,'g');ops.push({op:'add',group:{id:grp,name:'Main',role:'custom'}});}
 var id=rigFreeId(r,'m'),n=r.mics.length,st_=Math.max(0.6,Math.min(g.W,g.D)/12),x=clamp(g.main[0]+((n%5)-2)*st_,0.1,g.W-0.1),y=clamp(g.main[1]+(1+Math.floor(n/5))*st_,0.1,g.D-0.1);
 ops.push({op:'add',mic:{id:id,group:grp,name:'Mic '+(n+1),anchor:{free:{x:+x.toFixed(2),y:+y.toFixed(2),z:+g.main[2].toFixed(2)}},aim:{az:0,el:0},pattern:0.5,pan:+clamp((x/g.W-0.5)*2,-1,1).toFixed(2)}});
 if(rigSend(ops)){st.micSel=id;st.hint=null;st.note='<b>Mic '+(n+1)+' added</b> '+(g.spot?'at the captured spot, a cardioid facing the stage. Turn it with [ and ]':'where the main pair stands, a cardioid facing the stage. Drag it')+', or set it below.'+(cost?' It '+cost:'');}}
/* ---- ready-made arrays: the usual stereo pairs and rigs, in a group of their own in Main mix
   (so they cost no CPU until the group is given a lane), centred on the main pair. Each mic is
   [across offset m, depth offset m (+ away from the stage), aim degrees (+ to the right),
   pattern, pan]. Generic names only, never a maker's. ---- */
var MIC_ARRAYS=[
 ['spaced','Spaced pair',[[-0.3,0,0,0,-1],[0.3,0,0,0,1]],'two omnis 60 cm apart'],
 ['near','Near-coincident pair',[[-0.085,0,-55,0.5,-1],[0.085,0,55,0.5,1]],'two cardioids 17 cm apart, 110 degrees between them'],
 ['xy','Coincident pair',[[0,0,-45,0.5,-1],[0,0,45,0.5,1]],'two cardioids at one point, 90 degrees between them'],
 ['eights','Crossed figure-eights',[[0,0,-45,1,-1],[0,0,45,1,1]],'two figure-eights at one point, 90 degrees between them'],
 ['tree','Tree',[[-1,0,-30,0,-1],[0,-1.5,0,0,0],[1,0,30,0,1]],'three omnis, the centre one 1.5 m nearer the stage'],
 ['room4','Room four',[[-1,0,-30,0.5,-1],[1,0,30,0.5,1],[-1.5,3,-150,0.5,-1],[1.5,3,150,0.5,1]],'a front pair and a pair 3 m behind facing the back of the room']];
/* omnis hear the same wherever they point, so an array of them is one mic where all stand at a captured spot */
function spotSame(sp,a){return atSpot(sp)&&a[2].every(function(m){return m[3]===0;});}
function rigNewArray(key){var a=null;MIC_ARRAYS.forEach(function(x){if(x[0]===key)a=x;});if(!a)return;var r=st.rig,g=roomGeom(st);
 if(r.groups.length>=RIG_MAX_GROUPS){st.hint=null;st.note='<b>That didn\u2019t change the mics.</b> A rig holds up to '+RIG_MAX_GROUPS+' groups.';return;}
 if(r.mics.length+a[2].length>RIG_MAX_MICS){st.hint=null;st.note='<b>That didn\u2019t change the mics.</b> A rig holds up to '+RIG_MAX_MICS+' mics.';return;}
 var gid=rigFreeId(r,'g'),ops=[{op:'add',group:{id:gid,name:a[1],role:'custom'}}],n=1,first=null;
 function nextId(){for(;;n++){var c='m'+n;if(!rigGroup(r,c)&&!rigMic(r,c)){n++;return c;}}}
 a[2].forEach(function(m,i){var id=nextId();if(!first)first=id;
  var x=clamp(g.main[0]+m[0],0.1,g.W-0.1),y=clamp(g.main[1]+m[1],0.1,g.D-0.1);
  ops.push({op:'add',mic:{id:id,group:gid,name:a[1]+(a[2].length===2?(i?' R':' L'):' '+(i+1)),anchor:{free:{x:+x.toFixed(2),y:+y.toFixed(2),z:+g.main[2].toFixed(2)}},aim:{az:m[2],el:0},pattern:m[3],pan:m[4]}});});
 if(rigSend(ops)){st.micGroup=gid;st.micSel=first;st.hint=null;st.note='<b>'+esc(a[1])+' added</b>: '+a[3]+(g.spot?'. Here they stand together at the captured spot, in Main mix.':', centred where the main pair stands, in Main mix.')+' Give its group a lane for its own level and mute.';}}

function rigNewGroup(){var r=st.rig,id=rigFreeId(r,'g'),used={},slot=null;r.groups.forEach(function(x){if(x.slot!=null)used[x.slot]=1;});
 for(var k=1;k<=RIG_SLOTS;k++)if(!used[k]){slot=k;break;}
 var op={op:'add',group:{id:id,name:'Group '+(slot!=null?slot:r.groups.length+1),role:'custom'}};if(slot!=null)op.group.slot=slot;
 if(rigSend([op])){st.micGroup=id;st.hint=null;st.note='<b>'+esc(op.group.name)+' added</b>'+(slot!=null?', playing through Group '+slot+forApp(': its level and mute are host parameters.','.'):'. All four lanes are taken, so it plays in Main mix.');}}

/* ---- undoing a removal: the last mic or group removed comes back as it was, until the rig
   changes some other way. A group gets its lane back only if no other group has taken it. ---- */
function micSpec(m){var o={id:m.id,group:m.group,anchor:rigCopy(m.anchor),aim:{az:+m.aim.az||0,el:+m.aim.el||0},pattern:m.pattern,pan:m.pan,delayMs:m.delayMs||0,polarity:!!m.polarity,solo:!!m.solo};
 if(m.name!=null)o.name=m.name;if(m.profile&&m.profile!=='pattern')o.profile=m.profile;return o;}
function rigUndoNow(){var u=st.rigUndo;if(!u)return;var r=st.rig,ops=[],lane='';
 if(u.group){var g=rigCopy(u.group),taken=g.slot!=null&&r.groups.some(function(x){return x.slot===g.slot;});
  if(taken){lane=' Group '+g.slot+' is now played by another group, so it plays in Main mix.';g.slot=null;}
  var spec={id:g.id,name:g.name,role:g.role,closeFar:g.closeFar||'neutral'};if(g.output==='own')spec.output='own';if(g.slot!=null)spec.slot=g.slot;ops.push({op:'add',group:spec});}
 u.mics.forEach(function(m){ops.push({op:'add',mic:micSpec(m)});});
 if(rigSend(ops)){st.micSel=u.mics.length?u.mics[0].id:st.micSel;if(u.group)st.micGroup=u.group.id;st.hint=null;st.note='<b>'+esc(u.label)+' is back.</b>'+lane;}}
function undoRow(s){var u=s.rigUndo;if(!u)return '';
 return '<div class="rg-undo" role="status"><span>'+esc(u.label)+' removed'+(u.group&&u.mics.length?', with '+u.mics.length+(u.mics.length===1?' mic':' mics'):'')+'.</span><button class="rg-b" data-act="rigundo" data-fid="rig-undo">Undo</button></div>';}

/* data-act buttons of the window; true when handled */
function rigAct(a,v){var r=st.rig,m=v!=null?rigMic(r,v):null;
 switch(a){
  case 'mics':st.mics=!st.mics;st.browse=false;st.hint=null;if(st.mics&&!rigMic(r,st.micSel))st.micSel=r.mics.length?r.mics[0].id:null;if(!st.mics){spotsWanted(null);st.rigUndo=null;}return true;
  case 'spotget':if(st.spots&&rigEnv.JUCE)rigEnv.JUCE.emitEvent('spotDownload',{room:st.spots.room,spot:v});return true;
  case 'micadd':rigNewMic();return true;
  case 'rigundo':rigUndoNow();return true;
  case 'grpadd':rigNewGroup();return true;
  case 'micpick':st.micSel=v;st.micGroup=m?m.group:null;st.hint=null;return true;
  case 'micsolo':if(m)rigSend([{op:'set',id:v,fields:{solo:!m.solo}}]);return true;
  case 'micinvert':if(m)rigSend([{op:'set',id:v,fields:{polarity:!m.polarity}}]);return true;
  case 'micremove':if(m){var nm=micLabel(r,m),i=r.mics.indexOf(m),keep={label:nm,mics:[rigCopy(m)]};if(rigSend([{op:'remove',id:v}])){st.rigUndo=keep;var nx=st.rig.mics[Math.min(i,st.rig.mics.length-1)];st.micSel=nx?nx.id:null;st.hint=null;st.note='<b>'+esc(nm)+' removed.</b>';}}return true;
  case 'grpout':var go=rigGroup(r,v);if(go&&go.slot!=null){var on=go.output!=='own',nm3=esc(groupName(go)),ch=groupOut(st,go.slot);
   if(rigSend([{op:'set',id:v,fields:{output:on?'own':'main'}}])){st.hint=null;
    st.note=!on?'<b>'+nm3+' plays in the main mix again.</b>':ch?'<b>'+nm3+' now plays on its own output</b>, channels '+esc(ch)+' (Mic group '+go.slot+'), and no longer in the main mix.':
     '<b>'+nm3+' will play on its own output</b> once your DAW turns on Drenched\u2019s Mic group '+go.slot+' output. Until then it stays in the main mix.';}}return true;
  case 'grpremove':var g=rigGroup(r,v);if(g){var nm2=groupName(g),keep2={label:nm2,group:rigCopy(g),mics:rigCopy(r.mics.filter(function(x){return x.group===v;}))};if(rigSend([{op:'remove',id:v}])){st.rigUndo=keep2;if(!rigMic(st.rig,st.micSel))st.micSel=st.rig.mics.length?st.rig.mics[0].id:null;st.hint=null;st.note='<b>'+esc(nm2)+' removed</b>, with its mics.';}}return true;}
 return false;}

/* "L30", "R 20", "C", "-30" or "30" (right) as a pan from -1 to 1 */
function typedPan(raw){var t=String(raw).trim().toUpperCase();if(/^C/.test(t)||t==='0')return 0;var n=rigEnv.typed(t);if(!n.length)return null;var v=Math.abs(n[0])/100;
 return clamp(/L/.test(t)||n[0]<0?-v:v,-1,1);}

/* fields and menus of the window (data-rig); true when handled */
function rigChange(t){var k=t.getAttribute&&t.getAttribute('data-rig');if(!k)return false;var r=st.rig,v=t.value;
 if(k==='array'){t.value='';if(v)rigNewArray(v);rigEnv.render();rigEnv.sync();return true;}
 if(k==='spot'){if(st.spots){st.spots.chosen=v;if(rigEnv.JUCE)rigEnv.JUCE.emitEvent('spotChoose',{room:st.spots.room,spot:v});}rigEnv.render();rigEnv.sync();return true;}
 if(k==='slot'||k==='side'){var gid=t.getAttribute('data-g');var lc=k==='slot'&&v!==''&&st.rig.mics.some(function(m){return m.group===gid;})?laneCost(st,st.rig,+v):'';st.note=null;if(k==='slot'){if(rigSend([{op:'assignGroup',group:gid,slot:v===''?null:+v}])&&lc)st.note='<b>Group '+v+' now plays this group.</b> It '+lc;}else rigSend([{op:'set',id:gid,fields:{closeFar:v}}]);rigEnv.render();rigEnv.sync();return true;}
 var id=t.getAttribute('data-v'),m=rigMic(r,id);if(!m){rigEnv.render();return true;}
 var nums=rigEnv.typed(v),num=nums.length?nums[nums.length-1]:null,g=roomGeom(st),w=micWhere(m,g);
 if(k==='name')rigSend([{op:'set',id:id,fields:{name:v.trim()||micLabel(r,m)}}]);
 else if(k==='group')rigSend([{op:'set',id:id,fields:{group:v}}]);
 else if(k==='pattern'&&isFinite(+v))rigSend([{op:'set',id:id,fields:{pattern:+v}}]);
 else if((k==='x'||k==='y'||k==='z')&&num!=null){var at={x:w[0],y:w[1],z:w[2]},lim={x:g.W,y:g.D,z:g.H};at[k]=clamp(num,0,lim[k]);rigSend([{op:'move',id:id,anchor:{free:{x:+at.x.toFixed(2),y:+at.y.toFixed(2),z:+at.z.toFixed(2)}}}]);}
 else if((k==='az'||k==='el')&&num!=null){var aim={};aim[k]=num;rigSend([{op:'move',id:id,aim:aim}]);}
 else if(k==='pan'){var p=typedPan(v);if(p!=null)rigSend([{op:'set',id:id,fields:{pan:p}}]);}
 else if(k==='delay'&&num!=null)rigSend([{op:'set',id:id,fields:{delayMs:clamp(num,0,50)}}]);
 st.note=null;rigEnv.render();rigEnv.sync();return true;}

/* A mic on the plan follows the pointer; the plugin hears where it is about ten times a second,
   and once more where it is let go. */
function rigPoint(sv,e){var rc=sv.getBoundingClientRect(),k=PLAN_W/rc.width,px=(e.clientX-rc.left)*k,py=(e.clientY-rc.top)*k,g=roomGeom(st),pm=planMap(g);
 return [clamp(g.W-(py-pm.oy)/pm.sc,0,g.W),clamp((px-pm.ox)/pm.sc,0,g.D)];}
function rigDown(e){var mg=e.target.closest&&e.target.closest('.mg[data-mic]');if(!mg)return false;var id=mg.getAttribute('data-mic'),sv=mg.closest('svg[data-rp]'),m=rigMic(st.rig,id);if(!m||!sv)return false;
 st.micSel=id;st.micGroup=m.group;st.hint=null;if(!micsPlay(spOf(st))||atSpot(spOf(st))){rigEnv.render();return true;}
 var w=micWhere(m,roomGeom(st)),at=rigPoint(sv,e);rigDrag={id:id,sv:sv,dx:w[0]-at[0],dy:w[1]-at[1],z:w[2],sent:0,moved:false};
 rigSend([{op:'dragBegin',id:id}]);try{rigEnv.live.setPointerCapture(e.pointerId);}catch(_){}e.preventDefault();rigEnv.render();return true;}
function rigMoveTo(e,final){var d=rigDrag,sv=rigEnv.live.querySelector('svg[data-rp]')||d.sv,at=rigPoint(sv,e),gm=roomGeom(st),x=clamp(at[0]+d.dx,0,gm.W),y=clamp(at[1]+d.dy,0,gm.D),m=rigMic(st.rig,d.id);
 if(!m)return;m.anchor={free:{x:+x.toFixed(2),y:+y.toFixed(2),z:+d.z.toFixed(2)}};d.moved=true;var now=Date.now();
 if(final||now-d.sent>100){d.sent=now;rigSend([{op:'move',id:d.id,anchor:m.anchor}]);}rigEnv.schedule();}
function rigMove(e){if(!rigDrag)return false;rigMoveTo(e,false);return true;}
function rigUp(e){if(!rigDrag)return false;var d=rigDrag;if(d.moved&&e&&e.clientX!=null)rigMoveTo(e,true);rigDrag=null;rigSend([{op:'dragEnd',id:d.id}]);rigEnv.schedule();return true;}

/* Keys on a mic of the plan: arrows move it half a metre (Shift, 10 cm), [ and ] turn it 15
   degrees (Shift, 5), Delete removes it. True when handled. */
function rigKey(e){var t=e.target,mg=t.closest&&t.closest('.mg[data-mic]');if(!mg)return false;var id=mg.getAttribute('data-mic'),m=rigMic(st.rig,id);if(!m)return false;
 var g=roomGeom(st),w=micWhere(m,g),step=e.shiftKey?0.1:0.5,mv={ArrowLeft:[0,-1],ArrowRight:[0,1],ArrowUp:[1,0],ArrowDown:[-1,0]}[e.key],turn={'[':-1,']':1,'{':-1,'}':1}[e.key];
 st.micSel=id;
 if(mv){if(!micsPlay(spOf(st)))return false;if(g.spot){st.hint=null;st.note=SPOT_FIXED;e.preventDefault();rigEnv.render();var fs=rigEnv.live.querySelector('[data-fid="mic-'+id+'"]');if(fs)fs.focus({preventScroll:true,focusVisible:true});return true;}rigSend([{op:'move',id:id,anchor:{free:{x:+clamp(w[0]+mv[0]*step,0,g.W).toFixed(2),y:+clamp(w[1]+mv[1]*step,0,g.D).toFixed(2),z:+w[2].toFixed(2)}}}]);}
 else if(turn)rigSend([{op:'move',id:id,aim:{az:(+m.aim.az||0)+turn*(e.shiftKey?5:15)}}]);
 else if(e.key==='Delete'||e.key==='Backspace'){rigAct('micremove',id);e.preventDefault();rigEnv.render();rigEnv.sync();var nm=st.micSel?rigEnv.live.querySelector('[data-fid="mic-'+st.micSel+'"]'):rigEnv.live.querySelector('.rmd [data-act="micadd"]');if(nm)nm.focus({preventScroll:true,focusVisible:true});return true;}
 else if(e.key==='Enter'||e.key===' '){st.hint=null;}
 else return false;
 e.preventDefault();st.note=null;rigEnv.render();var f=rigEnv.live.querySelector('[data-fid="mic-'+id+'"]');if(f)f.focus({preventScroll:true,focusVisible:true});return true;}

/* After a redraw: the chosen mic's row is scrolled into the list once each time the choice
   changes, so a mic picked on the plan is never hidden under the inspector. */
var rigShownSel=null;
function rigAfterDraw(live){if(!st.mics){rigShownSel=null;return;}if(st.micSel===rigShownSel)return;rigShownSel=st.micSel;
 var row=live.querySelector('.rmd .rg-r.cur'),list=row&&row.closest('.rg-list');if(!row||!list)return;
 var rr=row.getBoundingClientRect(),lr=list.getBoundingClientRect(),a=rr.top-lr.top+list.scrollTop,b=a+rr.height;if(a<list.scrollTop)list.scrollTop=a;else if(b>list.scrollTop+list.clientHeight)list.scrollTop=b-list.clientHeight;}
