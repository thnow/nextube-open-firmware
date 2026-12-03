#pragma once
// Single-page web UI. Plain HTML/JS, no external resources (must also work on
// the setup AP without internet access).
#include <pgmspace.h>

static const char kIndexHtml[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="en"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Nextube</title>
<style>
:root{--bg:#121212;--card:#1e1e1e;--fg:#e8e8e8;--mut:#9a9a9a;--acc:#ff9f43;--err:#ff6b6b;--ok:#51cf66}
*{box-sizing:border-box}body{margin:0;font:15px/1.45 system-ui,sans-serif;background:var(--bg);color:var(--fg)}
main{max-width:640px;margin:auto;padding:16px}h1{font-size:22px;margin:4px 0 16px}h1 span{color:var(--acc)}
h2{font-size:16px;margin:0 0 12px}section{background:var(--card);border-radius:10px;padding:16px;margin-bottom:14px}
label{display:block;margin:10px 0 4px;color:var(--mut);font-size:13px}
input,select,button{font:inherit;color:inherit}input[type=text],input[type=password],select{width:100%;padding:9px;border-radius:7px;border:1px solid #3a3a3a;background:#151515}
input[type=range]{width:100%}input[type=color]{width:100%;height:38px;padding:2px;border:1px solid #3a3a3a;border-radius:7px;background:#151515}input[type=time]{width:100%;padding:8px;border-radius:7px;border:1px solid #3a3a3a;background:#151515;color:inherit}a{color:var(--acc)}button{background:var(--acc);color:#111;border:0;border-radius:7px;padding:9px 16px;margin-top:12px;cursor:pointer;font-weight:600}
button.sec{background:#333;color:var(--fg)}button:disabled{opacity:.5}
.row{display:flex;gap:10px;align-items:center}.row>*{flex:1}.msg{margin-top:10px;font-size:14px;min-height:1em}
.msg.err{color:var(--err)}.msg.ok{color:var(--ok)}.kv{display:grid;grid-template-columns:auto 1fr;gap:4px 14px;font-size:14px}
.kv div:nth-child(odd){color:var(--mut)}.banner{background:#3b2a12;border:1px solid var(--acc);border-radius:10px;padding:12px 16px;margin-bottom:14px}
ul.nets{list-style:none;padding:0;margin:8px 0 0}ul.nets li{padding:8px;border-radius:6px;cursor:pointer;display:flex;justify-content:space-between}
ul.nets li:hover{background:#2a2a2a}.hidden{display:none}small{color:var(--mut)}progress{width:100%;margin-top:10px}
</style></head><body><main>
<h1><span>Nextube</span> open firmware</h1>

<div id="setupBanner" class="banner hidden"><b>Setup mode.</b> You are connected through the Nextube's own Wi-Fi.
Set an admin password and choose your Wi-Fi network below.</div>

<section id="pwCard" class="hidden"><h2 id="pwTitle">Admin password</h2>
<div id="pwIntro"><small>Protects this page. User name: <b>admin</b>. At least 8 characters.</small></div>
<label>New password</label><input type="password" id="pw1" autocomplete="new-password">
<label>Repeat</label><input type="password" id="pw2" autocomplete="new-password">
<button id="pwSave">Save password</button><div class="msg" id="pwMsg"></div></section>

<div id="main" class="hidden">
<section><h2>Status</h2><div class="kv" id="status"></div></section>

<section><h2>Clock</h2>
<label>Theme</label><select id="theme"></select>
<label><input type="checkbox" id="hour24"> 24-hour format</label>
<label>Brightness <span id="brVal"></span></label><input type="range" id="brightness" min="0" max="100">
<div class="msg" id="clockMsg"></div></section>

<section><h2>LEDs</h2>
<label>Effect</label><select id="ledMode"><option value="off">Off</option><option value="static">Static colours</option>
<option value="breath">Breathing</option><option value="rainbow">Rainbow</option></select>
<div id="ledColorBox"><label>Colours (left to right)</label><div class="row" id="ledColors"></div>
<small><a href="#" id="ledSame">Use the first colour for all</a></small></div>
<label>LED brightness <span id="ledBrVal"></span></label><input type="range" id="ledBr" min="0" max="100">
<div class="msg" id="ledMsg"></div></section>

<section id="climateCard"><h2>Temperature &amp; humidity</h2>
<div class="kv"><div>Now</div><div id="clNow">-</div><div>Sensor raw</div><div id="clRaw">-</div></div>
<small>The sensor sits inside the warm case. Compare with a good thermometer/hygrometer once the
clock has been running for half an hour, and enter the differences.</small>
<div class="row"><div><label>Temperature correction (°C)</label><input type="text" id="clOffset" inputmode="decimal" placeholder="-2.0"></div>
<div><label>Humidity correction (%)</label><input type="text" id="clHumOffset" inputmode="decimal" placeholder="0"></div></div>
<label><input type="checkbox" id="clF"> Fahrenheit</label>
<label><input type="checkbox" id="clShow"> Show on the displays</label>
<div class="row"><div><label>every (seconds)</label><input type="text" id="clEvery" inputmode="numeric"></div>
<div><label>for (seconds)</label><input type="text" id="clDur" inputmode="numeric"></div></div>
<button id="clSave">Save</button><div class="msg" id="clMsg"></div></section>

<section><h2>Night mode</h2>
<label><input type="checkbox" id="nightOn"> Dim the clock at night</label>
<div class="row"><div><label>From</label><input type="time" id="nightStart"></div><div><label>To</label><input type="time" id="nightEnd"></div></div>
<label>Display brightness at night <span id="nightBrVal"></span> <small>(0 = off)</small></label><input type="range" id="nightBr" min="0" max="100">
<label><input type="checkbox" id="nightLeds"> LEDs off at night</label>
<button id="nightSave">Save</button><div class="msg" id="nightMsg"></div>
<small>Touching any pad wakes the clock for 30 seconds.</small></section>

<section><h2>MQTT / Home Assistant</h2>
<small>Home Assistant finds the Nextube automatically (MQTT discovery) once it is connected to the same broker,
e.g. the Mosquitto add-on.</small>
<label><input type="checkbox" id="mqOn"> Enabled</label>
<div class="row"><div style="flex:3"><label>Broker</label><input type="text" id="mqHost" placeholder="homeassistant.local"></div>
<div><label>Port</label><input type="text" id="mqPort" inputmode="numeric"></div></div>
<div class="row"><div><label>User</label><input type="text" id="mqUser" autocomplete="off"></div>
<div><label>Password</label><input type="password" id="mqPass" autocomplete="new-password"></div></div>
<label>Base topic</label><input type="text" id="mqBase">
<label><input type="checkbox" id="mqDisc"> Home Assistant discovery</label>
<button id="mqSave">Save</button><div class="msg" id="mqMsg"></div>
<div class="kv" style="margin-top:8px"><div>Connection</div><div id="mqState">-</div></div></section>

<section><h2>Touch pads</h2><div class="kv">
<div>Left</div><div>tap: previous theme · hold: darker</div>
<div>Middle</div><div>tap: LEDs on/off · hold 1 s: displays off/on · hold 8 s: setup Wi-Fi</div>
<div>Right</div><div>tap: next theme · hold: brighter</div></div></section>

<section><h2>Time</h2>
<label>Time zone</label><select id="tzSel"></select>
<div id="tzCustomBox" class="hidden"><label>POSIX TZ string</label><input type="text" id="tzCustom" placeholder="CET-1CEST,M3.5.0,M10.5.0/3"></div>
<label>NTP servers</label><div class="row"><input type="text" id="ntp1"><input type="text" id="ntp2"></div>
<button id="timeSave">Save</button><div class="msg" id="timeMsg"></div></section>

<section><h2>Wi-Fi</h2>
<label>Network</label><div class="row"><input type="text" id="ssid" autocomplete="off"><button class="sec" id="scan" style="flex:0;margin:0">Scan</button></div>
<ul class="nets" id="nets"></ul>
<label>Password</label><input type="password" id="wpass" autocomplete="off">
<button id="wifiSave">Connect</button><div class="msg" id="wifiMsg"></div>
<button id="finish" class="hidden">Finish setup</button></section>

<section><h2>Firmware update</h2>
<small>Upload a <code>firmware.bin</code> built from this project. The new version runs on trial and
falls back to the previous one if it keeps crashing.</small>
<input type="file" id="fw" accept=".bin" style="margin-top:10px">
<button id="fwUp">Upload</button><progress id="fwProg" class="hidden" max="100" value="0"></progress>
<div class="msg" id="fwMsg"></div></section>

<section><h2>Device</h2>
<button class="sec" id="pwChange">Change admin password</button>
<button class="sec" id="reboot">Restart</button><div class="msg" id="devMsg"></div></section>
</div>
</main>
<script>
const $=s=>document.querySelector(s);
const show=(el,on)=>el.classList.toggle('hidden',!on);
const msg=(id,t,cls)=>{const e=$(id);e.textContent=t||'';e.className='msg '+(cls||'')};
async function api(path,body){
  const o=body===undefined?{}:{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)};
  const r=await fetch(path,o);let j={};try{j=await r.json()}catch(e){}
  if(!r.ok){const e=new Error(j.error||('HTTP '+r.status));e.status=r.status;throw e}
  return j;
}
// IANA zone -> POSIX TZ (subset; anything else via "Custom").
const ZONES={
"Europe/Berlin":"CET-1CEST,M3.5.0,M10.5.0/3","Europe/Vienna":"CET-1CEST,M3.5.0,M10.5.0/3","Europe/Zurich":"CET-1CEST,M3.5.0,M10.5.0/3",
"Europe/Amsterdam":"CET-1CEST,M3.5.0,M10.5.0/3","Europe/Brussels":"CET-1CEST,M3.5.0,M10.5.0/3","Europe/Paris":"CET-1CEST,M3.5.0,M10.5.0/3",
"Europe/Madrid":"CET-1CEST,M3.5.0,M10.5.0/3","Europe/Rome":"CET-1CEST,M3.5.0,M10.5.0/3","Europe/Stockholm":"CET-1CEST,M3.5.0,M10.5.0/3",
"Europe/Oslo":"CET-1CEST,M3.5.0,M10.5.0/3","Europe/Copenhagen":"CET-1CEST,M3.5.0,M10.5.0/3","Europe/Warsaw":"CET-1CEST,M3.5.0,M10.5.0/3",
"Europe/Prague":"CET-1CEST,M3.5.0,M10.5.0/3","Europe/Budapest":"CET-1CEST,M3.5.0,M10.5.0/3","Europe/London":"GMT0BST,M3.5.0/1,M10.5.0",
"Europe/Dublin":"IST-1GMT0,M10.5.0,M3.5.0/1","Europe/Lisbon":"WET0WEST,M3.5.0/1,M10.5.0","Europe/Helsinki":"EET-2EEST,M3.5.0/3,M10.5.0/4",
"Europe/Athens":"EET-2EEST,M3.5.0/3,M10.5.0/4","Europe/Bucharest":"EET-2EEST,M3.5.0/3,M10.5.0/4","Europe/Kyiv":"EET-2EEST,M3.5.0/3,M10.5.0/4",
"Europe/Istanbul":"<+03>-3","Europe/Moscow":"MSK-3","UTC":"UTC0",
"America/New_York":"EST5EDT,M3.2.0,M11.1.0","America/Toronto":"EST5EDT,M3.2.0,M11.1.0","America/Chicago":"CST6CDT,M3.2.0,M11.1.0",
"America/Denver":"MST7MDT,M3.2.0,M11.1.0","America/Phoenix":"MST7","America/Los_Angeles":"PST8PDT,M3.2.0,M11.1.0",
"America/Vancouver":"PST8PDT,M3.2.0,M11.1.0","America/Anchorage":"AKST9AKDT,M3.2.0,M11.1.0","Pacific/Honolulu":"HST10",
"America/Mexico_City":"CST6","America/Sao_Paulo":"<-03>3","America/Argentina/Buenos_Aires":"<-03>3",
"Asia/Dubai":"<+04>-4","Asia/Kolkata":"IST-5:30","Asia/Bangkok":"<+07>-7","Asia/Singapore":"<+08>-8","Asia/Hong_Kong":"HKT-8",
"Asia/Shanghai":"CST-8","Asia/Taipei":"CST-8","Asia/Seoul":"KST-9","Asia/Tokyo":"JST-9",
"Australia/Perth":"AWST-8","Australia/Brisbane":"AEST-10","Australia/Sydney":"AEST-10AEDT,M10.1.0,M4.1.0/3",
"Australia/Melbourne":"AEST-10AEDT,M10.1.0,M4.1.0/3","Australia/Adelaide":"ACST-9:30ACDT,M10.1.0,M4.1.0/3",
"Pacific/Auckland":"NZST-12NZDT,M9.5.0,M4.1.0/3","Africa/Johannesburg":"SAST-2","Africa/Cairo":"EET-2EEST,M4.5.5/0,M10.5.4/24"};
let S={},ST={};
function fillTz(){
  const sel=$('#tzSel');sel.innerHTML='';
  const browser=Intl.DateTimeFormat().resolvedOptions().timeZone;
  for(const z of Object.keys(ZONES).sort()){const o=new Option(z+(z===browser?'  (this browser)':''),z);sel.add(o)}
  sel.add(new Option('Custom POSIX string…','__custom'));
  if(S.tz_name&&ZONES[S.tz_name]===S.tz)sel.value=S.tz_name;
  else if(!S.tz){sel.value=ZONES[browser]?browser:'Europe/Berlin'}
  else{sel.value='__custom';$('#tzCustom').value=S.tz}
  show($('#tzCustomBox'),sel.value==='__custom');
}
function renderStatus(){
  const s=ST,w=s.wifi||{};
  const rows=[['Time',s.time&&s.time.local||'not set yet'],['NTP',s.time&&s.time.ntp_synced?'synchronised':'not yet'],
   ['Wi-Fi',w.connected?`${w.ssid||''} (${w.rssi} dBm)`:(w.configured?'not connected':'not configured')],
   ['IP',w.ip||'-'],['Firmware',`${s.version} (${s.build})`],['Slot',s.slot],
   ['Uptime',Math.floor(s.uptime_s/3600)+' h '+Math.floor(s.uptime_s/60)%60+' min']];
  if(s.ap&&s.ap.active)rows.push(['Setup Wi-Fi',s.ap.ssid]);
  if(s.climate){$('#clNow').textContent=fmtT(+s.climate.temperature)+' · '+s.climate.humidity+' %';$('#clRaw').textContent=s.climate.raw_temperature+' °C · '+s.climate.raw_humidity+' %';rows.splice(1,0,['Climate',fmtT(+s.climate.temperature)+' · '+s.climate.humidity+' %'])}
  if(s.mqtt){$('#mqState').textContent=!s.mqtt.enabled?'disabled':s.mqtt.connected?'connected · '+s.mqtt.topic:(s.mqtt.error||'connecting…')}
  if(s.displays_off)rows.push(['Displays','off (touch a pad)']);else if(s.night_active)rows.push(['Night mode','active']);
  $('#status').innerHTML=rows.map(r=>`<div>${r[0]}</div><div>${String(r[1]).replace(/</g,'&lt;')}</div>`).join('');
}
const fmtT=c=>S.climate&&S.climate.fahrenheit?(c*9/5+32).toFixed(1)+' °F':c.toFixed(1)+' °C';
async function loadStatus(){ST=await api('/api/status');renderStatus();return ST}
async function loadSettings(){
  S=await api('/api/settings');
  const th=$('#theme');th.innerHTML='';for(const t of S.themes)th.add(new Option(t,t));th.value=S.theme;
  $('#hour24').checked=S.hour24;$('#brightness').value=S.brightness;$('#brVal').textContent=S.brightness+' %';
  $('#ntp1').value=S.ntp[0];$('#ntp2').value=S.ntp[1];fillTz();
  const L=S.leds;$('#ledMode').value=L.mode;$('#ledBr').value=L.brightness;$('#ledBrVal').textContent=L.brightness+' %';
  const lc=$('#ledColors');lc.innerHTML='';
  L.colors.forEach((c,i)=>{const e=document.createElement('input');e.type='color';e.value=c;e.oninput=sendColors;lc.appendChild(e)});
  show($('#ledColorBox'),L.mode==='static'||L.mode==='breath');
  const C=S.climate;show($('#climateCard'),C.present);$('#clOffset').value=C.temp_offset;$('#clHumOffset').value=C.hum_offset;$('#clF').checked=C.fahrenheit;
  $('#clShow').checked=C.show;$('#clEvery').value=C.every;$('#clDur').value=C.duration;
  const M=S.mqtt;$('#mqOn').checked=M.enabled;$('#mqHost').value=M.host;$('#mqPort').value=M.port;$('#mqUser').value=M.user;
  $('#mqPass').value='';$('#mqPass').placeholder=M.password_set?'(unchanged)':'';$('#mqBase').value=M.base;$('#mqDisc').checked=M.discovery;
  const N=S.night;$('#nightOn').checked=N.enabled;$('#nightStart').value=N.start;$('#nightEnd').value=N.end;
  $('#nightBr').value=N.brightness;$('#nightBrVal').textContent=N.brightness+' %';$('#nightLeds').checked=N.leds_off;
}
async function setLeds(l,save){try{const r=await api('/api/settings',{leds:l,save:save});S.leds=r.leds;if(save)msg('#ledMsg','Saved.','ok')}catch(e){msg('#ledMsg','Error: '+e.message,'err')}}
let colT;function sendColors(){clearTimeout(colT);colT=setTimeout(()=>setLeds({colors:[...document.querySelectorAll('#ledColors input')].map(e=>e.value)},true),250)}
async function init(){
  try{await loadStatus()}catch(e){msg('#pwMsg','Cannot reach the device: '+e.message,'err');show($('#pwCard'),true);return}
  show($('#setupBanner'),ST.setup_client);
  if(!ST.has_password){
    show($('#pwCard'),true);$('#pwTitle').textContent='Set an admin password';
    if(!ST.setup_client)return;  // LAN + no password: only allow setting it
  }
  show($('#main'),true);await loadSettings();
  setInterval(()=>loadStatus().catch(()=>{}),3000);
}
$('#pwSave').onclick=async()=>{
  const a=$('#pw1').value,b=$('#pw2').value;
  if(a.length<8)return msg('#pwMsg','At least 8 characters.','err');
  if(a!==b)return msg('#pwMsg','The passwords do not match.','err');
  try{await api('/api/password',{password:a});msg('#pwMsg','Saved. Log in as "admin" with the new password.','ok');
    if(!ST.setup_client)setTimeout(()=>location.reload(),1500);
    else{ST.has_password=true;show($('#main'),true);if(!S.themes)await loadSettings()}
  }catch(e){msg('#pwMsg','Error: '+e.message,'err')}
};
$('#pwChange').onclick=()=>{show($('#pwCard'),true);$('#pwTitle').textContent='Change admin password';$('#pwCard').scrollIntoView()};
async function setClock(body,saveMsg){try{S=Object.assign(S,await api('/api/settings',body));if(saveMsg)msg('#clockMsg','Saved.','ok')}catch(e){msg('#clockMsg','Error: '+e.message,'err')}}
$('#theme').onchange=e=>setClock({theme:e.target.value},1);
$('#hour24').onchange=e=>setClock({hour24:e.target.checked},1);
let brT;$('#brightness').oninput=e=>{$('#brVal').textContent=e.target.value+' %';clearTimeout(brT);brT=setTimeout(()=>setClock({brightness:+e.target.value,save:false}),120)};
$('#brightness').onchange=e=>{clearTimeout(brT);setClock({brightness:+e.target.value},1)};
$('#ledMode').onchange=e=>{show($('#ledColorBox'),e.target.value==='static'||e.target.value==='breath');setLeds({mode:e.target.value},true)};
$('#ledSame').onclick=e=>{e.preventDefault();const all=[...document.querySelectorAll('#ledColors input')];all.forEach(x=>x.value=all[0].value);sendColors()};
let lbT;$('#ledBr').oninput=e=>{$('#ledBrVal').textContent=e.target.value+' %';clearTimeout(lbT);lbT=setTimeout(()=>setLeds({brightness:+e.target.value},false),120)};
$('#ledBr').onchange=e=>{clearTimeout(lbT);setLeds({brightness:+e.target.value},true)};
$('#clSave').onclick=async()=>{try{const r=await api('/api/settings',{climate:{temp_offset:parseFloat($('#clOffset').value.replace(',','.'))||0,hum_offset:parseFloat($('#clHumOffset').value.replace(',','.'))||0,fahrenheit:$('#clF').checked,show:$('#clShow').checked,every:+$('#clEvery').value,duration:+$('#clDur').value}});S.climate=r.climate;msg('#clMsg','Saved.','ok');loadStatus()}catch(e){msg('#clMsg','Error: '+e.message,'err')}};
$('#mqSave').onclick=async()=>{const m={enabled:$('#mqOn').checked,host:$('#mqHost').value.trim(),port:+$('#mqPort').value||1883,
  user:$('#mqUser').value.trim(),base:$('#mqBase').value.trim(),discovery:$('#mqDisc').checked};
  if($('#mqPass').value)m.password=$('#mqPass').value;
  try{const r=await api('/api/settings',{mqtt:m});S.mqtt=r.mqtt;$('#mqPass').value='';$('#mqPass').placeholder=r.mqtt.password_set?'(unchanged)':'';
    msg('#mqMsg','Saved. Connecting…','ok');setTimeout(loadStatus,3000)}catch(e){msg('#mqMsg','Error: '+e.message,'err')}};
$('#nightBr').oninput=e=>$('#nightBrVal').textContent=e.target.value+' %';
$('#nightSave').onclick=async()=>{try{const r=await api('/api/settings',{night:{enabled:$('#nightOn').checked,start:$('#nightStart').value,end:$('#nightEnd').value,brightness:+$('#nightBr').value,leds_off:$('#nightLeds').checked}});S.night=r.night;msg('#nightMsg','Saved.','ok');loadStatus()}catch(e){msg('#nightMsg','Error: '+e.message,'err')}};
$('#tzSel').onchange=e=>show($('#tzCustomBox'),e.target.value==='__custom');
$('#timeSave').onclick=async()=>{
  const z=$('#tzSel').value;const tz=z==='__custom'?$('#tzCustom').value.trim():ZONES[z];
  if(!tz)return msg('#timeMsg','Enter a POSIX TZ string.','err');
  try{await api('/api/settings',{tz:tz,tz_name:z==='__custom'?'':z,ntp:[$('#ntp1').value.trim(),$('#ntp2').value.trim()]});
    msg('#timeMsg','Saved.','ok');loadStatus()}catch(e){msg('#timeMsg','Error: '+e.message,'err')}
};
$('#scan').onclick=async()=>{
  const b=$('#scan');b.disabled=true;$('#nets').innerHTML='<li>Scanning…</li>';
  try{let r;for(let i=0;i<20;i++){r=await api('/api/wifi/scan');if(r.networks)break;await new Promise(f=>setTimeout(f,700))}
    const n=(r&&r.networks)||[];$('#nets').innerHTML='';
    if(!n.length)$('#nets').innerHTML='<li>No networks found</li>';
    for(const x of n){const li=document.createElement('li');li.innerHTML=`<span></span><small>${x.rssi} dBm${x.open?' · open':''}</small>`;
      li.firstChild.textContent=x.ssid;li.onclick=()=>{$('#ssid').value=x.ssid;$('#nets').innerHTML='';$('#wpass').focus()};$('#nets').appendChild(li)}
  }catch(e){$('#nets').innerHTML='';msg('#wifiMsg','Scan failed: '+e.message,'err')}
  b.disabled=false;
};
$('#wifiSave').onclick=async()=>{
  const ssid=$('#ssid').value.trim();if(!ssid)return msg('#wifiMsg','Choose a network.','err');
  try{await api('/api/wifi',{ssid:ssid,password:$('#wpass').value});
    msg('#wifiMsg','Connecting…','');
    for(let i=0;i<30;i++){await new Promise(f=>setTimeout(f,1500));
      try{const s=await loadStatus();if(s.wifi.connected){msg('#wifiMsg',`Connected, IP ${s.wifi.ip}. From now on open http://nextube.local/ (or http://${s.wifi.ip}/) in your home network.`+(s.setup_client?' The setup Wi-Fi turns off in 30 seconds, or now with the button below.':''),'ok');show($('#finish'),s.setup_client);return}}catch(e){}}
    msg('#wifiMsg','Not connected yet. Check the password; the device keeps trying.','err');
  }catch(e){msg('#wifiMsg','Error: '+e.message,'err')}
};
$('#finish').onclick=async()=>{try{await api('/api/setup/finish',{})}catch(e){}
  show($('#finish'),false);msg('#wifiMsg','Setup finished. The setup Wi-Fi is off now; reconnect your phone to your home Wi-Fi and open http://nextube.local/','ok')};
$('#fwUp').onclick=()=>{
  const f=$('#fw').files[0];if(!f)return msg('#fwMsg','Choose a firmware.bin first.','err');
  const fd=new FormData();fd.append('firmware',f,f.name);
  const x=new XMLHttpRequest();x.open('POST','/api/update');const p=$('#fwProg');show(p,true);p.value=0;$('#fwUp').disabled=true;
  x.upload.onprogress=e=>{if(e.lengthComputable)p.value=e.loaded*100/e.total};
  x.onload=()=>{$('#fwUp').disabled=false;
    if(x.status===200){msg('#fwMsg','Uploaded. Restarting into the new version…','ok');waitForReboot('#fwMsg')}
    else{let d='';try{const j=JSON.parse(x.responseText);d=j.detail||j.error}catch(e){}msg('#fwMsg','Update failed: '+(d||x.status),'err')}};
  x.onerror=()=>{$('#fwUp').disabled=false;msg('#fwMsg','Upload failed (connection).','err')};
  x.send(fd);
};
async function waitForReboot(id){
  await new Promise(f=>setTimeout(f,4000));
  for(let i=0;i<40;i++){try{const s=await loadStatus();msg(id,`Back online: ${s.version}, slot ${s.slot}.`,'ok');return}catch(e){}await new Promise(f=>setTimeout(f,1500))}
  msg(id,'Device did not come back yet. Reload this page in a minute.','err');
}
$('#reboot').onclick=async()=>{if(!confirm('Restart the Nextube?'))return;try{await api('/api/reboot',{});msg('#devMsg','Restarting…','');waitForReboot('#devMsg')}catch(e){msg('#devMsg','Error: '+e.message,'err')}};
init();
</script></body></html>)HTML";
