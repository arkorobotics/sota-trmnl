// Settings page served at http://sota-trmnl.local/
#pragma once

static const char SETTINGS_HTML[] = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>SOTA TRMNL</title>
<style>
:root{--bg:#f4f4f1;--card:#fff;--ink:#141414;--mute:#6b6b66;--line:#deded8;--acc:#141414;--accink:#fff;--chip:#ecece7;--ok:#1d7a3a;--bad:#b3261e}
@media (prefers-color-scheme:dark){:root{--bg:#121212;--card:#1d1d1c;--ink:#f1f1ee;--mute:#9a9a94;--line:#33332f;--acc:#f1f1ee;--accink:#121212;--chip:#2a2a27;--ok:#6fcf8a;--bad:#ff8a80}}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--ink);font:15px/1.45 -apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif;padding-bottom:84px}
main{max-width:720px;margin:0 auto;padding:16px}
h1{font-size:20px;margin:6px 0 2px;display:flex;align-items:center;gap:10px}
h1 svg{width:30px;height:20px}
h2{font-size:13px;letter-spacing:.06em;text-transform:uppercase;color:var(--mute);margin:0 0 10px}
.card{background:var(--card);border:1px solid var(--line);border-radius:14px;padding:16px;margin:14px 0}
.status{color:var(--mute);font-size:13px}
.preview{width:100%;aspect-ratio:5/3;border-radius:8px;border:1px solid var(--line);background:#fff;image-rendering:auto;display:block}
.row{display:flex;gap:8px;flex-wrap:wrap;align-items:center}
.tabs{display:flex;gap:6px;overflow-x:auto;margin-bottom:14px}
.tab{flex:1;min-width:96px;border:1px solid var(--line);background:transparent;color:var(--ink);border-radius:10px;padding:9px 10px;text-align:left;cursor:pointer;font:inherit}
.tab small{display:block;color:var(--mute);font-size:11px}
.tab.sel{border-color:var(--ink);box-shadow:inset 0 0 0 1px var(--ink)}
.tab .dot{display:inline-block;width:7px;height:7px;border-radius:50%;background:var(--ok);margin-right:6px;vertical-align:1px;visibility:hidden}
.tab.active .dot{visibility:visible}
label.f{display:block;font-size:13px;color:var(--mute);margin:14px 0 6px}
input[type=text],select{width:100%;padding:10px 12px;border:1px solid var(--line);border-radius:10px;background:var(--bg);color:var(--ink);font:inherit}
.chips{display:flex;flex-wrap:wrap;gap:6px}
.chip{border:1px solid var(--line);background:var(--chip);color:var(--ink);border-radius:999px;padding:6px 12px;font:inherit;font-size:14px;cursor:pointer;user-select:none;font-variant-numeric:tabular-nums}
.chip.on{background:var(--acc);color:var(--accink);border-color:var(--acc)}
.group{font-size:11px;color:var(--mute);margin:10px 0 6px;text-transform:uppercase;letter-spacing:.06em}
.quick{display:flex;gap:6px;margin-left:auto}
.quick button,.btn{border:1px solid var(--line);background:transparent;color:var(--ink);border-radius:8px;padding:5px 10px;font:inherit;font-size:13px;cursor:pointer}
.btn.primary{background:var(--acc);color:var(--accink);border-color:var(--acc);padding:10px 18px;font-size:15px;font-weight:600}
.btn.danger{color:var(--bad)}
.toggle{display:flex;justify-content:space-between;align-items:center;padding:10px 0;border-top:1px solid var(--line);gap:16px}
.toggle:first-of-type{border-top:0}
.toggle span small{display:block;color:var(--mute);font-size:12px}
.sw{appearance:none;width:44px;height:26px;border-radius:13px;background:var(--line);position:relative;cursor:pointer;flex:none;transition:.15s}
.sw:checked{background:var(--acc)}
.sw::after{content:"";position:absolute;top:3px;left:3px;width:20px;height:20px;border-radius:50%;background:var(--card);transition:.15s}
.sw:checked::after{left:21px}
.grid2{display:grid;grid-template-columns:1fr 1fr;gap:12px}
footer{position:fixed;left:0;right:0;bottom:0;background:var(--card);border-top:1px solid var(--line);padding:12px 16px}
footer .in{max-width:720px;margin:0 auto;display:flex;align-items:center;gap:12px}
#msg{color:var(--mute);font-size:13px;flex:1}
a{color:inherit}
</style></head><body><main>
<h1><svg viewBox="0 0 50 30"><path d="M0 30 18 0l18 30zM22 30l13-18 15 18z" fill="currentColor"/></svg>SOTA TRMNL</h1>
<div class="status" id="dev">Loading…</div>

<div class="card">
  <img class="preview" id="shot" alt="Current screen">
  <div class="row" style="margin-top:10px">
    <span class="status" id="upd"></span>
    <span style="margin-left:auto"></span>
    <button class="btn" id="refresh">Check for spots now</button>
  </div>
</div>

<div class="card">
  <h2>Filter presets</h2>
  <div class="status" style="margin:-4px 0 12px">Press the button on the TRMNL to cycle through presets; after power-on or a restart it starts on the default (★). Leave a name blank to skip that slot.</div>
  <div class="tabs" id="tabs"></div>
  <div id="editor"></div>
</div>

<div class="card">
  <h2>Display</h2>
  <label class="toggle"><span>One row per activation<small>Show only the latest spot for each activator and summit</small></span><input type="checkbox" class="sw" data-k="collapse"></label>
  <label class="toggle"><span>Highlight new spots<small>Spots that arrived since the last screen are drawn white on black</small></span><input type="checkbox" class="sw" data-k="highlight"></label>
  <label class="toggle"><span>Hide RBNHole spots<small>Automated spots from the Reverse Beacon Network</small></span><input type="checkbox" class="sw" data-k="hideRbn"></label>
  <label class="toggle"><span>Hide activations that went QRT<small>Otherwise they're shown with a QRT tag</small></span><input type="checkbox" class="sw" data-k="hideQrt"></label>
  <div class="grid2">
    <div><label class="f">Show spots from the last</label>
      <select id="hours"><option value="1">1 hour</option><option value="3">3 hours</option><option value="6">6 hours</option><option value="12">12 hours</option><option value="24">24 hours</option><option value="48">48 hours</option></select></div>
    <div><label class="f">When always on, check every</label>
      <select id="poll"><option value="15">15 seconds</option><option value="30">30 seconds</option><option value="60">1 minute</option><option value="120">2 minutes</option><option value="300">5 minutes</option></select></div>
  </div>
</div>

<div class="card">
  <h2>Clock</h2>
  <label class="f" style="margin-top:0">Local time zone (shown next to UTC in the bottom bar)</label>
  <select id="tz"></select>
</div>

<div class="card">
  <h2>Power</h2>
  <div class="grid2">
    <div><label class="f" style="margin-top:0">Mode</label>
      <select id="power"><option value="auto">Automatic: always on with USB, sleep on battery</option><option value="always">Always on</option><option value="sleep">Always sleep between checks</option></select></div>
    <div><label class="f" style="margin-top:0">While sleeping, check every</label>
      <select id="sleepPoll"><option value="60">1 minute</option><option value="120">2 minutes</option><option value="300">5 minutes</option><option value="600">10 minutes</option><option value="900">15 minutes</option></select></div>
  </div>
  <div class="status" style="margin-top:10px">While sleeping, this page is only reachable for 3 minutes after you press the button (each press also switches preset).</div>
</div>

<div class="card">
  <h2>Recent events</h2>
  <div class="status" id="evinfo"></div>
  <pre id="events" style="font:12px/1.5 ui-monospace,Menlo,monospace;white-space:pre-wrap;margin:8px 0 0;max-height:260px;overflow:auto"></pre>
  <details style="margin-top:10px"><summary class="status">Every wake (last ~2 h, lost if the battery runs flat)</summary>
  <pre id="wakes" style="font:12px/1.5 ui-monospace,Menlo,monospace;white-space:pre;margin:8px 0 0;max-height:260px;overflow:auto"></pre></details>
  <details style="margin-top:6px"><summary class="status">Battery every 15 min (last 12 h, kept through a flat battery)</summary>
  <pre id="battery" style="font:12px/1.5 ui-monospace,Menlo,monospace;white-space:pre;margin:8px 0 0;max-height:260px;overflow:auto"></pre></details>
</div>

<div class="card">
  <h2>Device</h2>
  <div class="row">
    <button class="btn danger" id="forget">Forget Wi-Fi</button>
  </div>
</div>
</main>
<footer><div class="in"><span id="msg"></span><button class="btn primary" id="save">Save</button></div></footer>
<script>
const HF=["160m","80m","60m","40m","30m","20m","17m","15m","12m","10m"];
const VHF=["6m","4m","2m","1.25m","70cm","33cm","23cm"];
const MODES=["CW","SSB","FM","AM","Data","Other"];
// IANA name -> [label, POSIX TZ string the ESP32 understands]
const ZONES={
 "":["UTC only (no local time)",""],
 "Pacific/Honolulu":["Hawaii","HST10"],
 "America/Anchorage":["Alaska","AKST9AKDT,M3.2.0,M11.1.0"],
 "America/Los_Angeles":["US Pacific","PST8PDT,M3.2.0,M11.1.0"],
 "America/Phoenix":["Arizona","MST7"],
 "America/Denver":["US Mountain","MST7MDT,M3.2.0,M11.1.0"],
 "America/Chicago":["US Central","CST6CDT,M3.2.0,M11.1.0"],
 "America/New_York":["US Eastern","EST5EDT,M3.2.0,M11.1.0"],
 "America/Halifax":["Atlantic","AST4ADT,M3.2.0,M11.1.0"],
 "America/St_Johns":["Newfoundland","NST3:30NDT,M3.2.0,M11.1.0"],
 "America/Sao_Paulo":["Brazil (São Paulo)","<-03>3"],
 "Europe/London":["UK / Ireland / Portugal","GMT0BST,M3.5.0/1,M10.5.0"],
 "Europe/Berlin":["Central Europe","CET-1CEST,M3.5.0,M10.5.0/3"],
 "Europe/Helsinki":["Eastern Europe","EET-2EEST,M3.5.0/3,M10.5.0/4"],
 "Europe/Moscow":["Moscow","MSK-3"],
 "Asia/Dubai":["Gulf","<+04>-4"],
 "Asia/Kolkata":["India","IST-5:30"],
 "Asia/Bangkok":["Indochina","<+07>-7"],
 "Asia/Shanghai":["China / Taiwan / Singapore","CST-8"],
 "Asia/Tokyo":["Japan","JST-9"],
 "Asia/Seoul":["Korea","KST-9"],
 "Australia/Perth":["Western Australia","AWST-8"],
 "Australia/Adelaide":["South Australia","ACST-9:30ACDT,M10.1.0,M4.1.0/3"],
 "Australia/Brisbane":["Queensland","AEST-10"],
 "Australia/Sydney":["Eastern Australia","AEST-10AEDT,M10.1.0,M4.1.0/3"],
 "Pacific/Auckland":["New Zealand","NZST-12NZDT,M9.5.0,M4.1.0/3"],
};
function fillTz(){
  const sel=$("#tz"); if(sel.options.length) return;
  for(const [k,[label,posix]] of Object.entries(ZONES)){const o=document.createElement("option");o.value=posix;o.textContent=label+(posix?"  ("+posix.split(/[,0-9<-]/)[0]+")":"");sel.appendChild(o);}
  sel.onchange=()=>{S.tz=sel.value;markDirty();};
}
let S=null, edit=0, dirty=false;
const $=s=>document.querySelector(s);
const msg=t=>$("#msg").textContent=t;
function markDirty(){dirty=true;msg("Unsaved changes");}
function shot(){$("#shot").src="/screen.bmp?t="+Date.now();}
async function load(){
  const r=await fetch("/api/settings"); S=await r.json();
  edit=S.active; render(); shot();
  // First visit: suggest this browser's time zone.
  if(!S.tz){const z=ZONES[Intl.DateTimeFormat().resolvedOptions().timeZone]; if(z&&z[1]){S.tz=z[1];$("#tz").value=z[1];markDirty();msg("Time zone set from this browser — press Save");}}
}
function devLine(){
  const d=S.device||{}; const b=d.battery>=0?` · battery ${d.battery}%`:"";
  const pw=d.usbDetect===false?(d.batteryMv>0?` (${(d.batteryMv/1000).toFixed(2)} V)`:""):d.charging?" · charging":d.usb?" · USB power":" · on battery";
  const sl=d.sleeping?(d.awakeFor>0?` · asleep between checks (awake for ${d.awakeFor}s more)`:" · asleep between checks"):" · always on";
  $("#dev").textContent=`${d.ip||""} · ${d.ssid||""} (${d.rssi||"?"} dBm)${b}${pw}${sl} · v${d.version||""}`;
  $("#upd").textContent=d.status?`⚠ ${d.status}`:(d.lastFetch>=0?`Checked ${d.lastFetch}s ago · ${d.rows} rows shown`:"");
}
function chip(label,on,fn){const b=document.createElement("button");b.type="button";b.className="chip"+(on?" on":"");b.textContent=label;b.onclick=()=>{fn();markDirty();render();};return b;}
function toggle(arr,v){const i=arr.indexOf(v);i<0?arr.push(v):arr.splice(i,1);}
function render(){
  devLine();
  const tabs=$("#tabs"); tabs.innerHTML="";
  S.presets.forEach((p,i)=>{
    const t=document.createElement("button");
    t.className="tab"+(i==edit?" sel":"")+(i==S.active?" active":"");
    const sub=[i==S.active?"On display":"Preset "+(i+1)]; if(i==S.defaultPreset) sub.push("default");
    t.innerHTML=`<span class="dot"></span>${p.name?esc(p.name):"<i>Unused</i>"}<small>${sub.join(" · ")}</small>`;
    t.onclick=()=>{edit=i;render();};
    tabs.appendChild(t);
  });
  const p=S.presets[edit], ed=$("#editor"); ed.innerHTML="";
  const name=document.createElement("input"); name.type="text"; name.value=p.name; name.maxLength=22; name.placeholder="Preset name (blank = unused)";
  name.oninput=()=>{p.name=name.value;markDirty();renderTabsOnly();};
  ed.append(lbl("Name"),name);

  const bh=document.createElement("div"); bh.className="row"; bh.style.marginTop="14px";
  const bl=lbl("Bands"); bl.style.margin="0"; bh.appendChild(bl);
  const q=document.createElement("div"); q.className="quick";
  [["All",[...HF,...VHF,"other"]],["None",[]],["HF",HF],["VHF+",[...VHF,"other"]]].forEach(([t,v])=>{const b=document.createElement("button");b.type="button";b.textContent=t;b.onclick=()=>{p.bands=[...v];markDirty();render();};q.appendChild(b);});
  bh.appendChild(q); ed.appendChild(bh);
  ed.appendChild(group("HF",HF.map(b=>chip(b,p.bands.includes(b),()=>toggle(p.bands,b)))));
  ed.appendChild(group("VHF / UHF",[...VHF.map(b=>chip(b,p.bands.includes(b),()=>toggle(p.bands,b))),chip("Other",p.bands.includes("other"),()=>toggle(p.bands,"other"))]));

  const mh=document.createElement("div"); mh.className="row"; mh.style.marginTop="14px";
  const ml=lbl("Modes"); ml.style.margin="0"; mh.appendChild(ml);
  const mq=document.createElement("div"); mq.className="quick";
  [["All",MODES],["None",[]]].forEach(([t,v])=>{const b=document.createElement("button");b.type="button";b.textContent=t;b.onclick=()=>{p.modes=[...v];markDirty();render();};mq.appendChild(b);});
  mh.appendChild(mq); ed.appendChild(mh);
  const mc=document.createElement("div"); mc.className="chips"; mc.style.marginTop="8px";
  MODES.forEach(m=>mc.appendChild(chip(m=="Data"?"Data (FT8, PSK…)":m,p.modes.includes(m),()=>toggle(p.modes,m))));
  ed.appendChild(mc);

  const pre=document.createElement("input"); pre.type="text"; pre.value=p.prefixes; pre.maxLength=60; pre.placeholder="e.g. W7, VE7, HB9  (blank = everywhere)";
  pre.oninput=()=>{p.prefixes=pre.value;markDirty();};
  ed.append(lbl("Callsign or summit prefixes"),pre);

  const act=document.createElement("div"); act.className="row"; act.style.marginTop="14px";
  if(edit!=S.active&&p.name){const b=document.createElement("button");b.className="btn";b.textContent="Show this preset on the display";b.onclick=()=>{S.active=edit;markDirty();render();};act.appendChild(b);}
  if(p.name){
    if(edit==S.defaultPreset){const d=document.createElement("span");d.className="status";d.textContent="★ Default preset: shown after power-on or restart";act.appendChild(d);}
    else{const b=document.createElement("button");b.className="btn";b.textContent="Make this the default";b.onclick=()=>{S.defaultPreset=edit;markDirty();render();};act.appendChild(b);}
  }
  ed.appendChild(act);

  document.querySelectorAll(".sw").forEach(el=>{el.checked=!!S[el.dataset.k];el.onchange=()=>{S[el.dataset.k]=el.checked;markDirty();};});
  const auto=$("#power option[value=auto]"); if(auto&&S.device&&S.device.usbDetect===false) auto.remove();
  fillTz();
  if(S.tz && ![...$("#tz").options].some(o=>o.value===S.tz)){const o=document.createElement("option");o.value=S.tz;o.textContent="Custom ("+S.tz+")";$("#tz").appendChild(o);}
  $("#tz").value=S.tz||"";
  $("#hours").value=S.hours; $("#poll").value=S.poll; $("#power").value=S.power; $("#sleepPoll").value=S.sleepPoll;
}
function renderTabsOnly(){const t=$("#tabs").children[edit]; if(t) t.childNodes[1].textContent=S.presets[edit].name||"Unused";}
function lbl(t){const l=document.createElement("label");l.className="f";l.textContent=t;return l;}
function group(t,chips){const d=document.createElement("div");const g=document.createElement("div");g.className="group";g.textContent=t;const c=document.createElement("div");c.className="chips";chips.forEach(x=>c.appendChild(x));d.append(g,c);return d;}
function esc(s){return s.replace(/[&<>"]/g,c=>({"&":"&amp;","<":"&lt;",">":"&gt;",'"':"&quot;"}[c]));}
$("#hours").onchange=e=>{S.hours=+e.target.value;markDirty();};
$("#poll").onchange=e=>{S.poll=+e.target.value;markDirty();};
$("#power").onchange=e=>{S.power=e.target.value;markDirty();};
$("#sleepPoll").onchange=e=>{S.sleepPoll=+e.target.value;markDirty();};
$("#save").onclick=async()=>{
  const body={...S}; delete body.device;
  msg("Saving…");
  const r=await fetch("/api/settings",{method:"POST",headers:{"Content-Type":"application/json"},body:JSON.stringify(body)});
  if(!r.ok){msg("Save failed: "+await r.text());return;}
  dirty=false; msg("Saved. The display updates in a few seconds."); S=await r.json(); render(); setTimeout(shot,5000);
};
$("#refresh").onclick=async()=>{msg("Checking SOTA…");await fetch("/api/refresh",{method:"POST"});setTimeout(()=>{load();msg("");},5000);};
$("#forget").onclick=async()=>{if(!confirm("Forget Wi-Fi and restart into setup mode?"))return;await fetch("/api/forget-wifi",{method:"POST"});msg("Restarting into setup mode — join the SOTA-TRMNL Wi-Fi network.");};
window.onbeforeunload=()=>dirty?true:undefined;
// Background refresh. Only counts as "in use" (keeps the device awake) if you touched
// the page in the last 2 min and it's visible; a forgotten tab lets the device sleep.
let lastInput=Date.now();
["pointerdown","keydown","input"].forEach(ev=>addEventListener(ev,()=>{lastInput=Date.now();},true));
document.addEventListener("visibilitychange",()=>{if(!document.hidden)lastInput=Date.now();});
setInterval(async()=>{if(dirty||document.hidden)return;const using=Date.now()-lastInput<120000;try{const r=await fetch("/api/settings"+(using?"":"?poll=1"));const n=await r.json();const changed=n.device&&S.device&&n.device.hash!==S.device.hash;S=n;devLine();if(changed)shot();}catch(e){}},15000);
async function loadEvents(){
  try{
    const r=await fetch("/api/log"); const L=await r.json();
    const when=t=>t?new Date(t*1000).toLocaleString([], {month:"short",day:"numeric",hour:"2-digit",minute:"2-digit",second:"2-digit"}):"(no clock)";
    const volts=mv=>mv?(mv/1000).toFixed(2)+" V":"—";
    const prev=L.prevRun?` · before the last restart it was last seen ${when(L.prevRun.t)} at ${volts(L.prevRun.mv)}`:"";
    $("#evinfo").textContent=`${L.sinceBoot} wakes since the last restart${prev} · newest last`;
    $("#events").textContent=L.events.map(e=>when(e.t)+"  "+e.msg).join("\n")||"(empty)";
    const CAUSE=["restart","timer","button"];
    const W=L.wakes||[];
    // awake 0 on an older entry = that wake never got to sleep (reset, crash or power loss)
    $("#wakes").textContent=W.map(([t,mv,ds,c,f],i)=>[when(t),(CAUSE[c]||"?").padEnd(7),volts(mv).padStart(6),(ds||i==W.length-1?(ds/10).toFixed(1)+" s":"didn't finish").padStart(7),
      [f&1?"redraw":"",f&2?"download":"",f&4?"SOTA failed":"",f&8?"Wi-Fi failed":""].filter(Boolean).join(", ")].join("  ")).join("\n")||"(empty)";
    $("#battery").textContent=(L.battery||[]).map(([t,mv])=>when(t)+"  "+volts(mv)).join("\n")||"(none yet: one reading per 15 min)";
  }catch(e){}
}
load(); loadEvents(); setInterval(()=>{if(!document.hidden)loadEvents();},20000);
</script></body></html>)HTML";

static const char PORTAL_HTML_HEAD[] = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>SOTA TRMNL setup</title>
<style>
body{margin:0;background:#f4f4f1;color:#141414;font:16px/1.45 -apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif}
main{max-width:440px;margin:0 auto;padding:24px 16px}
h1{font-size:22px;margin:0 0 4px}
p{color:#6b6b66;margin:0 0 18px}
.card{background:#fff;border:1px solid #deded8;border-radius:14px;padding:16px}
label{display:block;font-size:13px;color:#6b6b66;margin:12px 0 6px}
input,select{width:100%;padding:12px;border:1px solid #deded8;border-radius:10px;font:inherit;box-sizing:border-box;background:#fff}
button{width:100%;margin-top:18px;padding:13px;border:0;border-radius:10px;background:#141414;color:#fff;font:inherit;font-weight:600}
</style></head><body><main>
<h1>Connect your TRMNL</h1>
<p>Pick the Wi-Fi network it should use to fetch SOTA spots.</p>
<div class="card"><form method="post" action="/wifi">
)HTML";

static const char PORTAL_HTML_TAIL[] = R"HTML(
<label>Password</label><input name="pass" type="password" autocomplete="off">
<button type="submit">Connect</button>
</form></div></main></body></html>)HTML";
