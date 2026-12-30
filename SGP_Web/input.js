'use strict';
// A single input snapshot drives the native menu, driving physics and Web Relay.
// Keep controls held by different fingers/keys separate, including rapid taps.
const KEYBOARD=0, TOUCH=1, GAMEPAD=2;
const bits={reset:1,pause:8,up:16,right:32,down:64,left:128,brake:256,gas:512,
            stunt:4096,back:8192,ok:16384,shift:16384,turbo:32768,camera:16,boost:32768|512};
const directions={KeyW:'up',ArrowUp:'up',KeyS:'down',ArrowDown:'down',
                  KeyA:'left',ArrowLeft:'left',KeyD:'right',ArrowRight:'right'};
const menuKeys={...directions,Enter:'ok',NumpadEnter:'ok',Space:'ok',KeyZ:'ok',
                KeyX:'back',Escape:'back',Backspace:'back'};
const raceKeys={...directions,KeyW:'gas',ArrowUp:'gas',KeyS:'brake',ArrowDown:'brake',
                KeyC:'camera',KeyR:'reset',Space:'turbo',ShiftLeft:'stunt',ShiftRight:'stunt',
                KeyZ:'shift',KeyX:'back',Enter:'pause',NumpadEnter:'pause',Escape:'back'};
const padBits=[bits.ok,bits.back,bits.turbo,bits.stunt,bits.brake,bits.gas,bits.brake,bits.gas,
               bits.reset,bits.pause,0,0,bits.up,bits.down,bits.left,bits.right];
const coarse=matchMedia('(pointer:coarse)');
const held=new Map(), fingers=new Map(), gestures=new Map();
let driving=false, racing=false, paused=false, manual=false, online=false, split=false, enteringName=false;
let taps=0, lastPad=0, stickEngaged=false, padAvailable=true, lastScroll=0, lastPointer=coarse.matches?TOUCH:KEYBOARD;
Module.inputMode=lastPointer;
Module.characters=[];
Module.pointerTap=Module.pointerHover=null;
const controls=byId('touch');
const buttons=Array.from(controls.querySelectorAll('button'));
const icon=(button,id)=>button.querySelector('use').setAttribute('href','#'+id);

function refreshInput(){
  const mode=Module.inputMode, touch=mode===TOUCH, pad=mode===GAMEPAD;
  document.documentElement.dataset.input=['keyboard','touch','gamepad'][mode];
  document.documentElement.dataset.scene=driving?'drive':paused?'pause':'menu';
  controls.hidden=!touch||!ready||gameOver;
  byId('navigation').hidden=driving;
  byId('driving').hidden=!driving;
  controls.querySelector('[data-key=shift]').hidden=!manual;
  controls.querySelector('[data-key=camera]').hidden=split;
  const pause=controls.querySelector('[data-key=pause]');
  icon(pause,online?'exit':'pauseIcon');
  pause.setAttribute('aria-label',online?'Hold to leave the race':'Pause');
  pause.classList.toggle('leave',online);
  byId('menuBar').hidden=racing;
  byId('raceBar').hidden=!racing;
  icon(byId('help'),pad?'pad':touch?'finger':'keyboard');

  const instruction=pad?[
    ['Menu','Left stick or D-pad'],['Confirm / Back','A / B'],
    ['Steer','Left stick'],['Gas / Brake','RT / LT'],['Turbo / Stunt','X / Y'],
    ['Shift gear','A'],['Camera / Reset','D-pad up / View'],['Pause offline','Start']
  ]:touch?[
    ['Menu','Tap or use arrows'],['Confirm','OK'],['Steer','Arrows on the left'],
    ['Gas / Brake','Pedals on the right'],['Turbo','Also accelerates'],['Stunt','Tap at the ramp edge'],
    ['Camera / Reset','Top buttons']
  ]:[
    ['Menu','Arrows or WASD'],['Confirm','Enter, Space or Z'],['Back','Esc or right-click'],
    ['Gas / Brake','W / S or ↑ / ↓'],['Steer','A / D or ← / →'],['Turbo / Stunt','Space / Shift'],
    ['Shift gear','Z'],['Camera / Reset','C / R'],['Pause offline','Esc or Enter'],
    ['Mute / Fullscreen','M / F']
  ];
  const tips=[
    touch?'Swipe to navigate menus. Slide between the steering arrows to change direction.':
      pad?'Press an arrow key to see keyboard controls.':'Click a menu item to select it or scroll with the mouse wheel. Type your initials with the keyboard.',
    'In the air, use gas and brake to tilt the car. Steer to spin.',
    'In manual mode, press the shift button while holding the gas to shift up. Release the gas first to shift down.',
    'To leave an online race, hold '+(touch?'the exit button':pad?'Start':'Enter')+' for one second.'
  ];
  byId('instructions').innerHTML='<dl>'+instruction.map(([a,b])=>'<dt>'+a+'</dt><dd>'+b+'</dd>').join('')+'</dl>'+tips.map(t=>'<p>'+t+'</p>').join('');
  let hints;
  if(pad) hints=driving?[['RT LT','Gas / Brake'],['Stick','Steer'],['X','Turbo'],['Y','Stunt'],['Start',online?'Hold to exit':'Pause']]:
    [['Stick','Navigate'],['A','OK'],['B','Back']];
  else if(driving) hints=[['W S','Gas / Brake'],['A D','Steer'],['Space','Turbo'],['Shift','Stunt'],
                           ...(manual?[['Z','Shift gear']]:[]),online?['Enter','Hold to exit']:['Esc','Pause']];
  else if(enteringName) hints=[['A–Z','Initials'],['Backspace','Delete'],['Enter','OK'],['Esc','Back']];
  else hints=[['↑ ↓ ← →','Navigate'],['Enter','OK'],['Esc','Back'],['LMB','Select']];
  const shortcuts=byId(racing?'raceBar':'menuBar');
  shortcuts.innerHTML=hints.map(([codes,label])=>
    '<span>'+codes.split(' ').map(k=>'<kbd>'+k+'</kbd>').join('')+' '+label+'</span>').join('');
  if(!driving&&mode===KEYBOARD){
    const actions={'↑':'up','↓':'down','←':'left','→':'right',Enter:'ok',Esc:'back'};
    for(const key of shortcuts.querySelectorAll('kbd')){
      const direction=actions[key.textContent];
      if(!direction)continue;
      const button=document.createElement('button');
      button.innerText=key.textContent;
      button.onclick=()=>{
        if(ready&&!gameOver&&!keys.open)taps|=bits[direction];
        canvas.focus({preventScroll:true});
      };
      key.replaceWith(button);
    }
  }
}

function press(id,bit){held.set(id,bit);taps|=bit}
function releaseFinger(id){
  const button=fingers.get(id);
  fingers.delete(id);held.delete(id);
  if(button&&![...fingers.values()].includes(button))button.classList.remove('held');
}
function clearButtons(){
  for(const id of fingers.keys())releaseFinger(id);
  taps=0;held.clear();gestures.clear();
  Module.pointerTap=Module.pointerHover=null;
  Module.characters.length=0;
}
function useMode(mode){
  if(mode!==GAMEPAD)lastPointer=mode;
  if(mode===Module.inputMode)return;
  clearButtons();Module.inputMode=mode;refreshInput();
}
Module.inRace=function(active){
  if(racing===active)return;
  clearButtons();
  racing=driving=active;
  manual=online=paused=split=enteringName=false;
  refreshInput();
};
Module.padState=function(state){
  const next=!!(state&1);
  if(next!==driving)clearButtons();
  driving=next;manual=!!(state&2);online=!!(state&4);paused=!!(state&8);split=!!(state&16);
  refreshInput();
};
Module.nameEntry=function(active){
  if(enteringName===active)return;
  clearButtons();enteringName=active;refreshInput();
};
function firstGamepad(){
  if(!padAvailable||!navigator.getGamepads)return null;
  try{return Array.from(navigator.getGamepads()).find(p=>p&&p.mapping==='standard')}
  catch{padAvailable=false;return null}
}
function readPad(){
  const pad=firstGamepad();
  let x=128,y=128,mask=0;
  if(pad){
    for(let i=0;i<padBits.length;i++)if(pad.buttons[i]?.pressed)mask|=padBits[i];
    const ax=pad.axes[0]||0,ay=pad.axes[1]||0;
    const deflected=Math.max(Math.abs(ax),Math.abs(ay))>.28;
    if((mask&~lastPad)||(deflected&&!stickEngaged))useMode(GAMEPAD);
    lastPad=mask;stickEngaged=deflected;
    if(Module.inputMode===GAMEPAD){
      x=Math.round(127.5*(1+ax));y=Math.round(127.5*(1+ay));
    }else mask=0;
  }else{
    lastPad=0;stickEngaged=false;
    if(Module.inputMode===GAMEPAD)useMode(lastPointer);
  }
  if(keys.open||gameOver||document.hidden)return 0x80800000;
  mask|=taps;taps=0;
  for(const bit of held.values())mask|=bit;
  return mask|(x<<16)|(y<<24);
}
Module.readPad=readPad;
window.addEventListener('gamepadconnected',e=>{if(e.gamepad.mapping==='standard')useMode(GAMEPAD)});
window.addEventListener('gamepaddisconnected',()=>{if(Module.inputMode===GAMEPAD&&!firstGamepad())useMode(lastPointer)});
window.addEventListener('blur',clearButtons);
document.addEventListener('visibilitychange',clearButtons);
window.addEventListener('orientationchange',clearButtons);
window.addEventListener('keydown',e=>{
  if(e.ctrlKey||e.altKey||e.metaKey||keys.open||gameOver||e.target===resolution)return;
  if(e.target instanceof HTMLButtonElement&&['Enter','Space'].includes(e.code))return;
  if(!e.repeat)resumeAudio();
  const letter=enteringName&&/^Key[A-Z]$/.test(e.code);
  const edit=enteringName&&(letter||e.code==='Backspace');
  if(!edit&&!e.repeat&&(e.code==='KeyF'||e.code==='KeyM')){
    if(e.code==='KeyF')full();else sound();
    return;
  }
  const action=(driving?raceKeys:menuKeys)[e.code];
  if(!edit&&!action)return;
  e.preventDefault();
  if(!ready||e.repeat)return;
  useMode(KEYBOARD);
  Module.pointerHover=Module.pointerTap=null;
  if(edit){
    if(Module.characters.length<12)Module.characters.push(letter?e.code.charCodeAt(3):8);
  }else press(e.code,bits[action]);
});
window.addEventListener('keyup',e=>held.delete(e.code));
window.addEventListener('pointerdown',resumeAudio);
for(const button of buttons){
  button.addEventListener('pointerdown',e=>{
    if(gameOver||!ready||keys.open)return;
    e.preventDefault();button.setPointerCapture(e.pointerId);
    button.classList.add('held');fingers.set(e.pointerId,button);
    press(e.pointerId,bits[button.dataset.key]);
  });
  button.addEventListener('pointermove',e=>{
    const id=e.pointerId,old=fingers.get(id);
    if(!old||!driving)return;
    const hit=document.elementFromPoint(e.clientX,e.clientY)?.closest('button[data-key]');
    if(!hit||hit===old)return;
    const group=old.closest('.steer')?'.steer':old.closest('.pedals,.actions')?'.pedals,.actions':null;
    if(!group||!hit.closest(group))return;
    releaseFinger(id);fingers.set(id,hit);hit.classList.add('held');press(id,bits[hit.dataset.key]);
  });
  for(const name of ['pointerup','pointercancel','lostpointercapture'])button.addEventListener(name,e=>releaseFinger(e.pointerId));
}
function point(e){
  const box=canvas.getBoundingClientRect();
  const k=Math.min(box.width/960,box.height/544);
  const x=.5+(e.clientX-box.left-box.width/2)/(960*k);
  const y=.5+(e.clientY-box.top-box.height/2)/(544*k);
  return x>=0&&x<=1&&y>=0&&y<=1?{x,y}:null;
}
canvas.addEventListener('pointerdown',e=>{
  if(!ready||gameOver||keys.open)return;
  const where=point(e);
  e.preventDefault();canvas.focus({preventScroll:true});
  useMode(e.pointerType==='mouse'?KEYBOARD:TOUCH);
  if(driving)return;
  if(e.button===2){taps|=bits.back;return}
  if(e.button!==0||!e.isPrimary)return;
  canvas.setPointerCapture(e.pointerId);
  // Switching input devices can immediately change the canvas layout.
  gestures.set(e.pointerId,[e.clientX,e.clientY,where]);
});
canvas.addEventListener('pointermove',e=>{
  if(!driving&&e.pointerType==='mouse'&&Module.inputMode===KEYBOARD&&!keys.open)Module.pointerHover=point(e);
});
canvas.addEventListener('pointerleave',()=>Module.pointerHover=null);
canvas.addEventListener('pointercancel',e=>gestures.delete(e.pointerId));
canvas.addEventListener('pointerup',e=>{
  const origin=gestures.get(e.pointerId);
  gestures.delete(e.pointerId);
  if(!origin||driving||keys.open)return;
  const dx=e.clientX-origin[0],dy=e.clientY-origin[1];
  if(Math.max(Math.abs(dx),Math.abs(dy))>24){
    const action=Math.abs(dx)>Math.abs(dy)?(dx>0?'right':'left'):(dy>0?'down':'up');
    taps|=bits[action];Module.pointerHover=null;
  }else Module.pointerTap=origin[2];
});
canvas.addEventListener('wheel',e=>{
  if(driving||!ready||gameOver||keys.open||e.ctrlKey)return;
  e.preventDefault();useMode(KEYBOARD);
  if(e.timeStamp-lastScroll<110)return;
  lastScroll=e.timeStamp;
  Module.pointerHover=null;
  const horizontal=e.shiftKey||Math.abs(e.deltaX)>Math.abs(e.deltaY);
  const delta=e.deltaX||e.deltaY;
  if(delta)taps|=horizontal?(delta>0?bits.right:bits.left):(delta>0?bits.down:bits.up);
},{passive:false});
if(firstGamepad())Module.inputMode=GAMEPAD;
refreshInput();
