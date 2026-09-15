#pragma once
// The status page, served from flash. Self-contained: it is opened from a phone in front of
// the frame, and a CDN round trip is the one thing that would make it hang. Everything shown
// arrives through textContent, never innerHTML.

namespace inkwall::web {

constexpr const char PAGE_HTML[] = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ink-wall</title>
<style>
:root{--bg:#0e1116;--card:#171c24;--line:#262d38;--fg:#e6eaf0;--dim:#8b95a5;--ok:#3ddc84;--warn:#f0b429;--bad:#ff6b6b}
*{box-sizing:border-box}
body{margin:0;padding:16px;background:var(--bg);color:var(--fg);font:15px/1.45 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif}
main{max-width:640px;margin:0 auto}
h1{font-size:14px;letter-spacing:.14em;text-transform:uppercase;color:var(--dim);margin:0 0 12px;display:flex;gap:10px}
h1 span{margin-left:auto;letter-spacing:0;text-transform:none}
h2{font-size:12px;letter-spacing:.12em;text-transform:uppercase;color:var(--dim);margin:0 0 8px}
.card{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:12px 14px;margin-bottom:12px}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(240px,1fr));gap:2px 16px}
.grid div{display:flex;justify-content:space-between;gap:8px;border-bottom:1px solid var(--line);padding:4px 0}
.grid span{color:var(--dim)}
.grid b{text-align:right;overflow-wrap:anywhere}
.ok{color:var(--ok)}.warn{color:var(--warn)}.bad{color:var(--bad)}
pre{margin:0;white-space:pre-wrap;word-break:break-word;font:12px/1.4 ui-monospace,Menlo,Consolas,monospace;max-height:340px;overflow:auto}
</style></head><body><main>
<h1>ink-wall <span id="stale">connecting</span></h1>
<div class="card"><h2>Picture</h2><div class="grid" id="picture"></div></div>
<div class="card"><h2>Guard</h2><div class="grid" id="guard"></div></div>
<div class="card"><h2>Climate</h2><div class="grid" id="climate"></div></div>
<div class="card"><h2>Uploads</h2><div class="grid" id="uploads"></div></div>
<div class="card"><h2>Network, clock and MQTT</h2><div class="grid" id="net"></div></div>
<div class="card"><h2>Device</h2><div class="grid" id="device"></div></div>
<div class="card"><h2>Errors</h2><pre id="errors"></pre></div>
<div class="card"><h2>Log</h2><pre id="log"></pre></div>
</main><script>
const $=id=>document.getElementById(id);
function rows(el,items){el.replaceChildren(...items.map(([k,v,c])=>{const d=document.createElement("div"),a=document.createElement("span"),b=document.createElement("b");a.textContent=k;b.textContent=v;if(c)b.className=c;d.append(a,b);return d}))}
const dur=s=>{if(s===null||s===undefined)return"-";s=Math.max(0,Math.floor(s));const d=Math.floor(s/86400),h=Math.floor(s%86400/3600),m=Math.floor(s%3600/60);return(d?d+"d ":"")+(d||h?h+"h ":"")+m+"m "+s%60+"s"};
const ago=s=>s===null||s===undefined?"never":dur(s)+" ago";
const deg=v=>v===null?"no reading":v.toFixed(1)+" °C";
const pct=v=>v===null?"no reading":v.toFixed(1)+" %";
async function status(){
 try{
  const s=await (await fetch("/api/status",{cache:"no-store"})).json();
  const waiting=s.pending_crc!==null;
  rows($("picture"),[["on the glass",s.label||"(unknown)"],["frame on glass",s.shown_crc],
   ["waiting to paint",waiting?(s.pending_label||"(no label)")+" · "+s.pending_crc:"nothing",waiting?"warn":"ok"],
   ["waiting for",waiting?dur(s.pending_age_s):"-"],["paints in",waiting?(s.paint_in_s>0?dur(s.paint_in_s):"when the guard allows"):"-"],
   ["loaded from",s.source],["held in flash",s.held_crc==="00000000"?"none":s.held_crc,s.held_crc==="00000000"?"warn":""]]);
  rows($("guard"),[["verdict",s.verdict||"not checked yet",s.verdict==="allow"?"ok":""],["hold",s.hold||"-",s.hold==="CRITICAL"?"bad":s.hold==="due"?"warn":""],
   ["since last refresh",dur(s.since_last_s)],["keepalive in",dur(s.keepalive_in_s)],
   ["refreshes (odometer)",s.odometer],["today",s.day_count],["lockout",s.locked?"LOCKED":"no",s.locked?"bad":"ok"],
   ["painting",s.painting_enabled?"enabled":"DISABLED",s.painting_enabled?"ok":"bad"],["backoff",s.retry_in_s>0?dur(s.retry_in_s):"none",s.retry_in_s>0?"warn":""]]);
  rows($("climate"),[["room",deg(s.room_temp_c)],["humidity",pct(s.room_humidity)],["heat index",deg(s.heat_index_c)],
   ["sensor (guard)",deg(s.sensor_temp_c),s.sensor_temp_c===null?"bad":""],["sensor humidity",pct(s.sensor_humidity)],
   ["correction","−"+s.warmth_c.toFixed(1)+" °C"],["last paint",ago(s.since_paint_s)],["failed reads",s.sensor_failures,s.sensor_failures?"warn":""]]);
  rows($("uploads"),[["last",s.last_upload||"none yet",s.last_upload&&s.last_upload!=="accepted"?"bad":""],["from",s.last_upload_from||"-"],
   ["when",s.last_upload?ago(s.last_upload_age_s):"-"],["accepted",s.uploads_accepted],["rejected",s.uploads_rejected,s.uploads_rejected?"warn":""]]);
  rows($("net"),[["wifi",s.wifi?"up":"down",s.wifi?"ok":"bad"],["ip",s.ip||"-"],["signal",s.wifi?s.rssi+" dBm":"-"],
   ["clock",s.clock_trusted?new Date(s.now_unix*1000).toISOString().replace("T"," ").slice(0,19)+" UTC":"not trusted yet",s.clock_trusted?"ok":"warn"],
   ["mqtt",s.mqtt,s.mqtt==="connected"?"ok":"warn"],["last publish",ago(s.mqtt_publish_age_s)],["reconnects",s.mqtt_reconnects]]);
  rows($("device"),[["build",s.build],["uptime",dur(s.uptime_s)],["reset",s.reset,/PANIC|WATCHDOG|BROWNOUT/.test(s.reset)?"bad":""],
   ["heap",s.heap+" B"],["psram free",s.psram_free+" B"],["errors logged",s.errors,s.errors?"warn":""]]);
  $("stale").textContent="updated "+new Date().toLocaleTimeString();$("stale").className="";
 }catch(e){$("stale").textContent="unreachable (a paint holds the frame for ~30 s)";$("stale").className="warn"}
}
async function text(url,el){try{const t=await (await fetch(url,{cache:"no-store"})).text();const p=$(el),end=p.scrollTop+p.clientHeight>=p.scrollHeight-4;p.textContent=t||"(none)";if(end)p.scrollTop=p.scrollHeight}catch(e){}}
function tick(){status();text("/errors","errors");text("/log","log")}
tick();setInterval(tick,5000);
</script></body></html>
)HTML";

}  // namespace inkwall::web
