#pragma once
#include <pgmspace.h>

// =========================================================================
// Страница настройки Wi-Fi в режиме точки доступа (http://192.168.4.1)
// =========================================================================
const char AP_PORTAL_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="ru">
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1.0">
  <title>Настройка Wi-Fi — ESP32 Radio</title>
  <style>
    *, *::before, *::after { box-sizing: border-box; -webkit-tap-highlight-color: transparent; }
    :root { --bg: #0c1729; --card: #152540; --accent: #38bdf8; --ok: #10b981; --danger: #ef4444; --text: #f1f5f9; --muted: #94a3b8; }
    body { font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif; background: var(--bg); color: var(--text); margin: 0; padding: 14px; display: flex; justify-content: center; }
    .container { width: 100%; max-width: 520px; }
    .card { background: var(--card); border-radius: 14px; padding: 16px; margin-bottom: 13px; box-shadow: 0 4px 14px rgba(0,0,0,0.35); border: 1px solid #22385c; }
    h1 { margin: 0 0 6px 0; font-size: 1.2rem; color: var(--accent); }
    h2 { margin: 0 0 10px 0; font-size: 1.02rem; color: var(--accent); display: flex; justify-content: space-between; align-items: center; }
    p.sub { margin: 0 0 10px 0; font-size: 0.86rem; color: var(--muted); line-height: 1.38; }
    .form-group { display: flex; flex-direction: column; gap: 9px; }
    .row { display: flex; gap: 8px; }
    input[type="text"], input[type="password"] { flex: 1; background: #0f1d33; border: 1px solid #29426b; color: var(--text); padding: 11px 12px; border-radius: 9px; font-size: 0.95rem; min-width: 0; }
    button { background: var(--accent); color: #061322; border: none; padding: 11px 14px; border-radius: 9px; font-weight: 600; cursor: pointer; font-size: 0.92rem; }
    button.ok { background: var(--ok); color: #fff; }
    button.sec { background: #1e3252; color: #e2e8f0; padding: 8px 12px; font-size: 0.84rem; }
    button.del { background: var(--danger); color: #fff; padding: 6px 10px; font-size: 0.84rem; }
    .item { display: flex; justify-content: space-between; align-items: center; padding: 10px 0; border-bottom: 1px solid #22385c; gap: 8px; }
    .item:last-child { border-bottom: none; }
    .net-name { font-weight: 600; cursor: pointer; }
    .net-name:hover { color: var(--accent); }
    .meta { font-size: 0.82rem; color: var(--muted); }
    .msg { font-size: 0.86rem; margin-top: 8px; color: #86efac; min-height: 1.1em; }
    .scroll { max-height: 260px; overflow-y: auto; }
  </style>
</head>
<body>
<div class="container">
  <div class="card">
    <h1>Настройка Wi-Fi (ESP32 Radio)</h1>
    <p class="sub">Добавьте вашу сеть 2.4 ГГц. Данные сохраняются в энергонезависимую память ESP32.</p>
    <div class="form-group">
      <input type="text" id="ssid" placeholder="Имя сети Wi-Fi (SSID)">
      <input type="password" id="pass" placeholder="Пароль Wi-Fi (оставьте пустым для открытой сети)">
      <div class="row">
        <button class="ok" style="flex:1" onclick="saveAndConnect(true)">Сохранить и подключиться</button>
        <button class="sec" onclick="saveAndConnect(false)">Только сохранить</button>
      </div>
    </div>
    <div class="msg" id="statusMsg"></div>
  </div>

  <div class="card">
    <h2>
      <span>Доступные сети (2.4 ГГц)</span>
      <button class="sec" onclick="scanWifi()">🔍 Сканировать</button>
    </h2>
    <div id="scanList" class="scroll"><div class="meta">Нажмите «Сканировать» для поиска сетей...</div></div>
  </div>

  <div class="card">
    <h2>
      <span>Сохранённые сети</span>
      <button class="ok" style="padding:8px 12px;font-size:0.84rem;" onclick="connectNow()">Подключиться ▶</button>
    </h2>
    <div id="savedList"><div class="meta">Загрузка...</div></div>
  </div>
</div>

<script>
function esc(s) {
  return String(s || '').replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
}

function pickSsid(name) {
  document.getElementById('ssid').value = name;
  document.getElementById('pass').focus();
}

async function scanWifi() {
  const el = document.getElementById('scanList');
  el.innerHTML = '<div class="meta">Сканирование эфира (3–4 сек)...</div>';
  try {
    const res = await fetch('/api/wifi/scan');
    const nets = await res.json();
    if (!nets || nets.length === 0) {
      el.innerHTML = '<div class="meta">Сети не найдены</div>';
      return;
    }
    el.innerHTML = '';
    nets.forEach(n => {
      const lock = n.enc ? '🔒 ' : '🔓 ';
      el.innerHTML += `
        <div class="item">
          <div class="net-name" onclick="pickSsid('${esc(n.ssid).replace(/'/g, "\\'")}')">${lock}${esc(n.ssid)}</div>
          <div class="meta">${n.rssi} dBm</div>
        </div>`;
    });
  } catch (e) {
    el.innerHTML = '<div class="meta">Ошибка сканирования</div>';
  }
}

async function loadSaved() {
  const el = document.getElementById('savedList');
  try {
    const res = await fetch('/api/wifi/list');
    const nets = await res.json();
    if (!nets || nets.length === 0) {
      el.innerHTML = '<div class="meta">Сохранённых сетей пока нет</div>';
      return;
    }
    el.innerHTML = '';
    nets.forEach((n, idx) => {
      el.innerHTML += `
        <div class="item">
          <div class="net-name">${idx + 1}. ${esc(n.ssid)}</div>
          <button class="del" onclick="delSaved(${idx})">✕</button>
        </div>`;
    });
  } catch (e) {}
}

async function saveAndConnect(doConnect) {
  const ssid = document.getElementById('ssid').value.trim();
  const pass = document.getElementById('pass').value;
  if (!ssid) return alert('Введите имя сети (SSID)');
  const msg = document.getElementById('statusMsg');
  msg.textContent = 'Сохранение...';
  await fetch('/api/wifi/save', {
    method: 'POST',
    headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
    body: 'ssid=' + encodeURIComponent(ssid) + '&pass=' + encodeURIComponent(pass) + '&connect=' + (doConnect ? '1' : '0')
  });
  document.getElementById('pass').value = '';
  if (doConnect) {
    msg.textContent = 'Сеть сохранена! ESP32 отключает точку доступа и подключается к «' + ssid + '»...';
  } else {
    msg.textContent = 'Сеть «' + ssid + '» сохранена.';
    loadSaved();
  }
}

async function delSaved(idx) {
  await fetch('/api/wifi/del?id=' + idx, { method: 'POST' });
  loadSaved();
}

async function connectNow() {
  document.getElementById('statusMsg').textContent = 'Подключение к сохранённой сети...';
  await fetch('/api/wifi/connect', { method: 'POST' });
}

loadSaved();
</script>
</body>
</html>
)rawliteral";

// =========================================================================
// Основной веб-интерфейс (http://radio.local или IP в локальной сети)
// =========================================================================
const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="ru">
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1.0">
  <title>ESP32 Радио + Яндекс + Облако Mail.ru + MP3 / USB</title>
  <style>
    *, *::before, *::after { box-sizing: border-box; -webkit-tap-highlight-color: transparent; }
    :root { --bg: #0c1729; --card: #152540; --subcard: #0f1d33; --accent: #38bdf8; --ym: #ffcc00; --mr: #0077ff; --wa: #22c55e; --wa-gold: #eab308; --danger: #ef4444; --ok: #10b981; --warn: #f59e0b; --text: #f1f5f9; --muted: #94a3b8; }
    body { font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif; background: var(--bg); color: var(--text); margin: 0; padding: 12px; display: flex; justify-content: center; }
    .container { width: 100%; max-width: 580px; }
    .card { background: var(--card); border-radius: 14px; padding: 15px; margin-bottom: 12px; box-shadow: 0 4px 14px rgba(0,0,0,0.35); border: 1px solid #22385c; }
    .card.wa-card { background: #141a24; border: 1px solid #475569; }
    h2 { margin: 0 0 11px 0; font-size: 1.04rem; color: var(--accent); display: flex; justify-content: space-between; align-items: center; gap: 8px; }
    .card-desc { margin: 0; font-size: 0.85rem; color: var(--muted); line-height: 1.38; }
    .mode-tabs { display: grid; grid-template-columns: repeat(6, 1fr); gap: 6px; margin-bottom: 12px; }
    .mode-tabs button { background: #1e3252; color: #cbd5e1; padding: 10px 4px; border-radius: 10px; border: 1px solid #2b4570; font-weight: 600; font-size: 0.82rem; cursor: pointer; transition: background .15s, border-color .15s; }
    .mode-tabs button.active { background: var(--accent); color: #061322; border-color: var(--accent); }
    .mode-tabs button.active-ym { background: var(--ym); color: #111; border-color: var(--ym); }
    .mode-tabs button.active-mr { background: var(--mr); color: #fff; border-color: var(--mr); }
    .mode-tabs button.active-wa { background: var(--wa); color: #052e16; border-color: var(--wa); }
    @media (max-width: 480px) {
      body { padding: 10px; }
      .mode-tabs { grid-template-columns: repeat(3, 1fr); gap: 7px; }
      .mode-tabs button { font-size: 0.84rem; padding: 10px 6px; }
    }
    .now-wrap { display: flex; gap: 13px; align-items: center; margin-bottom: 13px; }
    .cover-img { width: 74px; height: 74px; border-radius: 10px; object-fit: cover; border: 1px solid #2b4570; background: #0b1424; display: none; flex-shrink: 0; }
    .now-meta { min-width: 0; flex: 1; }
    .now-playing { font-size: 1.06rem; font-weight: 700; margin-bottom: 4px; }
    .track { color: #e2e8f0; font-size: 0.93rem; min-height: 1.2em; margin-bottom: 4px; word-break: break-word; }
    .stream-meta { color: var(--muted); font-size: 0.82rem; }

    /* Ползунки (удобные для пальца на мобильных экранах) */
    input[type="range"] {
      -webkit-appearance: none;
      appearance: none;
      width: 100%;
      height: 28px;
      background: transparent;
      margin: 0;
      padding: 0;
      cursor: pointer;
      touch-action: pan-y;
    }
    input[type="range"]:focus { outline: none; }
    input[type="range"]::-webkit-slider-runnable-track {
      height: 6px;
      background: #22385c;
      border-radius: 999px;
      border: 1px solid #2f4b78;
    }
    input[type="range"]::-webkit-slider-thumb {
      -webkit-appearance: none;
      appearance: none;
      width: 22px;
      height: 22px;
      border-radius: 50%;
      background: var(--accent);
      border: 2px solid #0c1729;
      box-shadow: 0 2px 6px rgba(0,0,0,0.45);
      margin-top: -9px;
    }
    input[type="range"]::-moz-range-track {
      height: 6px;
      background: #22385c;
      border-radius: 999px;
      border: 1px solid #2f4b78;
    }
    input[type="range"]::-moz-range-thumb {
      width: 22px;
      height: 22px;
      border-radius: 50%;
      background: var(--accent);
      border: 2px solid #0c1729;
      box-shadow: 0 2px 6px rgba(0,0,0,0.45);
    }

    .vol-row { display: flex; align-items: center; gap: 9px; flex-wrap: wrap; }
    .vol-label { font-size: 0.88rem; white-space: nowrap; font-variant-numeric: tabular-nums; min-width: 78px; }
    .vol-row input[type="range"] { flex: 1; min-width: 120px; }
    .vol-btns { display: flex; align-items: center; gap: 6px; margin-left: auto; }

    .ctrl-bar { display: none; gap: 6px; margin-bottom: 12px; }
    .ctrl-bar.show { display: flex; }
    .ctrl-bar button { flex: 1; background: #1e3252; color: #fff; padding: 9px 4px; font-size: 0.82rem; }
    .ctrl-bar button.on { background: var(--mr); color: #fff; }
    .ctrl-bar button.on-wa { background: #15803d; color: #fff; }

    /* Настройки устройства и переключатели */
    .setting-list { display: flex; flex-direction: column; }
    .setting-row {
      display: flex;
      align-items: center;
      justify-content: space-between;
      gap: 12px;
      min-height: 44px;
      padding: 8px 2px;
      border-bottom: 1px solid #22385c;
      font-size: 0.94rem;
    }
    .setting-row:last-child { border-bottom: none; padding-bottom: 2px; }
    .source-controls {
      display: flex;
      align-items: center;
      gap: 8px;
      flex-shrink: 0;
    }
    .source-controls select {
      max-width: 150px;
      min-height: 34px;
      padding: 5px 8px;
      border: 1px solid #31517a;
      border-radius: 8px;
      background: #10223a;
      color: #e7eef7;
      font: inherit;
      font-size: 0.82rem;
    }
    .setting-group {
      background: var(--subcard);
      border: 1px solid #22385c;
      border-radius: 11px;
      padding: 6px 12px 10px;
      margin-top: 10px;
    }
    .setting-group .setting-row {
      border-bottom: 1px solid #1b2f4f;
      padding: 6px 0 8px;
      min-height: 40px;
    }
    .setting-range {
      display: flex;
      flex-direction: column;
      gap: 2px;
      padding-top: 8px;
    }
    .setting-range-head {
      display: flex;
      align-items: center;
      justify-content: space-between;
      gap: 10px;
      font-size: 0.86rem;
      color: #cbd5e1;
    }
    .setting-range-head b {
      color: var(--accent);
      font-variant-numeric: tabular-nums;
      font-size: 0.9rem;
    }
    .setting-select {
      width: 100%;
      min-height: 38px;
      margin-top: 8px;
      padding: 7px 10px;
      border: 1px solid #31517a;
      border-radius: 8px;
      background: #10223a;
      color: #e7eef7;
      font: inherit;
    }
    .setting-select-row {
      display: flex;
      align-items: center;
      gap: 10px;
      margin-top: 8px;
    }
    .setting-select-row > span {
      flex: 0 0 118px;
      color: #cbd5e1;
      font-size: 0.86rem;
    }
    .setting-select-row .setting-select {
      flex: 1;
      margin-top: 0;
    }
    .setting-group.disabled-controls .setting-select-row,
    .setting-group.disabled-controls .setting-range {
      opacity: 0.48;
    }
    .switch { position: relative; display: inline-block; width: 48px; height: 26px; flex-shrink: 0; }
    .switch input { opacity: 0; width: 0; height: 0; position: absolute; }
    .switch-track {
      position: absolute;
      inset: 0;
      cursor: pointer;
      background: #334155;
      border: 1px solid #475569;
      border-radius: 999px;
      transition: background .18s, border-color .18s;
    }
    .switch-track:before {
      content: "";
      position: absolute;
      width: 20px;
      height: 20px;
      left: 2px;
      top: 2px;
      background: #f8fafc;
      border-radius: 50%;
      box-shadow: 0 1px 3px rgba(0,0,0,0.4);
      transition: transform .18s;
    }
    .switch input:checked + .switch-track { background: #0d9488; border-color: #14b8a6; }
    .switch input:checked + .switch-track:before { transform: translateX(22px); }

    /* Эквалайзер: ровная двухстрочная сетка с четким интервалом и выравниванием цифр */
    #eqWebCard { display: flex; flex-direction: column; }
    .eq-control {
      background: var(--subcard);
      border: 1px solid #22385c;
      border-radius: 11px;
      padding: 9px 12px 7px;
      margin-bottom: 9px;
    }
    .eq-control.eq-loudness { margin-top: 2px; border-color: #29426b; }
    .eq-label {
      display: flex;
      align-items: center;
      justify-content: space-between;
      gap: 12px;
      margin-bottom: 2px;
      font-size: 0.92rem;
    }
    .eq-label span { color: var(--text); font-weight: 500; }
    .eq-label b {
      color: var(--accent);
      font-variant-numeric: tabular-nums;
      white-space: nowrap;
      font-size: 0.92rem;
      background: #152540;
      border: 1px solid #253d63;
      padding: 2px 8px;
      border-radius: 6px;
      min-width: 64px;
      text-align: center;
    }
    .eq-scale {
      display: flex;
      justify-content: space-between;
      font-size: 0.72rem;
      color: #64748b;
      margin-top: -2px;
      padding: 0 2px;
      font-variant-numeric: tabular-nums;
    }
    .eq-note { margin: 2px 0 10px; color: var(--muted); font-size: 0.82rem; line-height: 1.38; }

    .row { display: flex; gap: 8px; }
    .form-group { display: flex; flex-direction: column; gap: 8px; }
    input[type="text"], input[type="password"] { flex: 1; background: #0f1d33; border: 1px solid #29426b; color: var(--text); padding: 10px 11px; border-radius: 9px; font-size: 0.92rem; min-width: 0; }
    button { background: var(--accent); color: #061322; border: none; padding: 10px 12px; border-radius: 9px; font-weight: 600; cursor: pointer; font-size: 0.9rem; }
    button:active { opacity: 0.82; }
    button:disabled { opacity: 0.4; cursor: default; }
    button.ym-btn { background: var(--ym); color: #111; }
    button.mr-btn { background: var(--mr); color: #fff; }
    button.wa-btn { background: #16a34a; color: #fff; }
    button.shuf-btn { background: #0f766e; color: #fff; }
    button.shuf-sm { background: #0f766e; color: #fff; padding: 6px 9px; font-size: 0.84rem; }
    button.sec-btn { background: #1e3252; color: #e2e8f0; padding: 8px 11px; font-size: 0.84rem; border: 1px solid #2b4570; }
    button.del { background: var(--danger); color: #fff; padding: 6px 10px; font-size: 0.84rem; }
    button.fav { background: #1e3252; color: #94a3b8; padding: 7px 10px; font-size: 0.88rem; }
    button.fav.on { background: #ca8a04; color: #fff; }
    button.play { background: var(--ok); color: #fff; padding: 7px 12px; font-size: 0.84rem; }
    button.pwr { background: var(--warn); color: #0b1424; padding: 7px 12px; }
    .station-item { display: flex; justify-content: space-between; align-items: center; padding: 9px 0; border-bottom: 1px solid #22385c; gap: 8px; }
    .station-item:last-child { border-bottom: none; }
    .st-info { overflow: hidden; text-overflow: ellipsis; flex: 1; min-width: 0; }
    .st-name { font-weight: 600; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
    .st-url { font-size: 0.8rem; color: var(--muted); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
    .st-actions { display: flex; gap: 6px; flex-shrink: 0; }
    .active-badge { color: #34d399; font-size: 0.8rem; margin-left: 6px; }
    .ym-badge { color: var(--ym); font-size: 0.82rem; font-weight: 600; }
    .mr-badge { color: #60a5fa; font-size: 0.82rem; font-weight: 600; }
    .wa-badge { color: #4ade80; font-size: 0.82rem; font-weight: 600; font-family: monospace; }
    .err-box { color: #fca5a5; font-size: 0.84rem; margin-top: 6px; }
    .ok-box { color: #86efac; font-size: 0.84rem; margin-top: 6px; }
    .weather-pill { font-size: 0.85rem; color: #bae6fd; font-weight: 600; white-space: nowrap; }
    .scroll-list { max-height: 400px; overflow-y: auto; }
    .pager { display: flex; align-items: center; justify-content: space-between; gap: 6px; margin: 10px 0 6px 0; }
    .pager-info { font-size: 0.82rem; color: var(--muted); text-align: center; flex: 1; }
    .crumbs { display: flex; flex-wrap: wrap; align-items: center; gap: 5px; margin-bottom: 10px; font-size: 0.84rem; background: #0f1d33; padding: 7px 10px; border-radius: 8px; border: 1px solid #22385c; }
    .crumbs.wa-crumbs { background: #020617; border-color: #334155; font-family: monospace; }
    .crumb { color: #60a5fa; cursor: pointer; font-weight: 600; }
    .wa-crumbs .crumb { color: #4ade80; }
    .crumb:hover { text-decoration: underline; }
    .crumb-cur { color: #f1f5f9; font-weight: 600; }
    .wa-crumbs .crumb-cur { color: #facc15; }
    .crumb-sep { color: #475569; }
    .fm-bar { display: flex; gap: 6px; margin-bottom: 9px; flex-wrap: wrap; }
    .fm-bar button { padding: 7px 10px; font-size: 0.82rem; }
    .folder-row { cursor: pointer; }
    .folder-name { font-weight: 600; color: #fde047; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
    .folder-row:hover .folder-name { text-decoration: underline; }
    .wa-track { color: #4ade80; font-family: ui-monospace, SFMono-Regular, Menlo, monospace; font-size: 0.88rem; }
    .sec-sep { font-size: 0.76rem; color: var(--muted); text-transform: uppercase; letter-spacing: 0.04em; padding: 8px 0 4px 0; border-bottom: 1px solid #22385c; }
    details summary { cursor: pointer; font-weight: 600; color: var(--accent); list-style: none; display: flex; justify-content: space-between; align-items: center; }
    details summary::-webkit-details-marker { display: none; }
  </style>
</head>
<body>
<div class="container">
  <div class="mode-tabs">
    <button id="tabRadio" onclick="setMode('radio')">Радио</button>
    <button id="tabYandex" onclick="setMode('yandex')">Яндекс</button>
    <button id="tabMailru" onclick="setMode('mailru')">Облако</button>
    <button id="tabMp3" onclick="setMode('mp3')">MP3 (SD)</button>
    <button id="tabUsb" onclick="setMode('usb')">USB</button>
    <button id="tabSettings" onclick="setSettingsView()">Настройки</button>
  </div>

  <div class="card">
    <h2>
      <span id="modeHeader">Сейчас играет</span>
      <span class="weather-pill" id="weatherBadge">--°C</span>
    </h2>
    <div class="now-wrap">
      <img id="coverImg" class="cover-img" alt="Обложка">
      <div class="now-meta">
        <div class="now-playing" id="stName">Загрузка...</div>
        <div class="track" id="trackTitle">—</div>
        <div class="stream-meta" id="streamMeta"></div>
      </div>
    </div>

    <div class="ctrl-bar" id="ymControls">
      <button onclick="ymCmd('prev')">⏮ Пред</button>
      <button onclick="ymCmd('pause')" id="ymPauseBtn">⏸ Пауза</button>
      <button onclick="ymCmd('next')">⏭ След</button>
      <button onclick="ymCmd('refresh')">🔄 Плейлисты</button>
    </div>

    <div class="ctrl-bar" id="mrControls">
      <button onclick="mrCmd('prev')">⏮ Пред</button>
      <button onclick="mrCmd('pause')" id="mrPauseBtn">⏸ Пауза</button>
      <button onclick="mrCmd('next')">⏭ След</button>
      <button onclick="mrCmd('shuffle')" id="mrShufBtn">🔀 Случайно</button>
      <button onclick="mrCmd('refresh')">🔄 Обновить</button>
    </div>

    <div class="ctrl-bar" id="mp3Controls">
      <button onclick="mp3Cmd('prev')">⏮ Пред</button>
      <button onclick="mp3Cmd('pause')" id="mp3PauseBtn">⏸ Пауза</button>
      <button onclick="mp3Cmd('next')">⏭ След</button>
      <button onclick="mp3Cmd('shuffle')" id="mp3ShufBtn">🔀 Случайно</button>
      <button id="localRescanBtn" onclick="mp3Cmd('rescan')">🔄 SD</button>
    </div>

    <div class="vol-row">
      <span class="vol-label">Громк: <b id="volVal">48</b>%</span>
      <input type="range" id="volSlider" min="0" max="21" value="10" onchange="setVol(this.value)">
      <div class="vol-btns">
        <button class="fav" id="curFavBtn" title="В избранное / убрать (двойной тап Меню на плате)" onclick="toggleCurrentFav()">☆</button>
        <button class="sec-btn" id="ampBtn" style="display:none;" title="Питание внешнего усилителя" onclick="toggleAmp()">⚡ Усил</button>
        <button class="pwr" onclick="toggleStandby()" id="pwrBtn">Сон</button>
      </div>
    </div>
  </div>

  <div id="settingsPanel" style="display:none;">
    <div class="card">
      <h2>Настройки устройства</h2>
      <p class="card-desc">Все параметры собраны здесь независимо от выбранного источника.</p>
    </div>

    <div class="card" id="deviceSettingsCard">
      <h2>Источники и режимы</h2>
      <div class="setting-list">
        <div class="setting-row"><span>Радио</span><span class="source-controls"><select id="skinRadio" onchange="saveDeviceSettings()" aria-label="Скин Радио"><option value="0">Skin 0 — классика</option><option value="1">Skin 1 — спектр</option><option value="11">Winamp 2 — VU</option><option value="12">Winamp 3 — VU</option><option value="255">Текущий вид</option></select><label class="switch"><input id="srcRadio" type="checkbox" onchange="saveDeviceSettings()"><span class="switch-track"></span></label></span></div>
        <div class="setting-row"><span>Яндекс Музыка</span><span class="source-controls"><select id="skinYandex" onchange="saveDeviceSettings()" aria-label="Скин Яндекс Музыки"><option value="0">Skin 0 — классика</option><option value="1">Skin 1 — спектр</option><option value="11">Winamp 2 — VU</option><option value="12">Winamp 3 — VU</option><option value="255">Текущий вид</option></select><label class="switch"><input id="srcYandex" type="checkbox" onchange="saveDeviceSettings()"><span class="switch-track"></span></label></span></div>
        <div class="setting-row"><span>Облако Mail.ru</span><span class="source-controls"><select id="skinMailru" onchange="saveDeviceSettings()" aria-label="Скин Облака Mail.ru"><option value="0">Skin 0 — классика</option><option value="1">Skin 1 — спектр</option><option value="11">Winamp 2 — VU</option><option value="12">Winamp 3 — VU</option><option value="255">Текущий вид</option></select><label class="switch"><input id="srcMailru" type="checkbox" onchange="saveDeviceSettings()"><span class="switch-track"></span></label></span></div>
        <div class="setting-row"><span>microSD</span><span class="source-controls"><select id="skinSd" onchange="saveDeviceSettings()" aria-label="Скин microSD"><option value="0">Skin 0 — классика</option><option value="1">Skin 1 — спектр</option><option value="11">Winamp 2 — VU</option><option value="12">Winamp 3 — VU</option><option value="255">Текущий вид</option></select><label class="switch"><input id="srcSd" type="checkbox" onchange="saveDeviceSettings()"><span class="switch-track"></span></label></span></div>
        <div class="setting-row"><span>USB</span><span class="source-controls"><select id="skinUsb" onchange="saveDeviceSettings()" aria-label="Скин USB"><option value="0">Skin 0 — классика</option><option value="1">Skin 1 — спектр</option><option value="11">Winamp 2 — VU</option><option value="12">Winamp 3 — VU</option><option value="255">Текущий вид</option></select><label class="switch"><input id="srcUsb" type="checkbox" onchange="saveDeviceSettings()"><span class="switch-track"></span></label></span></div>
      </div>

      <div class="setting-group">
        <div class="setting-row"><span>Затемнение экрана</span><label class="switch"><input id="dimEnabled" type="checkbox" onchange="updateDimControls(); saveDeviceSettings()"><span class="switch-track"></span></label></div>
        <div class="setting-select-row">
          <span>Скринсейвер</span>
          <select id="dimScreensaver" class="setting-select" onchange="saveDeviceSettings()" aria-label="Скринсейвер">
            <option value="11">Обложка + VU</option>
            <option value="1">Неоновый спектр</option>
            <option value="4">Outrun — машина и пальмы</option>
            <option value="3">Двойные VFD-индикаторы</option>
          </select>
        </div>
        <div class="setting-range">
          <div class="setting-range-head"><span>Таймер затемнения</span><b id="dimSecondsVal">30 с</b></div>
          <input id="dimSeconds" type="range" min="5" max="600" step="5" oninput="document.getElementById('dimSecondsVal').textContent=this.value+' с'" onchange="saveDeviceSettings()">
        </div>
      </div>

      <div class="setting-group">
        <div class="setting-row"><span>Автоотключение</span><label class="switch"><input id="autoEnabled" type="checkbox" onchange="saveDeviceSettings()"><span class="switch-track"></span></label></div>
        <div class="setting-range">
          <div class="setting-range-head"><span>Время до отключения</span><b id="autoMinutesVal">30 мин</b></div>
          <input id="autoMinutes" type="range" min="10" max="180" step="10" oninput="document.getElementById('autoMinutesVal').textContent=this.value+' мин'" onchange="saveDeviceSettings()">
        </div>
      </div>
    </div>

    <div class="card" id="eqWebCard">
      <h2>Эквалайзер</h2>
      <div class="eq-control">
        <label class="eq-label" for="eqBass"><span>НЧ (бас)</span><b id="eqBassVal">0&nbsp;дБ</b></label>
        <input type="range" id="eqBass" min="-12" max="12" step="1" value="0" oninput="previewEq('bass',this.value)" onchange="saveEq()">
        <div class="eq-scale"><span>-12</span><span>0</span><span>+12</span></div>
      </div>
      <div class="eq-control">
        <label class="eq-label" for="eqTreble"><span>ВЧ (высокие)</span><b id="eqTrebleVal">0&nbsp;дБ</b></label>
        <input type="range" id="eqTreble" min="-12" max="12" step="1" value="0" oninput="previewEq('treble',this.value)" onchange="saveEq()">
        <div class="eq-scale"><span>-12</span><span>0</span><span>+12</span></div>
      </div>
      <div class="eq-control eq-loudness">
        <label class="eq-label" for="eqLoud"><span>Тонкомпенсация</span><b id="eqLoudVal">0 / 10</b></label>
        <input type="range" id="eqLoud" min="0" max="10" step="1" value="0" oninput="previewEq('loud',this.value)" onchange="saveEq()">
        <div class="eq-scale"><span>0 (выкл)</span><span>5</span><span>10 (макс)</span></div>
      </div>
      <div class="eq-note">Тонкомпенсация автоматически сильнее действует на небольшой громкости.</div>
      <button class="sec-btn" style="width:100%;" onclick="resetEq()">Сбросить эквалайзер</button>
    </div>

    <!-- ОБЛАКО MAIL.RU: ССЫЛКА -->
    <div class="card" id="mrLinkCard" style="display:none;">
      <h2>
        <span style="color:#60a5fa">Облако Mail.ru — Публичная папка</span>
        <span class="mr-badge" id="mrStatusBadge">—</span>
      </h2>
      <div class="row">
        <input type="text" id="mrLinkInput" placeholder="https://cloud.mail.ru/public/XXXX/YYYY">
        <button class="mr-btn" onclick="saveMrLink()">Сохранить</button>
      </div>
      <div id="mrStatusMsg" class="card-desc" style="margin-top:8px;">Файловый менеджер: открывайте папки и выбирайте, из какой играть</div>
    </div>

    <!-- ЯНДЕКС МУЗЫКА -->
    <div class="card" id="ymTokenCard" style="display:none;">
      <h2>
        <span style="color:var(--ym)">Яндекс Музыка — OAuth токен</span>
        <span class="ym-badge" id="ymAccBadge">—</span>
      </h2>
      <div class="row">
        <input type="password" id="ymTokenInput" placeholder="Вставьте OAuth-токен (y0_...)">
        <button class="ym-btn" onclick="saveYmToken()">Сохранить</button>
        <button class="del" onclick="clearYmToken()" title="Удалить токен">✕</button>
      </div>
      <div id="ymStatusMsg" class="card-desc" style="margin-top:8px;">Хранится локально в LittleFS на ESP32</div>
    </div>

    <!-- ПОГОДА -->
    <div class="card">
      <h2>Погода на экране</h2>
      <div class="row">
        <input type="text" id="cityInput" placeholder="Город (например: Москва)">
        <button onclick="saveCity()">Сохранить</button>
      </div>
    </div>

    <div class="card" id="radioAddCard">
      <h2>Добавить радиостанцию</h2>
      <div class="form-group">
        <input type="text" id="newName" placeholder="Название (например: Maximum)">
        <input type="text" id="newUrl" placeholder="URL потока (http://...)">
        <button onclick="addStation()">Добавить в список</button>
      </div>
    </div>

    <!-- НАСТРОЙКИ WI-FI -->
    <div class="card">
      <details id="wifiDetails" ontoggle="if(this.open)loadWifiList()">
        <summary><span>Настройки Wi-Fi (добавить точку доступа)</span><span class="st-url">▼</span></summary>
        <div class="form-group" style="margin-top:11px;">
          <input type="text" id="wifiSsidIn" placeholder="Имя сети Wi-Fi (SSID)">
          <input type="password" id="wifiPassIn" placeholder="Пароль Wi-Fi">
          <div class="row">
            <button style="flex:1" onclick="addWifiNet(false)">Сохранить сеть</button>
            <button class="sec-btn" onclick="addWifiNet(true)">Сохранить и переподкл.</button>
          </div>
          <div id="wifiSaveMsg" class="card-desc"></div>
          <div id="wifiSavedList"></div>
        </div>
      </details>
    </div>
  </div>

  <!-- ОБЛАКО MAIL.RU: ФАЙЛОВЫЙ МЕНЕДЖЕР -->
  <div class="card" id="mrListCard" style="display:none;">
    <h2>
      <span style="color:#60a5fa">Файловый менеджер</span>
      <span class="st-url" id="mrDirStats"></span>
    </h2>

    <div class="crumbs" id="mrBreadcrumbs">
      <span class="crumb-cur">🏠 Корень</span>
    </div>

    <div class="fm-bar">
      <button class="sec-btn" id="mrUpBtn" onclick="mrCd('up=1')" disabled>⬆ Назад</button>
      <button class="mr-btn" id="mrPlayDirBtn" onclick="mrPlayDir()" disabled>▶ Играть папку</button>
      <button class="shuf-btn" id="mrPlayShufBtn" onclick="mrPlayShuffle()" disabled>🔀 Случайно</button>
      <button class="sec-btn" id="mrJumpBtn" onclick="mrJumpCurrent()" style="display:none;">К текущему</button>
    </div>

    <div class="row">
      <input type="text" id="mrSearchInput" placeholder="Фильтр папок и треков в текущей папке..." oninput="onMrSearchInput()">
      <button class="sec-btn" onclick="clearMrSearch()">✕</button>
    </div>

    <div class="pager" id="mrPager" style="display:none;">
      <button class="sec-btn" id="mrPrevPage" onclick="mrStepPage(-1)">◀ Пред</button>
      <span class="pager-info" id="mrPagerInfo">—</span>
      <button class="sec-btn" id="mrNextPage" onclick="mrStepPage(1)">След ▶</button>
    </div>

    <div id="mrBrowserList" class="scroll-list">
      <div class="st-url">Загрузка...</div>
    </div>
  </div>

  <!-- MP3 (microSD): WINAMP ФАЙЛОВЫЙ МЕНЕДЖЕР -->
  <div class="card wa-card" id="mp3ListCard" style="display:none;">
    <h2>
      <span id="localPlaylistTitle" style="color:#facc15;font-family:monospace;">WINAMP PLAYLIST (microSD)</span>
      <span class="wa-badge" id="sdStatusBadge">—</span>
    </h2>
    <div id="sdStatusMsg" class="st-url" style="margin-bottom:9px;">Выберите папку или нажмите «Случайно»</div>

    <div class="crumbs wa-crumbs" id="sdBreadcrumbs">
      <span class="crumb-cur">🏠 microSD</span>
    </div>

    <div class="fm-bar">
      <button class="sec-btn" id="sdUpBtn" onclick="sdCd('up=1')" disabled>⬆ Назад</button>
      <button class="wa-btn" id="sdPlayDirBtn" onclick="sdPlayDir()" disabled>▶ Играть папку</button>
      <button class="shuf-btn" id="sdPlayShufBtn" onclick="sdPlayShuffle()" disabled>🔀 Случайно</button>
      <button class="sec-btn" id="sdJumpBtn" onclick="sdJumpCurrent()" style="display:none;">К текущему</button>
    </div>

    <div class="row">
      <input type="text" id="sdSearchInput" placeholder="Фильтр папок и MP3 в текущей папке..." oninput="onSdSearchInput()">
      <button class="sec-btn" onclick="clearSdSearch()">✕</button>
    </div>

    <div class="pager" id="sdPager" style="display:none;">
      <button class="sec-btn" id="sdPrevPage" onclick="sdStepPage(-1)">◀ Пред</button>
      <span class="pager-info" id="sdPagerInfo">—</span>
      <button class="sec-btn" id="sdNextPage" onclick="sdStepPage(1)">След ▶</button>
    </div>

    <div id="sdBrowserList" class="scroll-list">
      <div class="st-url">Загрузка microSD...</div>
    </div>
  </div>

  <div class="card" id="ymSourcesCard" style="display:none;">
    <h2 style="color:var(--ym)">Источники и плейлисты</h2>
    <div id="ymSourceList" class="scroll-list"></div>
  </div>

  <div class="card" id="ymQueueCard" style="display:none;">
    <h2 style="color:var(--ym)">Очередь треков (<span id="ymQueueCount">0</span>)</h2>
    <div id="ymQueueList" class="scroll-list"></div>
  </div>

  <!-- РАДИО -->
  <div class="card" id="radioListCard">
    <h2>
      <span>Список станций (<span id="stCount">0</span>)</span>
    </h2>
    <div class="row" style="margin-bottom:8px;">
      <input type="text" id="radioFilterInput" placeholder="Поиск станции..." oninput="renderRadioList()">
      <button class="sec-btn" onclick="document.getElementById('radioFilterInput').value='';renderRadioList()">✕</button>
    </div>
    <div id="stationList" class="scroll-list"></div>
  </div>

</div>

<script>
let cityEdited = false;
let mrEdited = false;
let settingsView = false;

let radioCache = [];
let radioCurrent = 0;
let radioStandby = false;

let mrPageOffset = 0;
const PAGE_SIZE = 100;
let mrLastVer = -1;
let mrLastCurrent = -1;
let mrLastPlayDir = '';
let mrLastStandby = false;
let mrMatchedTracks = 0;
let mrSearchTimer = null;

let sdPageOffset = 0;
let sdLastVer = -1;
let sdLastCurrent = -1;
let sdLastPlayDir = '';
let sdLastStandby = false;
let sdMatchedTracks = 0;
let sdSearchTimer = null;
let localIsUsb = false;

document.getElementById('cityInput').addEventListener('input', () => { cityEdited = true; });
document.getElementById('mrLinkInput').addEventListener('input', () => { mrEdited = true; });

function escapeHtml(s) {
  return String(s || '').replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
}

function renderRadioList() {
  const q = (document.getElementById('radioFilterInput').value || '').trim().toLowerCase();
  const list = document.getElementById('stationList');
  document.getElementById('stCount').textContent = radioCache.length;
  let html = '';
  radioCache.forEach((st, idx) => {
    if (q && !(st.name || '').toLowerCase().includes(q)) return;
    const active = (!radioStandby && idx === radioCurrent) ? '<span class="active-badge">●</span>' : '';
    const isFav = !!st.fav;
    const favMark = isFav ? '<span style="color:#facc15;margin-right:4px;">★</span>' : '';
    html += `
      <div class="station-item">
        <div class="st-info">
          <div class="st-name">${idx + 1}. ${favMark}${escapeHtml(st.name)}${active}</div>
          <div class="st-url">${escapeHtml(st.url)}</div>
        </div>
        <div class="st-actions">
          <button class="fav ${isFav ? 'on' : ''}" title="${isFav ? 'Убрать из избранного' : 'В избранное (вверх списка)'}" onclick="toggleFavStation(${idx}, ${isFav ? 0 : 1})">${isFav ? '★' : '☆'}</button>
          <button class="play" onclick="playStation(${idx})">▶</button>
          <button class="del" onclick="delStation(${idx})">✕</button>
        </div>
      </div>`;
  });
  list.innerHTML = html || '<div class="st-url">Станции не найдены</div>';
}

function renderBreadcrumbs(elId, relPath, rootTitle, fnName) {
  const el = document.getElementById(elId);
  const rootLabel = '🏠 ' + escapeHtml(rootTitle || 'Корень');
  if (!relPath) {
    el.innerHTML = `<span class="crumb-cur">${rootLabel}</span>`;
    return;
  }
  const parts = relPath.split('/').filter(Boolean);
  let html = `<span class="crumb" onclick="${fnName}('depth=0')">${rootLabel}</span>`;
  parts.forEach((p, idx) => {
    html += `<span class="crumb-sep">/</span>`;
    if (idx === parts.length - 1) {
      html += `<span class="crumb-cur">${escapeHtml(p)}</span>`;
    } else {
      html += `<span class="crumb" onclick="${fnName}('depth=${idx + 1}')">${escapeHtml(p)}</span>`;
    }
  });
  el.innerHTML = html;
}

// --- Mail.ru File Manager ---
async function fetchMrDir() {
  const q = document.getElementById('mrSearchInput').value.trim();
  const listEl = document.getElementById('mrBrowserList');
  try {
    const url = `/api/mr/dir?offset=${mrPageOffset}&limit=${PAGE_SIZE}&q=${encodeURIComponent(q)}`;
    const res = await fetch(url);
    const d = await res.json();
    if (d.busy) {
      listEl.innerHTML = '<div class="st-url">Открытие папки...</div>';
      return;
    }

    renderBreadcrumbs('mrBreadcrumbs', d.relPath || '', d.rootTitle || 'Корень', 'mrCd');
    document.getElementById('mrUpBtn').disabled = (!!d.atRoot && !d.inFavs);
    document.getElementById('mrPlayDirBtn').disabled = !(d.totalTracks > 0);
    const shufBtn = document.getElementById('mrPlayShufBtn');
    shufBtn.disabled = !(d.totalTracks > 0 || d.totalFolders > 0);
    shufBtn.textContent = (d.totalFolders > 0) ? '🔀 Случайно (все)' : '🔀 Играть случайно';
    document.getElementById('mrJumpBtn').style.display = (d.isPlayingDir && d.totalTracks > PAGE_SIZE) ? 'inline-block' : 'none';

    const folders = d.folders || [];
    const tracks  = d.tracks  || [];
    mrMatchedTracks = d.matchedTracks || 0;
    document.getElementById('mrDirStats').textContent = d.inFavs
      ? `Избранное: ${d.totalTracks || 0}`
      : `Папок: ${d.totalFolders || 0} · Треков: ${d.totalTracks || 0}`;

    const pagerEl = document.getElementById('mrPager');
    if (mrMatchedTracks > PAGE_SIZE) {
      pagerEl.style.display = 'flex';
      const from = d.offset + 1, to = d.offset + tracks.length;
      document.getElementById('mrPagerInfo').textContent = `${from}–${to} из ${mrMatchedTracks}`;
      document.getElementById('mrPrevPage').disabled = (mrPageOffset <= 0);
      document.getElementById('mrNextPage').disabled = (to >= mrMatchedTracks);
    } else {
      pagerEl.style.display = 'none';
    }

    let html = '';
    if ((!d.atRoot || d.inFavs) && !q) {
      html += `<div class="station-item folder-row" onclick="mrCd('up=1')"><div class="st-info"><div class="folder-name">⬆ .. (Назад)</div></div></div>`;
    }
    if (d.atRoot && !d.inFavs && !q && mrPageOffset === 0) {
      const fcnt = d.favCount || 0;
      html += `
        <div class="station-item">
          <div class="st-info folder-row" onclick="mrCd('favs=1')"><div class="folder-name" style="color:#facc15;">★ Избранное (${fcnt})</div></div>
          <div class="st-actions">
            <button class="sec-btn" onclick="mrCd('favs=1')">Открыть</button>
            <button class="play" title="Играть избранное" onclick="mrPlayFav(0)" ${fcnt ? '' : 'disabled'}>▶</button>
            <button class="shuf-sm" title="Случайно из избранного" onclick="mrPlayFav(1)" ${fcnt ? '' : 'disabled'}>🔀</button>
          </div>
        </div>`;
    }
    if (folders.length > 0 && mrPageOffset === 0) {
      html += `<div class="sec-sep">Папки (${folders.length})</div>`;
      folders.forEach(f => {
        html += `
          <div class="station-item">
            <div class="st-info folder-row" onclick="mrCd('idx=${f.idx}')"><div class="folder-name">📁 ${escapeHtml(f.name)}</div></div>
            <div class="st-actions">
              <button class="sec-btn" onclick="mrCd('idx=${f.idx}')">Открыть</button>
              <button class="play" title="Открыть и играть папку" onclick="mrPlayDir(${f.idx})">▶</button>
              <button class="shuf-sm" title="Играть случайно (включая подпапки)" onclick="mrPlayShuffle(${f.idx})">🔀</button>
            </div>
          </div>`;
      });
    }
    if (tracks.length > 0) {
      if ((folders.length > 0 || d.inFavs) && mrPageOffset === 0) html += `<div class="sec-sep">${d.inFavs ? 'Избранные треки' : 'Аудиофайлы'} (${mrMatchedTracks})</div>`;
      tracks.forEach(tr => {
        const active = (!mrLastStandby && d.isPlayingDir && tr.idx === mrLastCurrent) ? '<span class="active-badge">●</span>' : '';
        const isFav = !!tr.fav;
        html += `
          <div class="station-item">
            <div class="st-info"><div class="st-name">${tr.idx + 1}. ${isFav ? '<span style="color:#facc15;margin-right:3px;">★</span>' : ''}${escapeHtml(tr.name)}${active}</div></div>
            <div class="st-actions">
              <button class="fav ${isFav ? 'on' : ''}" title="${isFav ? 'Удалить из избранного' : 'В избранное'}" onclick="mrToggleFav(${tr.idx}, ${isFav ? 0 : 1})">${isFav ? '★' : '☆'}</button>
              <button class="play" onclick="mrPlay(${tr.idx})">▶</button>
            </div>
          </div>`;
      });
    }
    listEl.innerHTML = html || (d.inFavs ? '<div class="st-url">Избранное пусто (двойной тап Меню на треке или кнопка ☆)</div>' : '<div class="st-url">В этой папке нет папок и аудиофайлов</div>');
  } catch (e) {}
}

function onMrSearchInput() { clearTimeout(mrSearchTimer); mrSearchTimer = setTimeout(() => { mrPageOffset = 0; fetchMrDir(); }, 240); }
function clearMrSearch() { const el = document.getElementById('mrSearchInput'); if (!el.value) return; el.value = ''; mrPageOffset = 0; fetchMrDir(); }
function mrStepPage(dir) { const n = mrPageOffset + dir * PAGE_SIZE; if (n < 0) mrPageOffset = 0; else if (n < mrMatchedTracks) mrPageOffset = n; fetchMrDir(); }
function mrJumpCurrent() { document.getElementById('mrSearchInput').value = ''; mrPageOffset = Math.max(0, Math.floor(Math.max(0, mrLastCurrent) / PAGE_SIZE) * PAGE_SIZE); fetchMrDir(); }

// --- microSD Winamp File Manager ---
async function fetchSdDir() {
  const q = document.getElementById('sdSearchInput').value.trim();
  const listEl = document.getElementById('sdBrowserList');
  const localLabel = localIsUsb ? 'USB' : 'microSD';
  try {
    const url = `/api/mp3/dir?offset=${sdPageOffset}&limit=${PAGE_SIZE}&q=${encodeURIComponent(q)}`;
    const res = await fetch(url);
    const d = await res.json();
    if (!d.sdOk) {
      listEl.innerHTML = `<div class="st-url">${localIsUsb ? 'USB-флешка' : 'microSD карта'} не обнаружена</div>`;
      document.getElementById('sdUpBtn').disabled = true;
      document.getElementById('sdPlayDirBtn').disabled = true;
      document.getElementById('sdPlayShufBtn').disabled = true;
      return;
    }

    renderBreadcrumbs('sdBreadcrumbs', d.relPath || '', localLabel, 'sdCd');
    document.getElementById('sdUpBtn').disabled = (!!d.atRoot && !d.inFavs);
    document.getElementById('sdPlayDirBtn').disabled = !(d.totalTracks > 0);
    const shufBtn = document.getElementById('sdPlayShufBtn');
    shufBtn.disabled = !(d.totalTracks > 0 || d.totalFolders > 0);
    shufBtn.textContent = (d.totalFolders > 0) ? '🔀 Случайно (все)' : '🔀 Играть случайно';
    document.getElementById('sdJumpBtn').style.display = (d.isPlayingDir && d.totalTracks > PAGE_SIZE) ? 'inline-block' : 'none';

    const folders = d.folders || [];
    const tracks  = d.tracks  || [];
    sdMatchedTracks = d.matchedTracks || 0;

    const pagerEl = document.getElementById('sdPager');
    if (sdMatchedTracks > PAGE_SIZE) {
      pagerEl.style.display = 'flex';
      const from = d.offset + 1, to = d.offset + tracks.length;
      document.getElementById('sdPagerInfo').textContent = `${from}–${to} из ${sdMatchedTracks}`;
      document.getElementById('sdPrevPage').disabled = (sdPageOffset <= 0);
      document.getElementById('sdNextPage').disabled = (to >= sdMatchedTracks);
    } else {
      pagerEl.style.display = 'none';
    }

    let html = '';
    if ((!d.atRoot || d.inFavs) && !q) {
      html += `<div class="station-item folder-row" onclick="sdCd('up=1')"><div class="st-info"><div class="folder-name">⬆ .. (Назад)</div></div></div>`;
    }
    if (d.atRoot && !d.inFavs && !q && sdPageOffset === 0) {
      const fcnt = d.favCount || 0;
      html += `
        <div class="station-item">
          <div class="st-info folder-row" onclick="sdCd('favs=1')"><div class="folder-name" style="color:#facc15;">★ Избранное (${fcnt})</div></div>
          <div class="st-actions">
            <button class="sec-btn" onclick="sdCd('favs=1')">Открыть</button>
            <button class="play" title="Играть избранное" onclick="sdPlayFav(0)" ${fcnt ? '' : 'disabled'}>▶</button>
            <button class="shuf-sm" title="Случайно из избранного" onclick="sdPlayFav(1)" ${fcnt ? '' : 'disabled'}>🔀</button>
          </div>
        </div>`;
    }
    if (folders.length > 0 && sdPageOffset === 0) {
      html += `<div class="sec-sep">Папки (${folders.length})</div>`;
      folders.forEach(f => {
        html += `
          <div class="station-item">
            <div class="st-info folder-row" onclick="sdCd('idx=${f.idx}')"><div class="folder-name">📁 ${escapeHtml(f.name)}</div></div>
            <div class="st-actions">
              <button class="sec-btn" onclick="sdCd('idx=${f.idx}')">Открыть</button>
              <button class="play" title="Открыть и играть папку" onclick="sdPlayDir(${f.idx})">▶</button>
              <button class="shuf-sm" title="Играть случайно (включая подпапки)" onclick="sdPlayShuffle(${f.idx})">🔀</button>
            </div>
          </div>`;
      });
    }
    if (tracks.length > 0) {
      if ((folders.length > 0 || d.inFavs) && sdPageOffset === 0) html += `<div class="sec-sep">${d.inFavs ? 'Избранные треки' : 'MP3 / Аудио'} (${sdMatchedTracks})</div>`;
      tracks.forEach(tr => {
        const active = (!sdLastStandby && d.isPlayingDir && tr.idx === sdLastCurrent) ? '<span class="active-badge">●</span>' : '';
        const isFav = !!tr.fav;
        html += `
          <div class="station-item">
            <div class="st-info"><div class="st-name wa-track">${tr.idx + 1}. ${isFav ? '<span style="color:#facc15;margin-right:3px;">★</span>' : ''}${escapeHtml(tr.name)}${active}</div></div>
            <div class="st-actions">
              <button class="fav ${isFav ? 'on' : ''}" title="${isFav ? 'Удалить из избранного' : 'В избранное'}" onclick="sdToggleFav(${tr.idx}, ${isFav ? 0 : 1})">${isFav ? '★' : '☆'}</button>
              <button class="play" onclick="playMp3(${tr.idx})">▶</button>
            </div>
          </div>`;
      });
    }
    listEl.innerHTML = html || (d.inFavs ? '<div class="st-url">Избранное пусто (двойной тап Меню на треке или кнопка ☆)</div>' : '<div class="st-url">В этой папке нет папок и аудиофайлов</div>');
  } catch (e) {}
}

function onSdSearchInput() { clearTimeout(sdSearchTimer); sdSearchTimer = setTimeout(() => { sdPageOffset = 0; fetchSdDir(); }, 220); }
function clearSdSearch() { const el = document.getElementById('sdSearchInput'); if (!el.value) return; el.value = ''; sdPageOffset = 0; fetchSdDir(); }
function sdStepPage(dir) { const n = sdPageOffset + dir * PAGE_SIZE; if (n < 0) sdPageOffset = 0; else if (n < sdMatchedTracks) sdPageOffset = n; fetchSdDir(); }
function sdJumpCurrent() { document.getElementById('sdSearchInput').value = ''; sdPageOffset = Math.max(0, Math.floor(Math.max(0, sdLastCurrent) / PAGE_SIZE) * PAGE_SIZE); fetchSdDir(); }

async function fetchState() {
  try {
    const res = await fetch('/api/state');
    const data = await res.json();
    const isRadio  = (data.mode === 'radio');
    const isYandex = (data.mode === 'yandex');
    const isMailru = (data.mode === 'mailru');
    const isMp3    = (data.mode === 'mp3');
    const isUsb    = (data.mode === 'usb');
    const isLocal   = isMp3 || isUsb;
    localIsUsb = isUsb;

    document.getElementById('tabRadio').className  = (!settingsView && isRadio)  ? 'active'    : '';
    document.getElementById('tabYandex').className = (!settingsView && isYandex) ? 'active-ym' : '';
    document.getElementById('tabMailru').className = (!settingsView && isMailru) ? 'active-mr' : '';
    document.getElementById('tabMp3').className    = (!settingsView && isMp3)    ? 'active-wa' : '';
    document.getElementById('tabUsb').className    = (!settingsView && isUsb)    ? 'active-wa' : '';
    document.getElementById('tabSettings').className = settingsView ? 'active' : '';
    document.getElementById('settingsPanel').style.display = settingsView ? 'block' : 'none';

    const hdr = data.standby ? 'Ждущий режим'
      : (isYandex ? 'Яндекс Музыка' : (isMailru ? 'Облако Mail.ru' : (isUsb ? 'USB-плеер' : (isMp3 ? 'MP3 Плеер (Winamp)' : 'Wi-Fi Радио'))));
    document.getElementById('modeHeader').textContent = hdr;
    const wIcon = (() => {
      if (!data.weatherOk || data.weatherCode === undefined || data.weatherCode < 0) return '🌡️';
      const c = data.weatherCode;
      if (c === 0) return '☀️';
      if (c <= 2) return '⛅';
      if (c === 3) return '☁️';
      if (c === 45 || c === 48) return '🌫️';
      if ((c >= 51 && c <= 67) || (c >= 80 && c <= 82)) return '🌧️';
      if ((c >= 71 && c <= 77) || c === 85 || c === 86) return '❄️';
      if (c >= 95) return '⛈️';
      return '🌡️';
    })();
    document.getElementById('weatherBadge').textContent = wIcon + ' ' + data.city + ': ' + (data.weatherOk ? data.temp : '--°C');
    if (!cityEdited && document.activeElement !== document.getElementById('cityInput')) {
      document.getElementById('cityInput').value = data.city || '';
    }

    document.getElementById('stName').textContent = data.standby ? 'ЖДУЩИЙ РЕЖИМ' : data.station;
    document.getElementById('trackTitle').textContent = data.standby ? 'Воспроизведение остановлено' : (data.title || '—');
    document.getElementById('streamMeta').textContent = data.standby ? '' : (data.meta || '');
    document.getElementById('volVal').textContent = Math.round(data.volume * 100 / 21);
    document.getElementById('volSlider').value = data.volume;
    if (document.activeElement !== document.getElementById('eqBass')) document.getElementById('eqBass').value = data.eqBass ?? 0;
    if (document.activeElement !== document.getElementById('eqTreble')) document.getElementById('eqTreble').value = data.eqTreble ?? 0;
    if (document.activeElement !== document.getElementById('eqLoud')) document.getElementById('eqLoud').value = data.eqLoud ?? 0;
    updateEqLabels();
    const settingFields = [['srcRadio','srcRadio'],['srcYandex','srcYandex'],['srcMailru','srcMailru'],['srcSd','srcSd'],['srcUsb','srcUsb'],['dimEnabled','screenDimEnabled'],['autoEnabled','autoOffEnabled']];
    settingFields.forEach(([id,key]) => { const el=document.getElementById(id); if(document.activeElement!==el) el.checked=!!data[key]; });
    const skinFields=[['skinRadio','skinRadio'],['skinYandex','skinYandex'],['skinMailru','skinMailru'],['skinSd','skinSd'],['skinUsb','skinUsb']];
    skinFields.forEach(([id,key]) => { const el=document.getElementById(id); if(document.activeElement!==el) el.value=String(data[key]??0); });
    updateDimControls();
    if(document.activeElement!==document.getElementById('dimSeconds')) document.getElementById('dimSeconds').value=data.screenDimSeconds||30;
    if(document.activeElement!==document.getElementById('autoMinutes')) document.getElementById('autoMinutes').value=data.autoOffMinutes||30;
    if(document.activeElement!==document.getElementById('dimScreensaver')) {
      const webScreensavers=[11,1,4,3];
      document.getElementById('dimScreensaver').value=webScreensavers.includes(data.screenDimMode)?data.screenDimMode:'11';
    }
    document.getElementById('dimSecondsVal').textContent=(data.screenDimSeconds||30)+' с';
    document.getElementById('autoMinutesVal').textContent=(data.autoOffMinutes||30)+' мин';
    document.getElementById('pwrBtn').textContent = data.standby ? 'Вкл' : 'Сон';
    const cfBtn = document.getElementById('curFavBtn');
    cfBtn.className = data.curFav ? 'fav on' : 'fav';
    cfBtn.textContent = data.curFav ? '★' : '☆';
    cfBtn.disabled = !!data.standby;
    const ampBtn = document.getElementById('ampBtn');
    if (data.ampEnabled) {
      ampBtn.style.display = 'inline-block';
      ampBtn.className = data.ampOn ? 'play' : 'sec-btn';
      ampBtn.textContent = data.ampOn ? '⚡ ВКЛ' : '⚡ ВЫКЛ';
      ampBtn.disabled = !!data.standby;
    } else {
      ampBtn.style.display = 'none';
    }

    document.getElementById('ymControls').className  = (!settingsView && !data.standby && isYandex) ? 'ctrl-bar show' : 'ctrl-bar';
    document.getElementById('mrControls').className  = (!settingsView && !data.standby && isMailru) ? 'ctrl-bar show' : 'ctrl-bar';
    document.getElementById('mp3Controls').className = (!settingsView && !data.standby && isLocal)  ? 'ctrl-bar show' : 'ctrl-bar';
    document.getElementById('localRescanBtn').textContent = isUsb ? '🔄 USB' : '🔄 SD';
    document.getElementById('ymPauseBtn').textContent  = data.paused ? '▶ Пуск' : '⏸ Пауза';
    document.getElementById('mrPauseBtn').textContent  = data.paused ? '▶ Пуск' : '⏸ Пауза';
    document.getElementById('mp3PauseBtn').textContent = data.paused ? '▶ Пуск' : '⏸ Пауза';
    document.getElementById('mrShufBtn').className     = data.mrShuffle ? 'on' : '';
    document.getElementById('mp3ShufBtn').className    = data.sdShuffle ? 'on-wa' : '';

    document.getElementById('radioAddCard').style.display  = 'block';
    document.getElementById('radioListCard').style.display = (!settingsView && isRadio) ? 'block' : 'none';
    document.getElementById('ymTokenCard').style.display   = 'block';
    document.getElementById('ymSourcesCard').style.display = (!settingsView && isYandex) ? 'block' : 'none';
    document.getElementById('ymQueueCard').style.display   = (!settingsView && isYandex) ? 'block' : 'none';
    document.getElementById('mrLinkCard').style.display    = 'block';
    document.getElementById('mrListCard').style.display    = (!settingsView && isMailru) ? 'block' : 'none';
    document.getElementById('mp3ListCard').style.display   = (!settingsView && isLocal)  ? 'block' : 'none';
    document.getElementById('localPlaylistTitle').textContent = isUsb ? 'WINAMP PLAYLIST (USB)' : 'WINAMP PLAYLIST (microSD)';
    document.getElementById('sdSearchInput').placeholder = `Фильтр папок и MP3 на ${isUsb ? 'USB' : 'microSD'}...`;

    const img = document.getElementById('coverImg');
    if (!data.standby && data.cover) {
      if (img.src !== data.cover) img.src = data.cover;
      img.style.display = 'block';
    } else {
      img.style.display = 'none';
    }

    if (isRadio) {
      radioCache = data.stations || [];
      radioCurrent = data.current;
      radioStandby = data.standby;
      renderRadioList();
    }

    if (isMailru) {
      if (!mrEdited && document.activeElement !== document.getElementById('mrLinkInput')) {
        document.getElementById('mrLinkInput').value = data.mrLink || '';
      }
      const badge = document.getElementById('mrStatusBadge');
      const msg = document.getElementById('mrStatusMsg');
      if (data.mrBusy) {
        badge.textContent = 'Загрузка...';
        msg.className = 'card-desc';
        msg.textContent = data.mrStatus || 'Запрос к Облаку Mail.ru...';
      } else if (data.mrError) {
        badge.textContent = 'Ошибка';
        msg.className = 'err-box';
        msg.textContent = data.mrError;
      } else if (data.mrPlayCount > 0) {
        badge.textContent = data.mrPlayIsMix ? (data.mrCurFolder || 'Микс') : (data.mrPlayFolder || 'Играет');
        msg.className = 'ok-box';
        if (data.mrPlayIsMix) {
          msg.textContent = `${data.mrPlayFolder} (${data.mrPlayCount} тр.)` + (data.mrCurFolder ? ` · Папка: ${data.mrCurFolder}` : '');
        } else {
          msg.textContent = `Играет папка «${data.mrPlayFolder}» (${data.mrPlayCount} тр.)` + (data.mrShuffle ? ' · Случайно' : '');
        }
      } else {
        badge.textContent = data.mrBrowseTitle || 'Выбор папки';
        msg.className = 'card-desc';
        msg.textContent = 'Укажите публичную ссылку выше или выберите папку ниже';
      }

      const verChanged  = (data.mrBrowseVer !== mrLastVer);
      const curChanged  = (data.mrCurrent !== mrLastCurrent || data.standby !== mrLastStandby);
      const pdirChanged = ((data.mrPlayFolder || '') !== mrLastPlayDir);
      if (verChanged) {
        mrLastVer = data.mrBrowseVer;
        mrPageOffset = 0;
        document.getElementById('mrSearchInput').value = '';
      }
      mrLastCurrent = data.mrCurrent;
      mrLastStandby = data.standby;
      mrLastPlayDir = data.mrPlayFolder || '';

      if (!data.mrBusy && (verChanged || curChanged || pdirChanged)) fetchMrDir();
      else if (data.mrBusy) setTimeout(fetchState, 650);
    }

    if (isYandex) {
      const badge = document.getElementById('ymAccBadge');
      const msg = document.getElementById('ymStatusMsg');
      if (!data.ymHasToken) {
        badge.textContent = 'Нет токена';
        msg.className = 'err-box';
        msg.textContent = 'Вставьте OAuth-токен выше и нажмите «Сохранить»';
      } else if (data.ymBusy) {
        badge.textContent = 'Загрузка...';
        msg.className = 'card-desc';
        msg.textContent = 'Запрос к api.music.yandex.net...';
      } else if (data.ymError) {
        badge.textContent = 'Ошибка';
        msg.className = 'err-box';
        msg.textContent = data.ymError;
      } else if (data.ymAccountOk) {
        badge.textContent = data.ymLogin || 'OK';
        msg.className = 'ok-box';
        msg.textContent = 'Подключено: ' + (data.ymLogin || 'аккаунт Яндекс') + (data.ymPlus ? ' (Плюс)' : '');
      } else {
        badge.textContent = 'Ожидание';
        msg.className = 'card-desc';
        msg.textContent = 'Токен сохранён, ожидание проверки...';
      }

      const srcEl = document.getElementById('ymSourceList');
      srcEl.innerHTML = '';
      (data.ymSources || []).forEach((s, idx) => {
        const active = (idx === data.ymSourceIdx) ? '<span class="active-badge">●</span>' : '';
        const cnt = s.count > 0 ? ` (${s.count})` : '';
        const star = s.isFav ? '<span style="color:#facc15;margin-right:4px;">★</span>' : '';
        srcEl.innerHTML += `
          <div class="station-item">
            <div class="st-info"><div class="st-name">${star}${escapeHtml(s.title)}${cnt}${active}</div></div>
            <div class="st-actions"><button class="play" onclick="ymSelectSource(${idx})">▶</button></div>
          </div>`;
      });

      const q = data.ymQueue || [];
      document.getElementById('ymQueueCount').textContent = q.length;
      const qEl = document.getElementById('ymQueueList');
      qEl.innerHTML = '';
      if (q.length === 0) {
        qEl.innerHTML = '<div class="st-url">Очередь пока пуста</div>';
      } else {
        q.forEach((tr, idx) => {
          const name = (typeof tr === 'string') ? tr : (tr.name || '');
          const isFav = (typeof tr === 'object' && !!tr.fav);
          const active = (idx === data.ymTrackIdx) ? '<span class="active-badge">●</span>' : '';
          qEl.innerHTML += `
            <div class="station-item">
              <div class="st-info"><div class="st-name">${idx + 1}. ${isFav ? '<span style="color:#facc15;margin-right:3px;">★</span>' : ''}${escapeHtml(name)}${active}</div></div>
              <div class="st-actions">
                <button class="fav ${isFav ? 'on' : ''}" title="${isFav ? 'Удалить из избранного' : 'В избранное'}" onclick="ymToggleFav(${idx}, ${isFav ? 0 : 1})">${isFav ? '★' : '☆'}</button>
                <button class="play" onclick="ymPlayIdx(${idx})">▶</button>
              </div>
            </div>`;
        });
      }
    }

    if (isLocal) {
      const badge = document.getElementById('sdStatusBadge');
      const msg = document.getElementById('sdStatusMsg');
      const localOk = isUsb ? data.usbOk : data.sdOk;
      const localLabel = isUsb ? 'USB-флешка' : 'microSD карта';
      if (!localOk) {
        badge.textContent = isUsb ? 'Нет USB' : 'Нет SD';
        msg.className = 'err-box';
        msg.textContent = `${localLabel} не обнаружена`;
      } else if (data.mp3Count > 0) {
        badge.textContent = data.sdPlayIsMix ? (data.sdCurFolder || 'Микс') : (data.sdPlayFolder || (isUsb ? 'USB' : 'SD'));
        msg.className = 'ok-box';
        if (data.sdPlayIsMix) {
          msg.textContent = `${data.sdPlayFolder} (${data.mp3Count} тр.)` + (data.sdCurFolder ? ` · Папка: ${data.sdCurFolder}` : '');
        } else {
          msg.textContent = `Играет папка «${data.sdPlayFolder || (isUsb ? 'USB' : 'microSD')}» (${data.mp3Count} тр.)` + (data.sdShuffle ? ' · Случайно' : '');
        }
      } else {
        badge.textContent = 'Выбор папки';
        msg.className = 'st-url';
        msg.textContent = 'Выберите папку ниже или нажмите «Случайно»';
      }

      const verChanged  = (data.sdBrowseVer !== sdLastVer);
      const curChanged  = (data.mp3Current !== sdLastCurrent || data.standby !== sdLastStandby);
      const pdirChanged = ((data.sdPlayFolder || '') !== sdLastPlayDir);
      if (verChanged) {
        sdLastVer = data.sdBrowseVer;
        sdPageOffset = 0;
        document.getElementById('sdSearchInput').value = '';
      }
      sdLastCurrent = data.mp3Current;
      sdLastStandby = data.standby;
      sdLastPlayDir = data.sdPlayFolder || '';

      if (verChanged || curChanged || pdirChanged) fetchSdDir();
    }
  } catch (e) {}
}

async function setMode(m) {
  settingsView = false;
  await fetch(`/api/mode?m=${m}`, { method: 'POST' });
  mrLastVer = -1;
  sdLastVer = -1;
  fetchState();
}
function setSettingsView() { settingsView = true; fetchState(); }
function fmtDb(v) {
  const n = Number(v) || 0;
  return (n > 0 ? '+' + n : String(n)) + '\u00a0дБ';
}
function updateEqLabels() {
  document.getElementById('eqBassVal').textContent = fmtDb(document.getElementById('eqBass').value);
  document.getElementById('eqTrebleVal').textContent = fmtDb(document.getElementById('eqTreble').value);
  document.getElementById('eqLoudVal').textContent = `${document.getElementById('eqLoud').value} / 10`;
}
function previewEq(which, value) { updateEqLabels(); }
function updateDimControls() {
  const enabled=document.getElementById('dimEnabled').checked;
  const group=document.getElementById('dimEnabled').closest('.setting-group');
  const screensaver=document.getElementById('dimScreensaver');
  const seconds=document.getElementById('dimSeconds');
  screensaver.disabled=!enabled;
  seconds.disabled=!enabled;
  group.classList.toggle('disabled-controls',!enabled);
}
async function saveDeviceSettings() {
  const ids=['srcRadio','srcYandex','srcMailru','srcSd','srcUsb'];
  const body=new URLSearchParams();
  ids.forEach(id=>body.set(id,document.getElementById(id).checked?'1':'0'));
  ['skinRadio','skinYandex','skinMailru','skinSd','skinUsb'].forEach(id=>body.set(id,document.getElementById(id).value));
  body.set('dimEnabled',document.getElementById('dimEnabled').checked?'1':'0');
  body.set('dimScreensaver',document.getElementById('dimScreensaver').value);
  body.set('dimSeconds',document.getElementById('dimSeconds').value);
  body.set('autoEnabled',document.getElementById('autoEnabled').checked?'1':'0');
  body.set('autoMinutes',document.getElementById('autoMinutes').value);
  await fetch('/api/settings',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:body.toString()});
  fetchState();
}
async function saveEq() {
  updateEqLabels();
  const body = new URLSearchParams({bass:document.getElementById('eqBass').value, treble:document.getElementById('eqTreble').value, loud:document.getElementById('eqLoud').value});
  await fetch('/api/eq', {method:'POST', headers:{'Content-Type':'application/x-www-form-urlencoded'}, body:body.toString()});
}
async function resetEq() {
  document.getElementById('eqBass').value = 0;
  document.getElementById('eqTreble').value = 0;
  document.getElementById('eqLoud').value = 0;
  await saveEq();
}

// Mail.ru actions
async function saveMrLink() {
  const link = document.getElementById('mrLinkInput').value.trim();
  mrEdited = false;
  mrLastVer = -1;
  await fetch('/api/mr/link', {
    method: 'POST',
    headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
    body: 'link=' + encodeURIComponent(link)
  });
  setTimeout(fetchState, 500);
}
async function mrCd(q) { document.getElementById('mrBrowserList').innerHTML = '<div class="st-url">Открытие папки...</div>'; await fetch(`/api/mr/cd?${q}`, { method: 'POST' }); setTimeout(fetchState, 450); }
async function mrPlayDir(subIdx) { const q = (subIdx !== undefined) ? `?idx=${subIdx}` : ''; await fetch(`/api/mr/playdir${q}`, { method: 'POST' }); setTimeout(fetchState, 500); }
async function mrPlayShuffle(subIdx) { const q = (subIdx !== undefined) ? `?idx=${subIdx}` : ''; await fetch(`/api/mr/playshuffle${q}`, { method: 'POST' }); setTimeout(fetchState, 400); }
async function mrPlay(idx) { await fetch(`/api/mr/play?id=${idx}`, { method: 'POST' }); setTimeout(fetchState, 450); }
async function mrCmd(c) { await fetch(`/api/mr/cmd?c=${c}`, { method: 'POST' }); setTimeout(fetchState, 450); }
async function mrPlayFav(shuf) { await fetch(`/api/mr/playfav?shuf=${shuf ? 1 : 0}`, { method: 'POST' }); setTimeout(fetchState, 450); }
async function mrToggleFav(idx, val) { await fetch(`/api/mr/fav?id=${idx}&v=${val}`, { method: 'POST' }); mrLastVer = -1; fetchState(); }

// SD Winamp actions
async function sdCd(q) { await fetch(`/api/mp3/cd?${q}`, { method: 'POST' }); sdLastVer = -1; fetchState(); }
async function sdPlayDir(subIdx) { const q = (subIdx !== undefined) ? `?idx=${subIdx}` : ''; await fetch(`/api/mp3/playdir${q}`, { method: 'POST' }); sdLastVer = -1; fetchState(); }
async function sdPlayShuffle(subIdx) { const q = (subIdx !== undefined) ? `?idx=${subIdx}` : ''; await fetch(`/api/mp3/playshuffle${q}`, { method: 'POST' }); sdLastVer = -1; fetchState(); }
async function playMp3(idx) { await fetch(`/api/mp3/play?id=${idx}`, { method: 'POST' }); fetchState(); }
async function mp3Cmd(cmd) { await fetch(`/api/mp3/cmd?c=${cmd}`, { method: 'POST' }); sdLastVer = -1; fetchState(); }
async function sdPlayFav(shuf) { await fetch(`/api/mp3/playfav?shuf=${shuf ? 1 : 0}`, { method: 'POST' }); sdLastVer = -1; fetchState(); }
async function sdToggleFav(idx, val) { await fetch(`/api/mp3/fav?id=${idx}&v=${val}`, { method: 'POST' }); sdLastVer = -1; fetchState(); }

// Yandex actions
async function saveYmToken() {
  const tok = document.getElementById('ymTokenInput').value.trim();
  if (!tok) return alert('Вставьте OAuth-токен');
  await fetch('/api/ym/token', { method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body: 'token=' + encodeURIComponent(tok) });
  document.getElementById('ymTokenInput').value = '';
  setTimeout(fetchState, 600);
}
async function clearYmToken() {
  if (!confirm('Удалить сохранённый токен Яндекс Музыки?')) return;
  await fetch('/api/ym/token', { method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body: 'token=' });
  fetchState();
}
async function ymSelectSource(idx) { await fetch(`/api/ym/source?id=${idx}`, { method: 'POST' }); setTimeout(fetchState, 500); }
async function ymPlayIdx(idx) { await fetch(`/api/ym/play?id=${idx}`, { method: 'POST' }); setTimeout(fetchState, 500); }
async function ymCmd(c) { await fetch(`/api/ym/cmd?c=${c}`, { method: 'POST' }); setTimeout(fetchState, 500); }
async function ymToggleFav(idx, val) { await fetch(`/api/ym/fav?id=${idx}&v=${val}`, { method: 'POST' }); fetchState(); }

// General / Radio / Weather / Wi-Fi
async function saveCity() {
  const city = document.getElementById('cityInput').value.trim();
  if (!city) return alert('Введите название города');
  cityEdited = false;
  await fetch(`/api/city?name=${encodeURIComponent(city)}`, { method: 'POST' });
  setTimeout(fetchState, 800);
}
async function addStation() {
  const name = document.getElementById('newName').value.trim();
  const url = document.getElementById('newUrl').value.trim();
  if (!name || !url) return alert('Заполните название и ссылку');
  await fetch(`/api/add?name=${encodeURIComponent(name)}&url=${encodeURIComponent(url)}`, { method: 'POST' });
  document.getElementById('newName').value = '';
  document.getElementById('newUrl').value = '';
  fetchState();
}
async function delStation(idx) { await fetch(`/api/del?id=${idx}`, { method: 'POST' }); fetchState(); }
async function playStation(idx) { await fetch(`/api/play?id=${idx}`, { method: 'POST' }); fetchState(); }
async function toggleFavStation(idx, val) { await fetch(`/api/fav?id=${idx}&v=${val}`, { method: 'POST' }); fetchState(); }
async function setVol(v) { document.getElementById('volVal').textContent = Math.round(v * 100 / 21); await fetch(`/api/vol?v=${v}`, { method: 'POST' }); }
async function toggleStandby() { await fetch('/api/standby', { method: 'POST' }); fetchState(); }
async function toggleCurrentFav() { await fetch('/api/fav/current', { method: 'POST' }); mrLastVer = -1; sdLastVer = -1; fetchState(); }
async function toggleAmp() { await fetch('/api/amp/toggle', { method: 'POST' }); fetchState(); }

async function loadWifiList() {
  const el = document.getElementById('wifiSavedList');
  try {
    const res = await fetch('/api/wifi/list');
    const nets = await res.json();
    if (!nets || nets.length === 0) { el.innerHTML = '<div class="st-url">Нет сохранённых сетей</div>'; return; }
    el.innerHTML = '';
    nets.forEach((n, idx) => {
      el.innerHTML += `<div class="station-item"><div class="st-info"><div class="st-name">${idx + 1}. ${escapeHtml(n.ssid)}</div></div><div class="st-actions"><button class="del" onclick="delWifiNet(${idx})">✕</button></div></div>`;
    });
  } catch (e) {}
}
async function addWifiNet(doConn) {
  const ssid = document.getElementById('wifiSsidIn').value.trim();
  const pass = document.getElementById('wifiPassIn').value;
  if (!ssid) return alert('Введите имя сети (SSID)');
  await fetch('/api/wifi/save', {
    method: 'POST',
    headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
    body: 'ssid=' + encodeURIComponent(ssid) + '&pass=' + encodeURIComponent(pass) + '&connect=' + (doConn ? '1' : '0')
  });
  document.getElementById('wifiSsidIn').value = '';
  document.getElementById('wifiPassIn').value = '';
  document.getElementById('wifiSaveMsg').textContent = doConn ? ('Переподключение к ' + ssid + '...') : ('Сеть ' + ssid + ' сохранена');
  loadWifiList();
}
async function delWifiNet(idx) { await fetch('/api/wifi/del?id=' + idx, { method: 'POST' }); loadWifiList(); }

fetchState();
setInterval(fetchState, 3000);
</script>
</body>
</html>
)rawliteral";