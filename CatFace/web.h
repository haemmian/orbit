// web.h - Orbit's own little website. Orbit opens its own Wi-Fi network
// ("Orbit-Cat"); the phone joins it by scanning the QR code on the Website
// screen, and the page opens by itself (captive portal) or at http://orbit.cat.
// After the PIN, the page shows the battery and the settings, and can set
// Orbit's clock from the phone.
//
// No internet and no home Wi-Fi password needed. The Wi-Fi switches off again
// 10 minutes after the last phone visit, to save battery.
#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>

// Implemented in CatFace.ino
void webStatusJson(String& out);
bool webSet(const String& key, int value);
void webSetTime(int64_t unixSeconds, int offsetMinutes);

namespace web {

const char* SSID = "Orbit-Cat";
constexpr uint32_t IDLE_OFF_MS = 10UL * 60 * 1000;

WebServer server(80);
DNSServer dns;
bool on = false;
String pin, apPass, token;
uint32_t lastUseMs = 0, lockUntil = 0;
int wrongTries = 0;

const char PAGE[] PROGMEM = R"HTML(<!doctype html>
<html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Orbit</title><style>
*{box-sizing:border-box}body{margin:0;background:#000;color:#f5f4ee;font:17px/1.4 system-ui,sans-serif;padding:18px;max-width:520px;margin:auto}
h1{font:900 46px Impact,'Arial Black',sans-serif;letter-spacing:1px;margin:8px 0 18px;transform:rotate(-3deg)}
h1 span{display:inline-block;padding:0 7px;margin:0 2px;background:#f5f4ee;color:#000;transform:rotate(4deg)}
h1 span:nth-child(2n){background:#e81020;color:#fff;transform:rotate(-5deg)}
h1 span:nth-child(3n){background:#000;color:#fff;outline:3px solid #f5f4ee;transform:rotate(2deg)}
.card{background:#e81020;color:#fff;padding:16px 18px;margin:0 0 22px;transform:skewX(-6deg);box-shadow:7px 8px 0 #69000c}
.card>*{transform:skewX(6deg)}.card.w{background:#f5f4ee;color:#000}
h2{font:900 22px Impact,'Arial Black',sans-serif;margin:0 0 10px;letter-spacing:1px}
.big{font:900 64px Impact,'Arial Black',sans-serif;line-height:1}
label{display:block;margin:12px 0 4px;font-weight:700}
input[type=range]{width:100%;accent-color:#000}
select,input,button{font:inherit;padding:10px 12px;border:0;border-radius:0}
button{background:#000;color:#fff;font-weight:800;letter-spacing:.5px;padding:12px 18px;margin-top:12px;cursor:pointer}
.w button{background:#e81020}.row{display:flex;gap:10px;align-items:center;justify-content:space-between}
#login input{width:100%;font-size:28px;text-align:center;letter-spacing:10px}
.muted{opacity:.75;font-size:14px}.hide{display:none}
</style></head><body>
<h1><span>O</span><span>R</span><span>B</span><span>I</span><span>T</span></h1>
<div id="login" class="card w"><div><h2>PIN</h2>
<input id="pin" type="password" inputmode="numeric" autocomplete="off" placeholder="····">
<button onclick="login()">OPEN</button><p id="err" class="muted"></p></div></div>
<div id="app" class="hide">
<div class="card"><div><h2>BATTERY</h2><div class="row"><div class="big" id="pct">--</div>
<div id="bstate" style="text-align:right"></div></div></div></div>
<div class="card w"><div><h2>SETTINGS</h2>
<label>Brightness <span id="bv"></span></label><input id="br" type="range" min="1" max="5" onchange="set('brightness',this.value-1)">
<label>Sleep after</label><select id="sl" onchange="set('sleep',this.value)">
<option value="0">1 minute</option><option value="1">2 minutes</option><option value="2">5 minutes</option>
<option value="3">10 minutes</option><option value="4">30 minutes</option><option value="5">Never</option></select>
<label><input id="he" type="checkbox" onchange="set('hearing',this.checked?1:0)"> Hearing (react to claps and loud sounds)</label>
</div></div>
<div class="card"><div><h2>CLOCK</h2><div id="clk" class="muted"></div>
<button onclick="setTime()">SET ORBIT'S CLOCK FROM THIS PHONE</button></div></div>
<div class="card w"><div><h2>WI-FI</h2><p class="muted">Orbit's Wi-Fi turns itself off 10 minutes after your last visit.</p>
<button onclick="post('/api/wifioff','')">TURN WI-FI OFF NOW</button></div></div>
</div>
<script>
let tok=localStorage.getItem('orbit')||'';
function h(){return{'X-Orbit':tok,'Content-Type':'application/x-www-form-urlencoded'}}
async function post(u,b){const r=await fetch(u,{method:'POST',headers:h(),body:b});if(r.status==401){show(false);}return r}
function show(a){document.getElementById('login').classList.toggle('hide',a);document.getElementById('app').classList.toggle('hide',!a)}
async function login(){const r=await fetch('/api/login',{method:'POST',headers:h(),body:'pin='+encodeURIComponent(pin.value)});
 const j=await r.json();if(j.ok){tok=j.token;localStorage.setItem('orbit',tok);show(true);poll()}else{err.textContent=j.msg||'Wrong PIN'}}
async function set(k,v){await post('/api/set',k+'='+v);poll()}
async function setTime(){const n=new Date();await post('/api/time','t='+Math.floor(n/1000)+'&o='+(-n.getTimezoneOffset()));poll()}
async function poll(){const r=await fetch('/api/status',{headers:h()});if(r.status==401){show(false);return}show(true);const s=await r.json();
 pct.textContent=s.percent<0?'--':s.percent+'%';
 bstate.innerHTML=(s.charging?'Charging':s.usb?'Plugged in':'On battery')+'<br><span class=muted>'+(s.mv/1000).toFixed(2)+' V</span>';
 if(document.activeElement!==br)br.value=s.brightness+1;bv.textContent=(s.brightness+1)+'/5';
 if(document.activeElement!==sl)sl.value=s.sleep;he.checked=!!s.hearing;
 clk.textContent=s.time?('Orbit thinks it is '+s.time):'Orbit does not know the time yet.'}
poll();setInterval(poll,4000);
</script></body></html>)HTML";

bool authed() {
  if (token.isEmpty()) return false;
  if (server.header("X-Orbit") == token) return true;
  String c = server.header("Cookie");
  return c.indexOf("orbit=" + token) >= 0;
}

void redirectHome() {
  server.sendHeader("Location", "http://orbit.cat/", true);
  server.send(302, "text/plain", "");
}

void handleLogin() {
  lastUseMs = millis();
  if ((int32_t)(lockUntil - millis()) > 0) {
    server.send(200, "application/json", "{\"ok\":false,\"msg\":\"Too many tries, wait 30 s\"}");
    return;
  }
  if (server.arg("pin") != pin) {
    if (++wrongTries >= 5) { wrongTries = 0; lockUntil = millis() + 30000; }
    server.send(200, "application/json", "{\"ok\":false}");
    return;
  }
  wrongTries = 0;
  if (token.isEmpty()) {
    char t[17];
    snprintf(t, sizeof t, "%08lx%08lx", (unsigned long)esp_random(), (unsigned long)esp_random());
    token = t;
  }
  server.sendHeader("Set-Cookie", "orbit=" + token + "; Path=/; Max-Age=86400");
  server.send(200, "application/json", "{\"ok\":true,\"token\":\"" + token + "\"}");
}

void handleStatus() {
  lastUseMs = millis();
  if (!authed()) { server.send(401, "text/plain", "PIN"); return; }
  String j;
  webStatusJson(j);
  server.send(200, "application/json", j);
}

void handleSet() {
  lastUseMs = millis();
  if (!authed()) { server.send(401, "text/plain", "PIN"); return; }
  bool ok = true;
  for (int i = 0; i < server.args(); i++) {
    if (server.argName(i) == "plain") continue;
    ok &= webSet(server.argName(i), server.arg(i).toInt());
  }
  server.send(ok ? 200 : 400, "text/plain", ok ? "ok" : "bad");
}

void handleTime() {
  lastUseMs = millis();
  if (!authed()) { server.send(401, "text/plain", "PIN"); return; }
  int64_t t = atoll(server.arg("t").c_str());
  if (t < 1700000000LL) { server.send(400, "text/plain", "bad time"); return; }
  webSetTime(t, server.arg("o").toInt());
  server.send(200, "text/plain", "ok");
}

void stop();

void handleWifiOff() {
  if (!authed()) { server.send(401, "text/plain", "PIN"); return; }
  server.send(200, "text/plain", "bye");
  delay(200);
  stop();
}

void start(const String& pinCode, const String& wifiPassword) {
  if (on) { lastUseMs = millis(); return; }
  pin = pinCode;
  apPass = wifiPassword;
  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(IPAddress(192, 168, 4, 1), IPAddress(192, 168, 4, 1),
                    IPAddress(255, 255, 255, 0));
  WiFi.softAP(SSID, apPass.c_str());
  dns.setErrorReplyCode(DNSReplyCode::NoError);
  dns.start(53, "*", WiFi.softAPIP());   // every name (orbit.cat too) points at Orbit
  static bool routes = false;
  if (!routes) {
    routes = true;
    static const char* hdrs[] = {"Cookie", "X-Orbit"};
    server.collectHeaders(hdrs, 2);
    server.on("/", HTTP_GET, [] { lastUseMs = millis(); server.send_P(200, "text/html", PAGE); });
    server.on("/api/login", HTTP_POST, handleLogin);
    server.on("/api/status", HTTP_GET, handleStatus);
    server.on("/api/set", HTTP_POST, handleSet);
    server.on("/api/time", HTTP_POST, handleTime);
    server.on("/api/wifioff", HTTP_POST, handleWifiOff);
    // Phones test for internet with these; answering with our page makes the
    // "sign in to network" page pop up on its own.
    server.onNotFound([] { lastUseMs = millis(); redirectHome(); });
  }
  server.begin();
  on = true;
  lastUseMs = millis();
  Serial.printf("web: Wi-Fi \"%s\" on, http://orbit.cat (192.168.4.1)\n", SSID);
}

void stop() {
  if (!on) return;
  server.stop();
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_OFF);
  on = false;
  Serial.println("web: Wi-Fi off");
}

int phones() { return on ? WiFi.softAPgetStationNum() : 0; }

void loop() {
  if (!on) return;
  dns.processNextRequest();
  server.handleClient();
  if (phones() > 0) lastUseMs = millis();   // a phone still connected counts as use
  if (millis() - lastUseMs > IDLE_OFF_MS) stop();
}

}  // namespace web
