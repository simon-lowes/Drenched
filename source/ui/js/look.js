/* Drenched look around: a recorded room seen from inside, all the way round (app.js opens it).
   The pictures are real photographs. AROUND in engine.js says which rooms have one and whose they
   are; each is a strip in which every degree is as wide as the next. The view is what a lens would
   see of that strip: drawn with WebGL, or, where a web view gives none, the strip itself sliding by.
   It only looks: turning the view does not turn the sound.

   Angles are degrees: y (yaw) to the right of the strip's middle, p (pitch) up, z the degrees the
   view is wide. Keep this file ASCII. */
'use strict';

var LOOK_W=1118,LOOK_H=540,LOOK_NEAR=40,LOOK_FAR=100,LOOK_USUAL=85,LOOK_RAD=Math.PI/180;
var lookGl=null,lookPic=null,lookFlat=false,lookPx={w:LOOK_W,h:LOOK_H};
var lookGoal=null,lookDrag=null,lookRaf=0,lookThen=0,lookRest=0,lookSlow=false,lookTimed=0,lookUsed=false,lookPinched=0;

/* ---- what can be shown: a view never runs past the strip's edges ---- */
function lookTall(z){return 2*Math.atan(Math.tan(z*LOOK_RAD/2)*LOOK_H/LOOK_W)/LOOK_RAD;}
function lookFar(a){return Math.min(LOOK_FAR,Math.floor(2*Math.atan(Math.tan(Math.min(a.up+a.low,160)*LOOK_RAD/2)*LOOK_W/LOOK_H)/LOOK_RAD));}
/* how far the middle of the view can turn to either side, on a strip that has ends */
function lookSide(a,p,z){var fx=Math.tan(z*LOOK_RAD/2),fy=fx*LOOK_H/LOOK_W,q=p*LOOK_RAD;return Math.max(0,a.wide/2-Math.atan2(fx,Math.cos(q)-fy*Math.abs(Math.sin(q)))/LOOK_RAD);}
function lookKeep(v,a){v.z=clamp(v.z,LOOK_NEAR,lookFar(a));var h=lookTall(v.z)/2;
 v.p=clamp(v.p,h-a.low,a.up>=90?80:a.up-h);
 if(a.wide<360){var m=lookSide(a,v.p,v.z);v.y=clamp(v.y,-m,m);}return v;}
/* the same direction between -180 and 180 */
function lookWrap(y){return ((y+180)%360+360)%360-180;}

/* ---- the window ---- */
function lookSays(L){var a=AROUND[L.k],d=Math.round(lookWrap(L.y-a.at)),p=Math.round(L.p),n=Math.abs(d);
 return (n<3?'Facing the '+a.front:n>177?'Facing away from the '+a.front:n+' degrees '+(d>0?'right':'left')+' of the '+a.front)+(Math.abs(p)<3?'':', '+Math.abs(p)+' degrees '+(p>0?'up':'down'));}
function lookAria(L){var a=AROUND[L.k],m=a.wide<360?Math.round(lookSide(a,L.p,L.z)):180;
 return {'aria-valuemin':-m,'aria-valuemax':m,'aria-valuenow':clamp(Math.round(lookWrap(L.y)),-m,m),'aria-valuetext':lookSays(L)};}
function lookSector(r,from,to){var pt=function(d){var t=d*LOOK_RAD;return (r*Math.sin(t)).toFixed(2)+' '+(-r*Math.cos(t)).toFixed(2);};
 return pt(from)+'A'+r+' '+r+' 0 '+(to-from>180?1:0)+' 1 '+pt(to);}
function lookWedge(z){return 'M0 0L'+lookSector(19,-z/2,z/2)+'Z';}
function lookTurned(L){return 'rotate('+lookWrap(L.y-AROUND[L.k].at).toFixed(1)+')';}
/* Where the view points, seen from above: the dot at the top is the front, and the ring is as much of the room as the pictures show. */
function lookDial(L){var a=AROUND[L.k];
 return '<svg class="lk-d" width="64" height="64" viewBox="-32 -32 64 64" aria-hidden="true"><circle class="g" r="31"/>'+(a.wide<360?'<path class="r" d="M'+lookSector(23,-a.wide/2-a.at,a.wide/2-a.at)+'"/>':'<circle class="r" r="23"/>')+
  '<path class="w" d="'+lookWedge(L.z)+'" transform="'+lookTurned(L)+'"/><circle class="f" cy="-23" r="3.6"/></svg>';}
/* the strip as a background, for a web view without WebGL */
function lookFlatStyle(L){var a=AROUND[L.k],k=LOOK_W/L.z;
 return 'background-image:url(spaces/around/around-'+L.k+'.webp);background-size:'+(a.wide*k).toFixed(1)+'px '+((a.up+a.low)*k).toFixed(1)+'px;background-position:'+(LOOK_W/2-(lookWrap(L.y)+a.wide/2)*k).toFixed(1)+'px '+(LOOK_H/2-(a.up-L.p)*k).toFixed(1)+'px;background-repeat:'+(a.wide<360?'no-repeat':'repeat-x');}
function lookReady(L){return !!lookPic&&lookPic.k===L.k&&lookPic.state==='ready';}
function lookHTML(s){var L=s.look,a=AROUND[L.k],rooms=aroundRooms(s),here=lookSpace(L)===s.sp,plays=here&&listening(s),ar=lookAria(L),bad=lookPic&&lookPic.k===L.k&&lookPic.state==='bad';
 return '<div class="cap lkd" role="dialog" aria-modal="true" aria-labelledby="lk-h" tabindex="-1" data-fid="dlg-look"><div class="cbox"><div class="chd"><h2 id="lk-h">Look around</h2><button class="cx" data-act="look" aria-label="Close">Close</button></div>'+
  '<div class="lk-rooms" role="group" aria-label="Rooms">'+rooms.map(function(r){return '<button data-act="look" data-v="'+r.i+'" data-fid="lk-'+r.k+'" aria-pressed="'+(r.k===L.k)+'">'+esc(r.a.room)+'</button>';}).join('')+'</div>'+
  '<div class="lk-v'+(lookDrag?' drag':'')+'" data-fid="lk-view" tabindex="0" role="slider" aria-label="View of '+esc(a.room)+'"'+Object.keys(ar).map(function(k){return ' '+k+'="'+ar[k]+'"';}).join('')+'>'+
   '<canvas class="lk-c'+(!lookFlat&&lookReady(L)?' on':'')+'" width="'+lookPx.w+'" height="'+lookPx.h+'"></canvas>'+(lookFlat?'<div class="lk-f" style="'+lookFlatStyle(L)+'"></div>':'')+
   (bad?'<p class="lk-t bad">This view didn\u2019t load. Close the window and open it again.</p>':'<p class="lk-t'+(lookUsed||!(lookFlat||lookReady(L))?' off':'')+'" aria-hidden="true">Drag to look around, scroll to zoom</p>')+lookDial(L)+'</div>'+
  '<div class="cft"><p class="ct'+(L.msg?' bad':'')+'">'+(L.msg?esc(L.msg):(a.stood?'Seen from where the '+a.stood+' stood. ':'This picture stops short of all the way round. ')+'Photograph'+(a.wide<360||a.stood==='microphone'?'':'s')+' by '+esc(a.by)+', '+a.licence+', '+a.changes+'.')+'</p>'+
   '<button class="lk-b" data-act="lookfront">Face the '+a.front+'</button><span class="lk-z"><button class="lk-b" data-act="lookout" aria-label="Zoom out" aria-disabled="'+(L.z>=lookFar(a))+'">\u2212</button><button class="lk-b" data-act="lookin" aria-label="Zoom in" aria-disabled="'+(L.z<=LOOK_NEAR)+'">+</button></span>'+
   '<button class="cgo" data-act="lookplay" aria-pressed="'+plays+'" title="'+(plays?'Stop the test sound':here?'Play the test sound through this space':'Choose this space and play the test sound through it')+'">'+(plays?ICON.stop+'Stop':ICON.play+(here?'Hear it':'Choose and hear it'))+'</button></div></div></div>';}

/* ---- the picture ---- */
var LOOK_VERT='attribute vec2 a;varying vec2 q;void main(){q=a;gl_Position=vec4(a,0.,1.);}';
/* For each point of the view: where it lies in the strip, and the strip there, through a Catmull-Rom
   filter when fine, as the view is often larger than the strip. f: half the view's width and height at one unit's
   distance. t: cosine and sine of the pitch, and the yaw. s: the strip's width and up in radians, and pixels in a radian each way.
   n: the texture's size. w: 1 for a strip that goes all the way round. */
var LOOK_FRAG='#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n'+
 'uniform sampler2D m;uniform vec2 f;uniform vec3 t;uniform vec4 s;uniform vec2 n;uniform float w,fine;varying vec2 q;'+
 'vec3 at(vec2 p){return texture2D(m,p/n).rgb;}'+
 'void main(){vec2 v=q*f;vec3 d=vec3(v.x,v.y*t.x+t.y,t.x-v.y*t.y);'+
 'float o=atan(d.x,d.z)+t.z+s.x*.5;if(w>.5)o=mod(o,s.x);'+
 'vec2 p=vec2(o*s.z+4.,(s.y-atan(d.y,length(d.xz)))*s.w);'+
 'if(fine<.5){gl_FragColor=vec4(at(p),1.);return;}'+
 'vec2 c=floor(p-.5)+.5,x=p-c,a=x*(-.5+x*(1.-.5*x)),b=1.+x*x*(1.5*x-2.5),e=x*(.5+x*(2.-1.5*x)),g=x*x*(.5*x-.5),h=b+e,k=c+e/h;'+
 'vec3 r=(at(vec2(k.x,c.y-1.))*a.y+at(vec2(k.x,k.y))*h.y+at(vec2(k.x,c.y+2.))*g.y)*h.x'+
 '+(at(vec2(c.x-1.,c.y-1.))*a.y+at(vec2(c.x-1.,k.y))*h.y+at(vec2(c.x-1.,c.y+2.))*g.y)*a.x'+
 '+(at(vec2(c.x+2.,c.y-1.))*a.y+at(vec2(c.x+2.,k.y))*h.y+at(vec2(c.x+2.,c.y+2.))*g.y)*g.x;'+
 'gl_FragColor=vec4(clamp(r,0.,1.),1.);}';

/* WebGL on this canvas, or null where there is none. The canvas keeps what was drawn on it: WebKitGTK without
   hardware acceleration, as JUCE sets it up, paints the page from it later, and black where it is gone. */
function lookBegin(cv){var gl=null,pr,u={};
 try{gl=cv.getContext('webgl',{alpha:false,antialias:false,depth:false,stencil:false,preserveDrawingBuffer:true});}catch(_){}
 if(!gl)return null;
 pr=gl.createProgram();[[gl.VERTEX_SHADER,LOOK_VERT],[gl.FRAGMENT_SHADER,LOOK_FRAG]].forEach(function(x){var sh=gl.createShader(x[0]);gl.shaderSource(sh,x[1]);gl.compileShader(sh);gl.attachShader(pr,sh);gl.deleteShader(sh);});
 gl.bindAttribLocation(pr,0,'a');gl.linkProgram(pr);if(!gl.getProgramParameter(pr,gl.LINK_STATUS))return null;
 gl.useProgram(pr);['f','t','s','n','w','fine'].forEach(function(k){u[k]=gl.getUniformLocation(pr,k);});
 gl.bindBuffer(gl.ARRAY_BUFFER,gl.createBuffer());gl.bufferData(gl.ARRAY_BUFFER,new Float32Array([-1,-1,3,-1,-1,3]),gl.STATIC_DRAW);gl.enableVertexAttribArray(0);gl.vertexAttribPointer(0,2,gl.FLOAT,false,0,0);
 gl.bindTexture(gl.TEXTURE_2D,gl.createTexture());
 cv.addEventListener('webglcontextlost',function(e){e.preventDefault();if(lookGl&&lookGl.cv===cv){lookGl=null;lookFlat=true;rigEnv.schedule();}});
 return {cv:cv,gl:gl,u:u,k:null,w:0,h:0,drawn:''};}
/* The strip on the graphics card, with four more columns at each end: where it goes all the way round
   they repeat the other end, so that no seam shows. False when the web view won't hand the picture over. */
function lookGive(G,pic){var gl=G.gl,im=pic.img,w=im.naturalWidth,h=im.naturalHeight,a=AROUND[pic.k],most=gl.getParameter(gl.MAX_TEXTURE_SIZE)-8,src=im,k=Math.min(1,most/w,most/h),end=document.createElement('canvas'),c;
 try{if(k<1){src=document.createElement('canvas');src.width=w=Math.floor(w*k);src.height=h=Math.floor(h*k);src.getContext('2d').drawImage(im,0,0,w,h);}
  gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_WRAP_S,gl.CLAMP_TO_EDGE);gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_WRAP_T,gl.CLAMP_TO_EDGE);gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MIN_FILTER,gl.LINEAR);gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MAG_FILTER,gl.LINEAR);
  gl.pixelStorei(gl.UNPACK_ALIGNMENT,1);gl.texImage2D(gl.TEXTURE_2D,0,gl.RGB,w+8,h,0,gl.RGB,gl.UNSIGNED_BYTE,null);gl.texSubImage2D(gl.TEXTURE_2D,0,4,0,gl.RGB,gl.UNSIGNED_BYTE,src);
  end.width=4;end.height=h;c=end.getContext('2d');
  [[a.wide<360?0:w-4,0],[a.wide<360?w-4:0,w+4]].forEach(function(x){c.drawImage(src,x[0],0,4,h,0,0,4,h);gl.texSubImage2D(gl.TEXTURE_2D,0,x[1],0,gl.RGB,gl.UNSIGNED_BYTE,end);});
  if(gl.getError()!==gl.NO_ERROR)return false;}catch(_){return false;}
 G.k=pic.k;G.w=w;G.h=h;G.drawn='';return true;}
function lookDraw(G,L,fine){var gl=G.gl,u=G.u,a=AROUND[G.k],fx=Math.tan(L.z*LOOK_RAD/2),p=L.p*LOOK_RAD;
 gl.viewport(0,0,G.cv.width,G.cv.height);gl.uniform2f(u.f,fx,fx*LOOK_H/LOOK_W);gl.uniform3f(u.t,Math.cos(p),Math.sin(p),lookWrap(L.y)*LOOK_RAD);
 gl.uniform4f(u.s,a.wide*LOOK_RAD,a.up*LOOK_RAD,G.w/(a.wide*LOOK_RAD),G.h/((a.up+a.low)*LOOK_RAD));gl.uniform2f(u.n,G.w+8,G.h);gl.uniform1f(u.w,a.wide<360?0:1);gl.uniform1f(u.fine,fine?1:0);
 gl.drawArrays(gl.TRIANGLES,0,3);}

function lookLoad(k){if(lookPic&&lookPic.k===k)return;var pic=lookPic={k:k,img:new Image(),state:'loading'};
 pic.img.onload=function(){if(lookPic!==pic)return;pic.state='ready';lookThen=performance.now();rigEnv.schedule();};
 pic.img.onerror=function(){if(lookPic!==pic)return;pic.state='bad';rigEnv.schedule();};
 pic.img.src='spaces/around/around-'+k+'.webp';}
function lookFree(){cancelAnimationFrame(lookRaf);clearTimeout(lookRest);lookRaf=0;lookGoal=lookDrag=lookPic=null;var G=lookGl;lookGl=null;
 if(G){var x=G.gl.getExtension('WEBGL_lose_context');if(x)x.loseContext();}}

/* Brings the picture up to date with the page: called after every redraw and when the window is
   resized. It draws only when something changed. */
function lookFit(){var L=st.look;if(!L){if(lookGl||lookPic)lookFree();return;}
 var v=rigEnv.live.querySelector('.lk-v'),cv=v&&v.querySelector('.lk-c');if(!cv)return;
 lookLoad(L.k);
 if(!lookFlat&&(!lookGl||lookGl.cv!==cv)){lookGl=lookBegin(cv);if(!lookGl){lookFlat=true;rigEnv.schedule();return;}}
 if(!lookReady(L))return;
 if(!lookFlat&&lookGl.k!==L.k&&!lookGive(lookGl,lookPic)){lookGl=null;lookFlat=true;rigEnv.schedule();return;}
 if(L.open){/* the room comes in with a short turn, which says that it can be turned */L.open=false;var g=lookKeep({y:L.y,p:L.p,z:L.z},AROUND[L.k]);
  if(!rigEnv.still()){L.y=g.y-28;lookKeep(L,AROUND[L.k]);lookGo(g,300);}}
 lookPaint();}
/* Draws the view as it stands. A slow graphics card gets a quarter of the points while the view
   moves, and all of them once it rests. */
function lookPaint(){var L=st.look,v=L&&rigEnv.live.querySelector('.lk-v'),a=L&&AROUND[L.k],G=lookGl;if(!v||!lookReady(L))return;
 var moving=!!(lookDrag||lookGoal||lookRest),rough=lookSlow&&moving;
 if(lookFlat){var f=v.querySelector('.lk-f');if(f)f.setAttribute('style',lookFlatStyle(L));}
 else if(G&&G.k===L.k){var wide=Math.min(2400,Math.round(v.getBoundingClientRect().width*Math.max(2,window.devicePixelRatio||1)))*(rough?0.5:1);wide=Math.max(64,Math.round(wide));
  var tall=Math.round(wide*LOOK_H/LOOK_W),sig=[wide,L.y.toFixed(3),L.p.toFixed(3),L.z.toFixed(3),rough].join();
  if(sig!==G.drawn){if(G.cv.width!==wide||G.cv.height!==tall){lookPx={w:wide,h:tall};G.cv.width=wide;G.cv.height=tall;}
   var t=performance.now();lookDraw(G,L,!rough);G.drawn=sig;
   // the first few are timed (reading a point back waits for the drawing), leaving out the very first, which sets everything up
   if(lookTimed<6){G.gl.readPixels(0,0,1,1,G.gl.RGBA,G.gl.UNSIGNED_BYTE,new Uint8Array(4));t=performance.now()-t;if(lookTimed++&&!rough&&t>24)lookSlow=true;}}}
 var ar=lookAria(L),w=v.querySelector('.lk-d .w'),out=rigEnv.live.querySelector('[data-act="lookout"]'),into=rigEnv.live.querySelector('[data-act="lookin"]');
 Object.keys(ar).forEach(function(k){if(v.getAttribute(k)!==String(ar[k]))v.setAttribute(k,ar[k]);});
 if(w){w.setAttribute('d',lookWedge(L.z));w.setAttribute('transform',lookTurned(L));}
 if(out)out.setAttribute('aria-disabled',String(L.z>=lookFar(a)));if(into)into.setAttribute('aria-disabled',String(L.z<=LOOK_NEAR));}

/* ---- moving: every way of turning sets a goal, and the view goes there quickly at first and then
   gently (tau, in ms). A drag moves the view itself, and let go, it glides on. ---- */
function lookGo(g,tau){var L=st.look,a=AROUND[L.k];lookKeep(g,a);g.tau=tau;
 if(rigEnv.still()){L.y=g.y;L.p=g.p;L.z=g.z;lookSettle();return;}
 lookGoal=g;clearTimeout(lookRest);lookRest=0;if(!lookRaf){lookThen=performance.now();lookRaf=requestAnimationFrame(lookFrame);}}
/* from where it is going, or where it is */
function lookAim(){var L=st.look,g=lookGoal||L;return {y:g.y,p:g.p,z:g.z};}
function lookSettle(){var L=st.look;lookGoal=null;L.y=lookWrap(L.y);clearTimeout(lookRest);lookRest=lookSlow?setTimeout(function(){lookRest=0;lookPaint();},140):0;lookPaint();}
function lookFrame(now){lookRaf=0;var L=st.look,g=lookGoal;if(!L)return;
 if(g){var f=1-Math.exp(-clamp(now-lookThen,1,64)/g.tau);L.y+=(g.y-L.y)*f;L.p+=(g.p-L.p)*f;L.z+=(g.z-L.z)*f;lookKeep(L,AROUND[L.k]);
  if(Math.abs(g.y-L.y)+Math.abs(g.p-L.p)+Math.abs(g.z-L.z)<0.04){L.y=g.y;L.p=g.p;L.z=g.z;lookSettle();return;}}
 lookThen=now;lookPaint();if(lookGoal&&!lookRaf)lookRaf=requestAnimationFrame(lookFrame);}
/* the first turn, zoom or key takes the hint away */
function lookKnown(){if(lookUsed)return;lookUsed=true;rigEnv.schedule();}

/* ---- the mouse, the wheel and the keyboard: each true when it was for the view ---- */
function lookOver(e){var v=st.look&&e.target.closest&&e.target.closest('.lk-v');return v&&!v.closest('[inert]')?v:null;}
function lookDown(e){var v=lookOver(e);if(!v)return false;lookGoal=null;clearTimeout(lookRest);lookRest=0;
 lookDrag={x:e.clientX,y:e.clientY,t:performance.now(),w:v.getBoundingClientRect().width,vy:0,vp:0};v.classList.add('drag');
 try{rigEnv.live.setPointerCapture(e.pointerId);}catch(_){}e.preventDefault();return true;}
function lookMove(e){var d=lookDrag,L=st.look;if(!d)return false;if(!L){lookDrag=null;return false;}
 var now=performance.now(),dt=Math.max(1,now-d.t),k=2*Math.tan(L.z*LOOK_RAD/2)/d.w/LOOK_RAD,dy=-(e.clientX-d.x)*k/Math.max(0.35,Math.cos(L.p*LOOK_RAD)),dp=(e.clientY-d.y)*k;
 if(!dy&&!dp)return true;
 L.y+=dy;L.p+=dp;lookKeep(L,AROUND[L.k]);d.x=e.clientX;d.y=e.clientY;d.t=now;var m=Math.min(1,dt/40);d.vy+=(dy/dt-d.vy)*m;d.vp+=(dp/dt-d.vp)*m;
 if(!lookRaf)lookRaf=requestAnimationFrame(lookFrame);lookKnown();return true;}
function lookUp(){var d=lookDrag,L=st.look;if(!d)return false;lookDrag=null;var v=rigEnv.live.querySelector('.lk-v');if(v)v.classList.remove('drag');if(!L)return true;
 // still moving when let go: it glides to a stop
 if(performance.now()-d.t<60&&Math.abs(d.vy)+Math.abs(d.vp)>0.02&&!rigEnv.still())lookGo({y:L.y+clamp(d.vy*280,-150,150),p:L.p+clamp(d.vp*280,-60,60),z:L.z},280);else lookSettle();
 return true;}
/* A wheel or two fingers up and down zoom, two fingers sideways turn, and a pinch (which comes as a wheel with Ctrl) zooms. */
function lookWheel(e){if(!lookOver(e))return false;e.preventDefault();if(lookDrag)return true;var g=lookAim(),n=e.deltaMode===1?40:e.deltaMode===2?800:1;
 if(!e.ctrlKey&&!e.shiftKey&&Math.abs(e.deltaX)>Math.abs(e.deltaY))g.y+=e.deltaX*n*g.z/LOOK_W;
 else g.z*=Math.exp(e.ctrlKey?clamp(e.deltaY*n,-60,60)*0.01:-clamp(rigEnv.turn(e),-300,300)*0.0012);
 lookGo(g,70);lookKnown();return true;}
/* A pinch on a Mac's trackpad comes as gesture events of WebKit's own, with how far the fingers have gone apart since it began. */
function lookPinch(e){if(!lookOver(e))return;e.preventDefault();var g=lookAim();if(e.type==='gesturestart')lookPinched=g.z;else if(lookPinched&&e.scale>0){g.z=lookPinched/e.scale;lookGo(g,50);lookKnown();}if(e.type==='gestureend')lookPinched=0;}
function lookKey(e){var L=st.look,t=e.target;if(!L||!t.closest||!t.closest('.lkd'))return false;
 var by=e.shiftKey?1:6,turn={ArrowLeft:[-by,0],ArrowRight:[by,0],ArrowUp:[0,by],ArrowDown:[0,-by]}[e.key],zoom={'+':-1,'=':-1,'-':1,'_':1}[e.key],g=lookAim();
 if(turn){g.y+=turn[0];g.p+=turn[1];}else if(zoom)g.z*=zoom<0?0.88:1/0.88;else if(e.key==='Home'){lookFront();e.preventDefault();return true;}else return false;
 e.preventDefault();lookGo(g,80);lookKnown();return true;}
function lookFront(){var L=st.look,a=AROUND[L.k];lookGo({y:L.y+lookWrap(a.at-L.y),p:0,z:L.z},210);}

/* ---- opening it, and its buttons. The room shown is kept as its picture's name and the id of one space
   of it, as the list of spaces can change while the window is open. ---- */
function lookSpace(L){return L&&L.id?spaceIndex(L.id):-1;}
function lookOpen(i){var rooms=aroundRooms(st),a=aroundOf(SPACES[i]),r=null;rooms.forEach(function(x){if(a&&x.a===a)r=x;});r=r||rooms[0];if(!r)return;
 var id=SPACES[a?i:r.i].id,was=st.look;if(was&&was.k===r.k){was.id=id;was.msg='';return;}
 lookGoal=lookDrag=null;st.look=lookKeep({k:r.k,id:id,y:r.a.at,p:0,z:was?was.z:LOOK_USUAL,msg:'',open:!was},r.a);}
function lookClose(){st.look=null;}
/* data-act buttons; true when handled. look: with a space's index that room, without one the room that
   plays (or the first with a view), and Close when it is open */
function lookAct(a,v){
 switch(a){
  case 'look':if(v!=null)lookOpen(+v);else if(st.look)lookClose();else lookOpen(st.sp);return true;
  case 'lookfront':if(st.look)lookFront();return true;
  case 'lookin':case 'lookout':if(st.look){var g=lookAim();g.z*=a==='lookin'?0.8:1.25;lookGo(g,110);lookKnown();}return true;
  case 'lookplay':var i=lookSpace(st.look);if(i>=0){st.look.msg='';rigEnv.play(i);}return true;}
 return false;}
