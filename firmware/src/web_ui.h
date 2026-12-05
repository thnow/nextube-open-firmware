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
textarea{width:100%;padding:9px;border-radius:7px;border:1px solid #3a3a3a;background:#151515;font:inherit;color:inherit;resize:vertical}
input[type=number]{width:100%;padding:9px;border-radius:7px;border:1px solid #3a3a3a;background:#151515}
input[type=range]{width:100%}input[type=color]{width:100%;height:38px;padding:2px;border:1px solid #3a3a3a;border-radius:7px;background:#151515}input[type=time]{width:100%;padding:8px;border-radius:7px;border:1px solid #3a3a3a;background:#151515;color:inherit}a{color:var(--acc)}button{background:var(--acc);color:#111;border:0;border-radius:7px;padding:9px 16px;margin-top:12px;cursor:pointer;font-weight:600}
button.sec{background:#333;color:var(--fg)}button:disabled{opacity:.5}
.row{display:flex;gap:10px;align-items:center}.row>*{flex:1}.msg{margin-top:10px;font-size:14px;min-height:1em}
.msg.err{color:var(--err)}.msg.ok{color:var(--ok)}.kv{display:grid;grid-template-columns:auto 1fr;gap:4px 14px;font-size:14px}
.kv div:nth-child(odd){color:var(--mut)}.banner{background:#3b2a12;border:1px solid var(--acc);border-radius:10px;padding:12px 16px;margin-bottom:14px}
#thPrev canvas{width:44px;height:88px;border-radius:4px;background:#000}.thRow{display:flex;justify-content:space-between;align-items:center;padding:6px 0}.thRow button{margin:0;padding:5px 12px}
ul.nets{list-style:none;padding:0;margin:8px 0 0}ul.nets li{padding:8px;border-radius:6px;cursor:pointer;display:flex;justify-content:space-between}
ul.nets li:hover{background:#2a2a2a}.hidden{display:none}small{color:var(--mut)}progress{width:100%;margin-top:10px}
</style></head><body><main>
<h1><span>Nextube</span> open firmware</h1>

<div id="authBanner" class="banner hidden"><b>Not logged in.</b> The login was cancelled or the password was wrong.
<a href="/">Reload the page</a> and log in as <b>admin</b>. (If the browser does not ask again, close the tab or clear its saved login for this site.)</div>
<div id="errBanner" class="banner hidden"><b>No status from the device:</b> <span id="errText"></span>. Retrying…</div>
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

<section><h2>Clock face</h2>
<label>Layout</label><select id="layout"><option value="hhmmss">HH MM SS (six digits)</option><option value="hhmm">HH : MM + fun panel</option></select>
<div id="layoutBox" class="hidden">
<label><input type="checkbox" id="colonBlink"> Blinking colon</label>
<label>Sixth panel</label><select id="panel6"><option value="fun">Little animation and a friendly message</option><option value="text">Message only</option><option value="off">Off</option></select>
<label>Colours</label><select id="funColors"><option value="theme">Match the clock theme</option><option value="own">Colourful</option></select>
<div class="row"><div><label>Language</label><select id="funLang"><option value="en">English</option><option value="de">Deutsch</option></select></div>
<div><label>New message every (min)</label><input type="number" id="funEvery" min="1" max="60"></div></div>
<label>Your own messages <small>(one per line, about 20 characters fit nicely; <b>|</b> forces a line break)</small></label>
<textarea id="funMsgs" rows="4" placeholder="Hello Anna!&#10;Plants need water"></textarea>
<label>Special days <small>(one per line: <b>MM-DD text</b>, shown all day with a cake)</small></label>
<textarea id="funDates" rows="3" placeholder="12-03 Happy birthday!"></textarea>
<button id="layoutSave">Save</button><div class="msg" id="layoutMsg"></div>
<label>Now on the panel</label><div id="funNow"><small>-</small></div>
</div>
<label>Send a message</label><div class="row"><input type="text" id="msgText" maxlength="64" placeholder="Dinner is ready!">
<button class="sec" id="msgSend" style="flex:0 0 auto;margin:0">Show</button></div>
<small>Shown for 10 minutes on the sixth panel (switches to HH : MM meanwhile). Also via MQTT: <code>&lt;base&gt;/message/set</code>.</small>
<div class="msg" id="msgMsg"></div></section>

<section id="themeCard"><h2>Custom themes</h2>
<small>Make your own digits. The images are prepared in this browser (80×160 JPEG) and stored on the Nextube.
The stock themes are never changed.</small>
<label>Name</label><input type="text" id="thName" placeholder="MyTheme" maxlength="24">
<div class="row"><button class="sec" id="thTabGen">Generate from a font</button><button class="sec" id="thTabImg">Use my own images</button></div>
<div id="thGen">
<div class="row"><div><label>Font</label><select id="thFont">
<option>Arial Black</option><option>Impact</option><option>Georgia</option><option>Times New Roman</option><option>Courier New</option>
<option>Trebuchet MS</option><option>Verdana</option><option>Palatino Linotype</option><option>Brush Script MT</option>
<option value="monospace">Monospace</option><option value="serif">Serif</option><option value="sans-serif" selected>Sans-serif</option></select></div>
<div><label>or any installed font</label><input type="text" id="thFontOther" placeholder="e.g. DejaVu Sans Mono"></div></div>
<div class="row"><div><label>Digit colour</label><input type="color" id="thFg" value="#ff9f43"></div>
<div><label>Glow <span id="thGlowVal"></span></label><input type="range" id="thGlow" min="0" max="30" value="12"></div></div>
<div class="row"><div><label>Background top</label><input type="color" id="thBg1" value="#2a1300"></div>
<div><label>Background bottom</label><input type="color" id="thBg2" value="#000000"></div></div>
<label>Size <span id="thSizeVal"></span></label><input type="range" id="thSize" min="60" max="170" value="130">
<label><input type="checkbox" id="thBold" checked> Bold</label>
<label><input type="checkbox" id="thFrame"> Frame</label></div>
<div id="thImg" class="hidden">
<small>Choose 10 images (any format and size). A file with a digit in its name (e.g. <code>3.png</code>) becomes that digit;
otherwise they are used in alphabetical order.</small>
<input type="file" id="thFiles" accept="image/*" multiple style="margin-top:8px">
<div class="row"><div><label>Fit</label><select id="thFit"><option value="cover">Fill (crop)</option><option value="contain">Fit (bars)</option>
<option value="stretch">Stretch</option></select></div><div><label>Bar colour</label><input type="color" id="thBar" value="#000000"></div></div></div>
<label>Preview</label><div id="thPrev" style="display:flex;gap:4px;flex-wrap:wrap"></div>
<label><input type="checkbox" id="thUse" checked> Use it right away</label>
<button id="thCreate">Save to the Nextube</button><progress id="thProg" class="hidden" max="12" value="0"></progress>
<div class="msg" id="thMsg"></div>
<label>Your themes</label><div id="thList"><small>none yet</small></div><small id="thFs"></small></section>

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
  const o=body===undefined?{}:{method:'POST',headers:{'Content-Type':'application/json','X-Nextube':'1'},body:JSON.stringify(body)};
  const r=await fetch(path,o);const t=await r.text();let j=null,pe='';try{j=JSON.parse(t)}catch(e){pe=e.message}
  if(!r.ok){const e=new Error((j&&j.error)||('HTTP '+r.status));e.status=r.status;throw e}
  if(!j||typeof j!=='object')throw new Error(`invalid response from ${path} (${pe}; ${t.length} bytes: ${t.slice(0,300)})`);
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
  const rows=[['Time',s.time&&s.time.local||'not set yet'],['NTP',ntpText(s.time)],
   ['Wi-Fi',w.connected?`${w.ssid||''} (${w.rssi} dBm)`:(w.configured?'not connected':'not configured')],
   ['IP',w.ip||'-'],['Firmware',`${s.version} (${s.build})`],['Slot',s.slot],
   ['Uptime',Math.floor(s.uptime_s/3600)+' h '+Math.floor(s.uptime_s/60)%60+' min']];
  rows.splice(2,0,...timeRows(s.time));
  if(s.ap&&s.ap.active)rows.push(['Setup Wi-Fi',s.ap.ssid]);
  if(s.climate){$('#clNow').textContent=fmtT(+s.climate.temperature)+' · '+s.climate.humidity+' %';$('#clRaw').textContent=s.climate.raw_temperature+' °C · '+s.climate.raw_humidity+' %';rows.splice(1,0,['Climate',fmtT(+s.climate.temperature)+' · '+s.climate.humidity+' %'])}
  if(s.mqtt){$('#mqState').textContent=!s.mqtt.enabled?'disabled':s.mqtt.connected?'connected · '+s.mqtt.topic:(s.mqtt.error||'connecting…')}
  if(s.fun)$('#funNow').textContent=s.fun.text||'-';
  if(s.displays_off)rows.push(['Displays','off (touch a pad)']);else if(s.night_active)rows.push(['Night mode','active']);
  $('#status').innerHTML=rows.map(r=>`<div>${r[0]}</div><div>${String(r[1]).replace(/</g,'&lt;')}</div>`).join('');
}
function ntpText(t){
  if(!t||!t.ntp_synced)return t&&t.ntp&&t.ntp.error?'not yet ('+t.ntp.error+')':'not yet';
  const n=t.ntp,ago=n.last_sync_s_ago<0?'':` · ${n.last_sync_s_ago<120?n.last_sync_s_ago+' s':Math.round(n.last_sync_s_ago/60)+' min'} ago`;
  return `offset ${+n.offset_ms>=0?'+':''}${n.offset_ms} ms · round trip ${n.delay_ms} ms${ago}`;
}
function timeRows(t){
  const r=[];if(!t||!t.ntp)return r;const n=t.ntp;
  if(n.server)r.push(['NTP server',`${n.server} (${n.ip}, stratum ${n.stratum}) · every ${n.poll_s} s`]);
  r.push(['Clock drift',`${+n.ppm>=0?'+':''}${n.ppm} ppm (corrected)`]);
  const c=t.rtc;if(c&&c.error_ms!==undefined)r.push(['RTC',`was ${+c.error_ms>=0?'+':''}${c.error_ms} ms off`+(+c.ppm?` (${+c.ppm>=0?'+':''}${c.ppm} ppm)`:'')+` · ticks ${+c.tick_ms>=0?'+':''}${c.tick_ms} ms from the second`]);
  return r;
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
  const Y=S.layout;$('#layout').value=Y.mode;$('#colonBlink').checked=Y.colon_blink;$('#panel6').value=Y.panel6;$('#funColors').value=Y.colors;$('#funLang').value=Y.lang;
  $('#funEvery').value=Y.every;$('#funMsgs').value=Y.messages;$('#funDates').value=Y.dates;show($('#layoutBox'),Y.mode==='hhmm');
  const N=S.night;$('#nightOn').checked=N.enabled;$('#nightStart').value=N.start;$('#nightEnd').value=N.end;
  $('#nightBr').value=N.brightness;$('#nightBrVal').textContent=N.brightness+' %';$('#nightLeds').checked=N.leds_off;
}
async function setLeds(l,save){try{const r=await api('/api/settings',{leds:l,save:save});S.leds=r.leds;if(save)msg('#ledMsg','Saved.','ok')}catch(e){msg('#ledMsg','Error: '+e.message,'err')}}
let colT;function sendColors(){clearTimeout(colT);colT=setTimeout(()=>setLeds({colors:[...document.querySelectorAll('#ledColors input')].map(e=>e.value)},true),250)}
async function init(){
  // Errors never lead to the password card (that looked like "change your
  // password" and could loop): show them and retry.
  try{await loadStatus()}catch(e){
    if(e.status===401){show($('#authBanner'),true);return}
    $('#errText').textContent=e.message;show($('#errBanner'),true);setTimeout(init,3000);return}
  show($('#errBanner'),false);
  show($('#setupBanner'),ST.setup_client);
  if(ST.has_password===false){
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
$('#layout').onchange=async e=>{show($('#layoutBox'),e.target.value==='hhmm');try{const r=await api('/api/settings',{layout:{mode:e.target.value}});S.layout=r.layout;msg('#layoutMsg','Saved.','ok')}catch(err){msg('#layoutMsg','Error: '+err.message,'err')}};
$('#layoutSave').onclick=async()=>{try{const r=await api('/api/settings',{layout:{colon_blink:$('#colonBlink').checked,panel6:$('#panel6').value,colors:$('#funColors').value,lang:$('#funLang').value,
  every:+$('#funEvery').value||5,messages:$('#funMsgs').value.replace(/\r/g,''),dates:$('#funDates').value.replace(/\r/g,'')}});S.layout=r.layout;msg('#layoutMsg','Saved.','ok');setTimeout(loadStatus,500)}
  catch(e){msg('#layoutMsg','Error: '+(e.message==='bad_dates'?'special days must look like "12-03 text"':e.message==='bad_messages'?'too many or too long lines':e.message),'err')}};
$('#msgSend').onclick=async()=>{try{await api('/api/message',{text:$('#msgText').value.trim(),minutes:10});msg('#msgMsg',$('#msgText').value.trim()?'Shown on the clock.':'Cleared.','ok');setTimeout(loadStatus,500)}catch(e){msg('#msgMsg','Error: '+e.message,'err')}};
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
  const x=new XMLHttpRequest();x.open('POST','/api/update');x.setRequestHeader('X-Nextube','1');const p=$('#fwProg');show(p,true);p.value=0;$('#fwUp').disabled=true;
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
// ---- custom themes ----
const thCanvas=[];for(let d=0;d<10;d++){const c=document.createElement('canvas');c.width=80;c.height=160;thCanvas.push(c);$('#thPrev').appendChild(c)}
// colon and empty tube for the HH : MM layout (generated themes only)
const thExtra={colon:document.createElement('canvas'),blank:document.createElement('canvas')};
for(const c of Object.values(thExtra)){c.width=80;c.height=160}$('#thPrev').appendChild(thExtra.colon);
let thMode='gen',thImages=[];
function thSetMode(m){thMode=m;show($('#thGen'),m==='gen');show($('#thImg'),m==='img');
  $('#thTabGen').className=m==='gen'?'':'sec';$('#thTabImg').className=m==='img'?'':'sec';thRender()}
function thDrawGen(ctx,d){
  const g=ctx.createLinearGradient(0,0,0,160);g.addColorStop(0,$('#thBg1').value);g.addColorStop(1,$('#thBg2').value);
  ctx.fillStyle=g;ctx.fillRect(0,0,80,160);
  const fg=$('#thFg').value;
  if($('#thFrame').checked){ctx.strokeStyle=fg;ctx.globalAlpha=.45;ctx.lineWidth=2;ctx.beginPath();ctx.roundRect(4,4,72,152,10);ctx.stroke();ctx.globalAlpha=1}
  const font=$('#thFontOther').value.trim()||$('#thFont').value;
  ctx.font=`${$('#thBold').checked?'700':'400'} ${$('#thSize').value}px "${font}", sans-serif`;
  ctx.textAlign='center';ctx.textBaseline='middle';ctx.fillStyle=fg;
  const glow=+$('#thGlow').value;ctx.shadowColor=fg;ctx.shadowBlur=glow;
  // measure the real ink box so every font sits in the middle
  const m=ctx.measureText(String(d));const y=80+(m.actualBoundingBoxAscent-m.actualBoundingBoxDescent)/2;
  for(let i=0;i<(glow?2:1);i++)ctx.fillText(String(d),40,y);ctx.shadowBlur=0;
}
function thDrawImg(ctx,img){
  ctx.fillStyle=$('#thBar').value;ctx.fillRect(0,0,80,160);if(!img)return;
  const fit=$('#thFit').value;let w=80,h=160,x=0,y=0;
  if(fit!=='stretch'){const s=(fit==='cover'?Math.max:Math.min)(80/img.width,160/img.height);w=img.width*s;h=img.height*s;x=(80-w)/2;y=(160-h)/2}
  ctx.imageSmoothingQuality='high';ctx.drawImage(img,x,y,w,h);
}
function thRender(){for(let d=0;d<10;d++){const ctx=thCanvas[d].getContext('2d');ctx.save();if(thMode==='gen')thDrawGen(ctx,d);else thDrawImg(ctx,thImages[d]);ctx.restore()}
  show(thExtra.colon,thMode==='gen');
  if(thMode==='gen')for(const [k,ch] of [['colon',':'],['blank',' ']]){const ctx=thExtra[k].getContext('2d');ctx.save();thDrawGen(ctx,ch);ctx.restore()}}
$('#thTabGen').onclick=()=>thSetMode('gen');$('#thTabImg').onclick=()=>thSetMode('img');
['thFont','thFontOther','thFg','thGlow','thBg1','thBg2','thSize','thBold','thFrame','thFit','thBar'].forEach(id=>$('#'+id).addEventListener('input',()=>{
  $('#thGlowVal').textContent=$('#thGlow').value;$('#thSizeVal').textContent=$('#thSize').value+' px';thRender()}));
$('#thFiles').onchange=async e=>{
  const files=[...e.target.files].sort((a,b)=>a.name.localeCompare(b.name,undefined,{numeric:true}));thImages=new Array(10);
  const rest=[];for(const f of files){const m=f.name.match(/\d/);const d=m?+m[0]:-1;if(d>=0&&!thImages[d])thImages[d]=f;else rest.push(f)}
  for(let d=0;d<10;d++)if(!thImages[d]&&rest.length)thImages[d]=rest.shift();
  try{for(let d=0;d<10;d++)if(thImages[d])thImages[d]=await createImageBitmap(thImages[d])}catch(err){msg('#thMsg','Cannot read an image: '+err.message,'err')}
  const n=thImages.filter(Boolean).length;msg('#thMsg',n<10?`Only ${n} of 10 digits have an image.`:'',n<10?'err':'');thRender()};
const toJpeg=c=>new Promise(res=>c.toBlob(res,'image/jpeg',0.92));
$('#thCreate').onclick=async()=>{
  const name=$('#thName').value.trim();
  if(!/^[A-Za-z0-9_-]{1,24}$/.test(name))return msg('#thMsg','Name: letters, digits, - and _ (max. 24).','err');
  if(thMode==='img'&&thImages.filter(Boolean).length<10)return msg('#thMsg','Choose 10 images first.','err');
  const b=$('#thCreate'),p=$('#thProg');b.disabled=true;show(p,true);p.value=0;
  try{
    await api('/api/themes/create',{name});p.value=1;
    const parts=[1,2,3,4,5,6,7,8,9].concat(thMode==='gen'?['colon','blank']:[],[0]);p.max=parts.length+2;
    for(const d of parts){  // 0 last: a theme only counts as complete once 0.jpg exists
      const fd=new FormData();fd.append('file',await toJpeg(typeof d==='number'?thCanvas[d]:thExtra[d]),d+'.jpg');
      const r=await fetch(`/api/themes/upload?name=${encodeURIComponent(name)}&digit=${d}`,{method:'POST',headers:{'X-Nextube':'1'},body:fd});
      if(!r.ok){let j={};try{j=await r.json()}catch(e){}throw new Error(`digit ${d}: ${j.error||r.status}`)}
      p.value++;
    }
    const t=await api('/api/themes/finish',{name,use:$('#thUse').checked});p.value=p.max;
    msg('#thMsg',`Saved "${name}".`+($('#thUse').checked?' It is on the displays now.':''),'ok');renderThemes(t);await loadSettings();
  }catch(e){msg('#thMsg','Error: '+e.message,'err')}
  b.disabled=false;setTimeout(()=>show(p,false),1500);
};
function renderThemes(t){
  const mine=t.themes.filter(x=>x.custom);const l=$('#thList');l.innerHTML=mine.length?'':'<small>none yet</small>';
  for(const x of mine){const row=document.createElement('div');row.className='thRow';
    row.innerHTML=`<span></span><span><button class="sec">Use</button> <button class="sec">Delete</button></span>`;
    row.firstChild.textContent=x.name+(x.name===t.current?'  (active)':'');
    const [use,del]=row.querySelectorAll('button');
    use.onclick=async()=>{await api('/api/settings',{theme:x.name});await loadSettings();renderThemes(await api('/api/themes'))};
    del.onclick=async()=>{if(!confirm(`Delete theme "${x.name}"?`))return;try{renderThemes(await api('/api/themes/delete',{name:x.name}));await loadSettings()}catch(e){msg('#thMsg','Error: '+e.message,'err')}};
    l.appendChild(row)}
  $('#thFs').textContent=t.fs.used===undefined?'Storage: still counting…':`Storage: ${((t.fs.total-t.fs.used)/1024).toFixed(0)} KB free of ${(t.fs.total/1048576).toFixed(1)} MB (a theme needs roughly 50–150 KB; 300 KB stay reserved).`;
}
$('#thGlowVal').textContent=$('#thGlow').value;$('#thSizeVal').textContent=$('#thSize').value+' px';thSetMode('gen');
const _origLoadSettings=loadSettings;loadSettings=async()=>{await _origLoadSettings();try{renderThemes(await api('/api/themes'))}catch(e){}};
init();
</script></body></html>)HTML";
