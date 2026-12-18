#pragma once
namespace clipper::native {
inline constexpr char tonePanel[] = R"HTML(<!doctype html>
<html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Full Stack · Clipper</title>
<style>
*{box-sizing:border-box}body{margin:0;background:#171615;color:#f8efe0;font:17px/1.5 system-ui}
main{margin:6vh auto;width:min(92%,620px);padding:24px;border-radius:16px;background:#262420}
header{background:linear-gradient(120deg,#dbc296,#f0deb5,#c4a477);padding:10px 18px;color:#201a14;border-radius:6px;font:bold italic 28px Georgia}
strong{float:right;font:16px system-ui;line-height:32px}h1{font:36px Georgia;margin-bottom:0}
button,input{font:inherit;border:0;padding:12px;border-radius:6px;margin:4px 0;max-width:100%}
button{cursor:pointer;background:#74cfb8;color:#161512;font-weight:bold}button:disabled{opacity:.5;cursor:default}
input{background:#171615;color:white;width:100%;accent-color:#74cfb8}
#heavy{background:#ff8052}#clean{background:#efb775}fieldset{border:0;padding:0;margin:18px 0}
#status{color:#efb775}small{color:#c3b8aa}output{float:right}
</style>
<main><header>Full Stack <strong>CLIPPER</strong></header>
<h1>Try a tone</h1><p>Turn your monitors down first. These presets change the rig in your running copy of Clipper.</p>
<form><label>Session key from Clipper’s Bridge menu<input type="password" autocomplete="off" required maxlength="32" id="key"></label>
<button>Connect</button></form>
<p id="status" role="status">Waiting for pairing</p>
<fieldset disabled><button id="heavy">Paranoid</button> <button id="clean">Downtown</button> <button id="undo">Undo</button>
<p><label>Treble <output></output><input id="treble" type="range" min="0" max="100"></label></p>
<button id="refresh">Refresh rig</button></fieldset>
<small>Paranoid pairs an SD drive with a British stack. Downtown is bright and clean. Both are starting points. Switch off Bridge in Clipper to end the session.</small></main>
<script>
const $=s=>document.querySelector(s)
let key=''
async function send(path){
 $('fieldset').disabled=true
 try{
  const res=await fetch('/v1/'+path,{method:'POST',headers:{Authorization:'Bearer '+key}})
  if(!res.ok)throw Error(res.status===403?'Check your session key.':'Command rejected. Reconnect to read the current rig.')
  const rig=await res.json()
  const cabinet=['Clean 2×12','Brit 4×12','Custom IR','Orange 4×12','Tweed 1×8'][rig.cabinet]
  $('#status').textContent='Connected · '+rig.amp+' · '+cabinet+' · '+rig.chain.length+(rig.chain.length===1?' pedal':' pedals')
  $('#undo').disabled=!rig.canUndo
  $('#treble').value=Math.round(100*rig.settings.treble)
  $('output').textContent=$('#treble').value
  $('fieldset').disabled=false
  $('form').hidden=true
 }catch(e){
  $('form').hidden=false
  $('#status').textContent=e instanceof TypeError?'Connection lost. Check Bridge in Clipper.':e.message
 }
}
$('form').onsubmit=e=>{e.preventDefault();key=$('#key').value.trim();$('#key').value='';send('state')}
$('#heavy').onclick=()=>send('preset/paranoid')
$('#clean').onclick=()=>send('preset/downtown')
$('#undo').onclick=()=>send('undo')
$('#refresh').onclick=()=>send('state')
$('#treble').oninput=e=>$('output').textContent=e.target.value
$('#treble').onchange=e=>send('set/treble/'+e.target.value)
</script></html>)HTML";
}
