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
  <meta name="viewport" content="width=device-width, initial-scale=1.0, viewport-fit=cover">
  <meta name="theme-color" content="#0c1729">
  <title>Радио Wинегрет — Настройка Wi-Fi</title>
  <style>
    *, *::before, *::after { box-sizing: border-box; -webkit-tap-highlight-color: transparent; }
    :root { --bg: #0c1729; --card: #152540; --accent: #38bdf8; --ok: #10b981; --danger: #ef4444; --text: #f1f5f9; --muted: #94a3b8; }
    html { -webkit-text-size-adjust: 100%; }
    body {
      font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif;
      background: var(--bg);
      color: var(--text);
      margin: 0;
      padding: max(12px, env(safe-area-inset-top)) max(12px, env(safe-area-inset-right)) max(18px, env(safe-area-inset-bottom)) max(12px, env(safe-area-inset-left));
      display: flex;
      justify-content: center;
    }
    .container { width: 100%; max-width: 520px; }
    .card { background: var(--card); border-radius: 14px; padding: 15px; margin-bottom: 12px; box-shadow: 0 4px 14px rgba(0,0,0,0.35); border: 1px solid #22385c; }
    h1 { margin: 0 0 6px 0; font-size: 1.18rem; color: var(--accent); }
    h2 { margin: 0 0 10px 0; font-size: 1.02rem; color: var(--accent); display: flex; justify-content: space-between; align-items: center; gap: 8px; }
    p.sub { margin: 0 0 10px 0; font-size: 0.86rem; color: var(--muted); line-height: 1.38; }
    .form-group { display: flex; flex-direction: column; gap: 10px; }
    .row { display: flex; gap: 8px; }
    input[type="text"], input[type="password"] {
      flex: 1;
      background: #0f1d33;
      border: 1px solid #29426b;
      color: var(--text);
      padding: 11px 12px;
      border-radius: 10px;
      font-size: 16px;
      min-height: 44px;
      min-width: 0;
    }
    button {
      background: var(--accent);
      color: #061322;
      border: none;
      padding: 11px 14px;
      border-radius: 10px;
      font-weight: 600;
      cursor: pointer;
      font-size: 0.92rem;
      min-height: 44px;
      touch-action: manipulation;
    }
    button:active { opacity: 0.85; }
    button.ok { background: var(--ok); color: #fff; }
    button.sec { background: #1e3252; color: #e2e8f0; padding: 8px 12px; font-size: 0.85rem; min-height: 38px; }
    button.del { background: var(--danger); color: #fff; padding: 6px 11px; font-size: 0.85rem; min-height: 36px; }
    .item { display: flex; justify-content: space-between; align-items: center; padding: 11px 0; border-bottom: 1px solid #22385c; gap: 8px; min-height: 46px; }
    .item:last-child { border-bottom: none; }
    .net-name { font-weight: 600; cursor: pointer; word-break: break-word; padding: 4px 0; flex: 1; }
    .net-name:active { color: var(--accent); }
    .meta { font-size: 0.82rem; color: var(--muted); flex-shrink: 0; }
    .msg { font-size: 0.86rem; margin-top: 8px; color: #86efac; min-height: 1.1em; }
    .scroll { max-height: 280px; overflow-y: auto; -webkit-overflow-scrolling: touch; }
    @media (max-width: 400px) {
      .row { flex-direction: column; }
    }
  </style>
</head>
<body>
<div class="container">
  <div class="card">
    <h1>Настройка Wi-Fi (ESP32 Radio)</h1>
    <p class="sub">Добавьте вашу сеть 2.4 ГГц. Данные сохраняются в энергонезависимую память ESP32.</p>
    <div class="form-group">
      <input type="text" id="ssid" placeholder="Имя сети Wi-Fi (SSID)" autocomplete="off" autocapitalize="none">
      <input type="password" id="pass" placeholder="Пароль Wi-Fi (пусто для открытой сети)">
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
      <button class="ok" style="padding:8px 12px;font-size:0.85rem;min-height:38px;" onclick="connectNow()">Подключиться ▶</button>
    </h2>
    <div id="savedList"><div class="meta">Загрузка...</div></div>
  </div>
</div>

<script>
function esc(s) {
  return String(s || '').replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
}

function pickSsid(name) {
  document.getElementById('ssid').value = name || '';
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
    el.innerHTML = nets.map(n => {
      const lock = n.enc ? '🔒 ' : '🔓 ';
      return `<div class="item">
        <div class="net-name" data-ssid="${esc(n.ssid)}" onclick="pickSsid(this.dataset.ssid)">${lock}${esc(n.ssid)}</div>
        <div class="meta">${n.rssi} dBm</div>
      </div>`;
    }).join('');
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
    el.innerHTML = nets.map((n, idx) => `
      <div class="item">
        <div class="net-name">${idx + 1}. ${esc(n.ssid)}</div>
        <button class="del" onclick="delSaved(${idx})">✕</button>
      </div>`).join('');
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
  <meta name="viewport" content="width=device-width, initial-scale=1.0, viewport-fit=cover">
  <meta name="theme-color" content="#0c1729">
  <meta name="mobile-web-app-capable" content="yes">
  <meta name="apple-mobile-web-app-capable" content="yes">
  <meta name="apple-mobile-web-app-status-bar-style" content="black-translucent">
  <meta name="apple-mobile-web-app-title" content="Wинегрет">
  <link rel="manifest" href="/manifest.json">
  <link rel="apple-touch-icon" href="/icon.png">
  <title>Радио Wинегрет</title>
  <link rel="icon" type="image/svg+xml" href="data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 64 64'%3E%3Crect x='3' y='3' width='58' height='58' rx='13' fill='%230d0d0f' stroke='%23f59e24' stroke-width='4'/%3E%3Cpath d='M36 16a10 10 0 0 1 14 0M32 12a16 16 0 0 1 22 0M40 20a5 5 0 0 1 6 0' fill='none' stroke='%23f59e24' stroke-width='2.6' stroke-linecap='round'/%3E%3Ctext x='20' y='44' text-anchor='middle' font-family='sans-serif' font-weight='900' font-size='26' fill='%23f8f5ec'%3EW%3C/text%3E%3Cpath d='M38 24v9c0 3 2 5 4 6v11h4V39c2-1 4-3 4-6v-9h-2v8h-1.5v-8h-2v8H43v-8h-2v8h-1.5v-8z' fill='%23f8f5ec'/%3E%3C/svg%3E">
  <style>
    *, *::before, *::after { box-sizing: border-box; -webkit-tap-highlight-color: transparent; }
    :root {
      --bg: #0c1729;
      --card: #152540;
      --subcard: #0f1d33;
      --accent: #38bdf8;
      --ym: #ffcc00;
      --mr: #0077ff;
      --wa: #22c55e;
      --danger: #ef4444;
      --ok: #10b981;
      --warn: #f59e0b;
      --text: #f1f5f9;
      --muted: #94a3b8;
    }
    html { -webkit-text-size-adjust: 100%; }
    body {
      font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif;
      background: var(--bg);
      color: var(--text);
      margin: 0;
      padding: max(8px, env(safe-area-inset-top)) max(10px, env(safe-area-inset-right)) max(22px, env(safe-area-inset-bottom)) max(10px, env(safe-area-inset-left));
      display: flex;
      justify-content: center;
      overscroll-behavior-y: contain;
    }
    .container { width: 100%; max-width: 580px; }
    .card {
      background: var(--card);
      border-radius: 14px;
      padding: 14px;
      margin-bottom: 11px;
      box-shadow: 0 4px 14px rgba(0,0,0,0.35);
      border: 1px solid #22385c;
    }
    .card.wa-card { background: #141a24; border: 1px solid #475569; }
    h2 {
      margin: 0 0 10px 0;
      font-size: 1.02rem;
      color: var(--accent);
      display: flex;
      justify-content: space-between;
      align-items: center;
      gap: 8px;
      flex-wrap: wrap;
    }
    .card-desc { margin: 0; font-size: 0.85rem; color: var(--muted); line-height: 1.38; }

    /* Липкая панель вкладок для удобного переключения на смартфоне */
    .tabs-sticky {
      position: sticky;
      top: 0;
      z-index: 30;
      background: rgba(12, 23, 41, 0.92);
      backdrop-filter: blur(8px);
      -webkit-backdrop-filter: blur(8px);
      padding: 4px 0 6px 0;
      margin-bottom: 2px;
    }
    .mode-tabs { display: grid; grid-template-columns: repeat(4, 1fr); gap: 4px; }
    .mode-tabs button {
      position: relative;
      display: inline-flex;
      align-items: center;
      justify-content: center;
      gap: 3px;
      background: linear-gradient(180deg, #21375a 0%, #182944 100%);
      color: #cbd5e1;
      padding: 5px 3px;
      min-height: 30px;
      min-width: 0;
      border-radius: 8px;
      border: 1px solid #2d4772;
      box-shadow: inset 0 1px 0 rgba(255,255,255,0.08), 0 1px 3px rgba(0,0,0,0.25);
      font-weight: 600;
      font-size: 0.74rem;
      line-height: 1.1;
      white-space: nowrap;
      overflow: hidden;
      text-overflow: ellipsis;
      cursor: pointer;
      touch-action: manipulation;
      transition: transform .08s, background .15s, border-color .15s;
    }
    .mode-tabs button:active { transform: translateY(1px); }
    .mode-tabs button .tab-dot {
      display: none;
      width: 5px;
      height: 5px;
      border-radius: 50%;
      background: #22c55e;
      box-shadow: 0 0 6px #22c55e;
      flex-shrink: 0;
    }
    .mode-tabs button.is-playing { border-color: rgba(34, 197, 94, 0.55); }
    .mode-tabs button.is-playing .tab-dot { display: inline-block; }
    .mode-tabs button.active { background: linear-gradient(180deg, #56ccf2 0%, #29a8df 100%); color: #051322; border-color: #7dd3fc; }
    .mode-tabs button.active-ym { background: linear-gradient(180deg, #ffe047 0%, #f5b800 100%); color: #111; border-color: #fde047; }
    .mode-tabs button.active-mr { background: linear-gradient(180deg, #2b8cff 0%, #0066e6 100%); color: #fff; border-color: #60a5fa; }
    .mode-tabs button.active-wa { background: linear-gradient(180deg, #34d399 0%, #16a34a 100%); color: #042411; border-color: #6ee7b7; }
    .mode-tabs button.active .tab-dot,
    .mode-tabs button.active-ym .tab-dot,
    .mode-tabs button.active-mr .tab-dot,
    .mode-tabs button.active-wa .tab-dot {
      background: #062814;
      box-shadow: none;
    }
    @media (max-width: 420px) {
      .mode-tabs { grid-template-columns: repeat(4, 1fr); gap: 3px; }
      .mode-tabs button { font-size: 0.68rem; min-height: 28px; padding: 4px 2px; gap: 2px; }
    }

    /* Блок «Сейчас играет»: обложка слева, метаданные справа */
    .now-hdr-right { display: flex; align-items: center; gap: 7px; margin-left: auto; }
    .jump-active-btn {
      background: #1a3152;
      color: #7dd3fc;
      border: 1px solid #2e5284;
      border-radius: 999px;
      padding: 5px 10px;
      min-height: 30px;
      font-size: 0.76rem;
      font-weight: 600;
      cursor: pointer;
      touch-action: manipulation;
    }
    .now-wrap {
      display: flex;
      flex-direction: row;
      flex-wrap: nowrap;
      gap: 12px;
      align-items: center;
      margin-bottom: 12px;
    }
    .cover-img {
      width: 74px;
      height: 74px;
      border-radius: 11px;
      object-fit: cover;
      border: 1px solid #2b4570;
      background: #0b1424;
      display: none;
      flex-shrink: 0;
    }
    .now-meta { min-width: 0; flex: 1; }
    .now-playing {
      font-size: 1.02rem;
      font-weight: 700;
      margin-bottom: 3px;
      white-space: nowrap;
      overflow: hidden;
      text-overflow: ellipsis;
    }
    .track {
      color: #e2e8f0;
      font-size: 0.91rem;
      line-height: 1.32;
      min-height: 1.2em;
      margin-bottom: 3px;
      word-break: break-word;
    }
    .stream-meta { color: var(--muted); font-size: 0.8rem; }

    /* Ползунки (крупный бегунок под палец) */
    input[type="range"] {
      -webkit-appearance: none;
      appearance: none;
      width: 100%;
      height: 32px;
      background: transparent;
      margin: 0;
      padding: 0;
      cursor: pointer;
      touch-action: pan-y;
    }
    input[type="range"]:focus { outline: none; }
    input[type="range"]::-webkit-slider-runnable-track {
      height: 7px;
      background: #22385c;
      border-radius: 999px;
      border: 1px solid #2f4b78;
    }
    input[type="range"]::-webkit-slider-thumb {
      -webkit-appearance: none;
      appearance: none;
      width: 24px;
      height: 24px;
      border-radius: 50%;
      background: var(--accent);
      border: 2px solid #0c1729;
      box-shadow: 0 2px 6px rgba(0,0,0,0.45);
      margin-top: -10px;
    }
    input[type="range"]::-moz-range-track {
      height: 7px;
      background: #22385c;
      border-radius: 999px;
      border: 1px solid #2f4b78;
    }
    input[type="range"]::-moz-range-thumb {
      width: 24px;
      height: 24px;
      border-radius: 50%;
      background: var(--accent);
      border: 2px solid #0c1729;
      box-shadow: 0 2px 6px rgba(0,0,0,0.45);
    }

    /* Hi-Fi дека управления воспроизведением */
    .ctrl-bar {
      display: none;
      justify-content: center;
      gap: 8px;
      margin-bottom: 11px;
      padding: 8px;
      background: linear-gradient(180deg, #0b1628 0%, #0f1e36 100%);
      border: 1px solid #1e3354;
      border-radius: 14px;
      box-shadow: inset 0 1px 0 rgba(255,255,255,0.04), 0 4px 10px rgba(0,0,0,0.28);
    }
    .ctrl-bar.show { display: flex; }
    .ctrl-bar button {
      position: relative;
      flex: 1 1 0;
      min-width: 0;
      max-width: 74px;
      aspect-ratio: 1 / 1;
      min-height: 60px;
      display: flex;
      flex-direction: column;
      align-items: center;
      justify-content: center;
      gap: 0;
      padding: 0;
      border-radius: 13px;
      background: linear-gradient(180deg, #253d63 0%, #182944 100%);
      border: 1px solid #335282;
      box-shadow: inset 0 1px 0 rgba(255,255,255,0.12), 0 2px 5px rgba(0,0,0,0.32);
      color: #e2e8f0;
      font-size: 0.8rem;
      font-weight: 600;
      letter-spacing: 0.01em;
      cursor: pointer;
      touch-action: manipulation;
      transition: transform .08s, filter .15s, border-color .15s;
    }
    .ctrl-bar button svg {
      width: 30px;
      height: 30px;
      fill: currentColor;
      flex-shrink: 0;
    }
    .ctrl-bar button.ctrl-main svg {
      width: 34px;
      height: 34px;
    }
    .ctrl-bar button span {
      display: none;
    }
    .ctrl-bar button:active {
      transform: translateY(1px) scale(0.985);
      box-shadow: inset 0 2px 4px rgba(0,0,0,0.45);
    }
    .ctrl-bar button.ctrl-main {
      flex: 1 1 0;
      max-width: 74px;
      background: linear-gradient(180deg, #38bdf8 0%, #0284c7 100%);
      border-color: #7dd3fc;
      color: #041322;
      font-weight: 700;
      box-shadow: inset 0 1px 0 rgba(255,255,255,0.45), 0 3px 10px rgba(56, 189, 248, 0.28);
    }
    .ctrl-bar button.ctrl-main.is-paused {
      background: linear-gradient(180deg, #34d399 0%, #059669 100%);
      border-color: #6ee7b7;
      color: #031f13;
      box-shadow: inset 0 1px 0 rgba(255,255,255,0.45), 0 3px 10px rgba(16, 185, 129, 0.28);
    }
    .ctrl-bar button.ctrl-shuf::after {
      content: "";
      position: absolute;
      top: 5px;
      right: 6px;
      width: 5px;
      height: 5px;
      border-radius: 50%;
      background: #475569;
    }
    .ctrl-bar button.on,
    .ctrl-bar button.on-wa {
      background: linear-gradient(180deg, #14b8a6 0%, #0f766e 100%);
      border-color: #5eead4;
      color: #ffffff;
      box-shadow: inset 0 1px 0 rgba(255,255,255,0.28), 0 0 10px rgba(20, 184, 166, 0.32);
    }
    .ctrl-bar button.on::after,
    .ctrl-bar button.on-wa::after {
      background: #a7f3d0;
      box-shadow: 0 0 6px #a7f3d0;
    }

    /* Блок громкости сверху + ряд кнопок EQ / Избранное / Усилитель / Сон снизу */
    .vol-wrap { position: relative; }
    .vol-box {
      display: flex;
      flex-direction: column;
      gap: 7px;
      padding: 8px 10px;
      background: #0d1a2e;
      border: 1px solid #1e3354;
      border-radius: 12px;
    }
    .vol-slider-row {
      display: flex;
      align-items: center;
      gap: 10px;
    }
    .vol-label {
      font-size: 0.86rem;
      white-space: nowrap;
      font-variant-numeric: tabular-nums;
      min-width: 76px;
      color: #cbd5e1;
      flex-shrink: 0;
    }
    .vol-slider-row input[type="range"] {
      flex: 1 1 auto;
      min-width: 0;
    }
    .vol-actions {
      display: flex;
      align-items: center;
      gap: 7px;
      width: 100%;
    }
    .vol-actions button {
      flex: 1 1 0;
      min-width: 0;
      height: 36px;
      min-height: 36px;
      padding: 0 8px;
      display: inline-flex;
      align-items: center;
      justify-content: center;
      gap: 0;
      border-radius: 9px;
      font-size: 1.1rem;
      font-weight: 600;
      line-height: 1;
      white-space: nowrap;
      touch-action: manipulation;
      box-shadow: inset 0 1px 0 rgba(255,255,255,0.14), 0 2px 4px rgba(0,0,0,0.3);
    }
    .vol-actions button svg {
      width: 21px;
      height: 21px;
      fill: currentColor;
      flex-shrink: 0;
    }
    #eqToggleBtn {
      background: linear-gradient(180deg, #253d63 0%, #192b47 100%);
      color: #e2e8f0;
      border: 1px solid #355587;
    }
    #eqToggleBtn.has-eq {
      border-color: rgba(56, 189, 248, 0.75);
      color: #7dd3fc;
    }
    #eqToggleBtn.open {
      background: linear-gradient(180deg, #38bdf8 0%, #0284c7 100%);
      border-color: #7dd3fc;
      color: #041322;
    }
    #curFavBtn {
      background: linear-gradient(180deg, #253d63 0%, #192b47 100%);
      border: 1px solid #355587;
      color: #cbd5e1;
    }
    #curFavBtn.on {
      background: linear-gradient(180deg, #facc15 0%, #ca8a04 100%);
      border-color: #fde047;
      color: #1c1300;
    }
    #ampBtn.play {
      background: linear-gradient(180deg, #22c55e 0%, #15803d 100%);
      border: 1px solid #4ade80;
      color: #fff;
    }
    #ampBtn.sec-btn {
      background: linear-gradient(180deg, #253d63 0%, #192b47 100%);
      border: 1px solid #355587;
      color: #cbd5e1;
    }
    #pwrBtn {
      background: linear-gradient(180deg, #fbbf24 0%, #d97706 100%);
      border: 1px solid #fde68a;
      color: #140c00;
      font-weight: 700;
    }
    #pwrBtn.is-standby {
      background: linear-gradient(180deg, #22c55e 0%, #15803d 100%);
      border: 1px solid #4ade80;
      color: #fff;
    }

    /* Выпадающее окно эквалайзера */
    .eq-dropdown {
      display: none;
      margin-top: 9px;
      padding: 12px;
      background: #0c182c;
      border: 1px solid #335588;
      border-radius: 12px;
      box-shadow: 0 10px 24px rgba(0,0,0,0.5);
    }
    .eq-dropdown.open { display: block; }
    .eq-drop-head {
      display: flex;
      align-items: center;
      justify-content: space-between;
      margin-bottom: 9px;
      font-size: 0.92rem;
      font-weight: 700;
      color: var(--accent);
    }
    .eq-drop-close {
      background: #1e3252;
      color: #cbd5e1;
      border: 1px solid #2b4570;
      border-radius: 8px;
      padding: 6px 11px;
      min-height: 34px;
      font-size: 0.84rem;
      cursor: pointer;
      touch-action: manipulation;
    }

    /* Настройки устройства */
    .setting-list { display: flex; flex-direction: column; }
    .setting-row {
      display: flex;
      align-items: center;
      justify-content: space-between;
      gap: 12px;
      min-height: 46px;
      padding: 8px 2px;
      border-bottom: 1px solid #22385c;
      font-size: 0.94rem;
    }
    .setting-row:last-child { border-bottom: none; padding-bottom: 2px; }
    .source-screensaver-select {
      width: min(230px, 60%);
      min-height: 40px;
      padding: 6px 10px;
      border: 1px solid #31517a;
      border-radius: 9px;
      background: #10223a;
      color: #e7eef7;
      font: inherit;
      font-size: 16px;
    }
    .setting-group {
      background: var(--subcard);
      border: 1px solid #22385c;
      border-radius: 11px;
      padding: 6px 12px 10px;
      margin-top: 10px;
    }
    .setting-group:first-of-type { margin-top: 2px; }
    .setting-group .setting-row {
      border-bottom: 1px solid #1b2f4f;
      padding: 7px 0 8px;
      min-height: 44px;
    }
    .setting-group .setting-row:last-child { border-bottom: none; padding-bottom: 2px; }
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
      font-size: 0.88rem;
      color: #cbd5e1;
    }
    .setting-range-head b {
      color: var(--accent);
      font-variant-numeric: tabular-nums;
      font-size: 0.92rem;
    }
    .setting-group.disabled-controls .setting-row:not(:first-child),
    .setting-group.disabled-controls .setting-range {
      opacity: 0.48;
    }
    .switch { position: relative; display: inline-block; width: 52px; height: 28px; flex-shrink: 0; touch-action: manipulation; }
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
      width: 22px;
      height: 22px;
      left: 2px;
      top: 2px;
      background: #f8fafc;
      border-radius: 50%;
      box-shadow: 0 1px 3px rgba(0,0,0,0.4);
      transition: transform .18s;
    }
    .switch input:checked + .switch-track { background: #0d9488; border-color: #14b8a6; }
    .switch input:checked + .switch-track:before { transform: translateX(24px); }

    /* Эквалайзер */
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

    /* Формы, списки, кнопки (font-size: 16px предотвращает авто-зум на iOS) */
    .row { display: flex; gap: 8px; }
    .form-group { display: flex; flex-direction: column; gap: 9px; }
    input[type="text"], input[type="password"] {
      flex: 1;
      background: #0f1d33;
      border: 1px solid #29426b;
      color: var(--text);
      padding: 10px 12px;
      border-radius: 10px;
      font-size: 16px;
      min-height: 42px;
      min-width: 0;
    }
    button {
      background: var(--accent);
      color: #061322;
      border: none;
      padding: 10px 12px;
      min-height: 40px;
      border-radius: 10px;
      font-weight: 600;
      cursor: pointer;
      font-size: 0.9rem;
      touch-action: manipulation;
    }
    button:active { opacity: 0.82; }
    button:disabled { opacity: 0.4; cursor: default; }
    button.ym-btn { background: var(--ym); color: #111; }
    button.mr-btn { background: var(--mr); color: #fff; }
    button.wa-btn { background: #16a34a; color: #fff; }
    button.shuf-btn { background: #0f766e; color: #fff; }
    button.shuf-sm { background: #0f766e; color: #fff; padding: 7px 10px; min-height: 38px; font-size: 0.85rem; }
    button.sec-btn { background: #1e3252; color: #e2e8f0; padding: 8px 11px; min-height: 38px; font-size: 0.84rem; border: 1px solid #2b4570; }
    button.del { background: var(--danger); color: #fff; padding: 7px 11px; min-height: 38px; font-size: 0.85rem; }
    button.fav { background: #1e3252; color: #94a3b8; padding: 7px 11px; min-height: 38px; font-size: 0.9rem; }
    button.fav.on { background: #ca8a04; color: #fff; }
    button.play { background: var(--ok); color: #fff; padding: 7px 13px; min-height: 38px; font-size: 0.86rem; }
    button.activate-src-btn {
      background: #173052;
      color: #7dd3fc;
      border: 1px solid #2d558a;
      padding: 6px 10px;
      min-height: 34px;
      font-size: 0.78rem;
      border-radius: 8px;
    }
    .station-item {
      display: flex;
      justify-content: space-between;
      align-items: center;
      padding: 10px 0;
      border-bottom: 1px solid #22385c;
      gap: 8px;
      min-height: 50px;
    }
    .station-item:last-child { border-bottom: none; }
    .st-info { overflow: hidden; text-overflow: ellipsis; flex: 1; min-width: 0; }
    .st-name { font-weight: 600; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; font-size: 0.93rem; }
    .st-url { font-size: 0.8rem; color: var(--muted); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
    .st-actions { display: flex; gap: 6px; flex-shrink: 0; }
    /* Книга в ухе: плеер и книжная полка */
    .book-now {
      display: flex;
      gap: 12px;
      align-items: center;
      background: linear-gradient(135deg, #251d14 0%, #1a1510 100%);
      border: 1px solid #594429;
      border-radius: 12px;
      padding: 12px;
      margin-bottom: 10px;
      box-shadow: 0 4px 14px rgba(0,0,0,0.35);
    }
    .book-now-cover {
      width: 64px;
      height: 88px;
      border-radius: 6px;
      flex-shrink: 0;
      object-fit: cover;
      background: linear-gradient(160deg, #4b2e1a, #24150b);
      border: 1px solid #7d5d36;
      box-shadow: 2px 3px 8px rgba(0,0,0,0.45);
      display: flex;
      align-items: center;
      justify-content: center;
      color: #e6c07b;
      font-size: 1.5rem;
      overflow: hidden;
    }
    .book-now-cover img { width: 100%; height: 100%; object-fit: cover; display: block; }
    .book-now-meta { flex: 1; min-width: 0; }
    .book-now-top { display: flex; align-items: center; justify-content: space-between; gap: 6px; margin-bottom: 3px; }
    .book-now-badge {
      font-size: 0.72rem;
      font-weight: 700;
      letter-spacing: 0.04em;
      text-transform: uppercase;
      padding: 2px 7px;
      border-radius: 99px;
      background: rgba(230,192,123,0.16);
      color: #e6c07b;
      border: 1px solid rgba(230,192,123,0.35);
    }
    .book-now-badge.busy { background: rgba(56,189,248,0.18); color: #7dd3fc; border-color: rgba(56,189,248,0.4); }
    .book-now-badge.paused { background: rgba(148,163,184,0.15); color: #cbd5e1; border-color: rgba(148,163,184,0.3); }
    .book-now-title { font-weight: 700; font-size: 0.98rem; color: #f8efe0; line-height: 1.25; overflow: hidden; text-overflow: ellipsis; display: -webkit-box; -webkit-line-clamp: 2; -webkit-box-orient: vertical; }
    .book-now-author { font-size: 0.82rem; color: #c7b293; margin-top: 2px; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
    .book-now-ch { font-size: 0.8rem; color: #e6c07b; margin-top: 5px; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
    .book-prog-wrap { margin-top: 7px; }
    .book-prog-track { height: 5px; background: #362a1d; border-radius: 99px; overflow: hidden; }
    .book-prog-fill { height: 100%; background: linear-gradient(90deg, #c99748, #f3d28f); border-radius: 99px; width: 0%; transition: width 0.4s linear; }
    .book-prog-time { display: flex; justify-content: space-between; font-size: 0.74rem; color: #b5a389; margin-top: 3px; font-variant-numeric: tabular-nums; }
    .book-transport {
      display: grid;
      grid-template-columns: 1fr 1fr 1.35fr 1fr 1fr;
      gap: 7px;
      margin-bottom: 10px;
    }
    .book-tr-btn {
      display: inline-flex;
      align-items: center;
      justify-content: center;
      gap: 4px;
      min-height: 54px;
      border-radius: 11px;
      border: 1px solid #4d3b25;
      background: #231c15;
      color: #f0dfc4;
      font-size: 0.92rem;
      font-weight: 600;
      cursor: pointer;
      padding: 8px 4px;
    }
    .book-tr-btn:active { background: #33281d; transform: scale(0.97); }
    .book-tr-btn.main {
      background: linear-gradient(135deg, #c99748, #a9772c);
      border-color: #e6c07b;
      color: #1a130b;
    }
    .book-tr-btn.main svg { width: 24px; height: 24px; fill: currentColor; }
    .book-add-row { display: flex; gap: 6px; margin-bottom: 6px; }
    .book-add-row input { flex: 1; min-width: 0; }
    .book-status-line {
      font-size: 0.82rem;
      color: #b5a389;
      margin-bottom: 10px;
      min-height: 1.1em;
    }
    .book-status-line.busy { color: #7dd3fc; }
    .book-status-line.ok { color: #86efac; }
    .book-status-line.err { color: #fca5a5; }
    .book-shelf-head {
      display: flex;
      align-items: center;
      justify-content: space-between;
      margin-top: 6px;
      margin-bottom: 8px;
      padding-top: 8px;
      border-top: 1px solid #302820;
      font-size: 0.84rem;
      font-weight: 700;
      color: #e6c07b;
      text-transform: uppercase;
      letter-spacing: 0.04em;
    }
    .book-shelf-item {
      margin-bottom: 8px;
      border-radius: 11px;
      border: 1px solid #352b20;
      background: #1b1713;
      overflow: hidden;
    }
    .book-shelf-item.active {
      border-color: #a97f3c;
      box-shadow: 0 0 0 1px rgba(230,192,123,0.2);
    }
    .book-card-row {
      display: flex;
      align-items: center;
      gap: 10px;
      padding: 9px 10px;
      cursor: pointer;
    }
    .book-card-row:active { background: #26201a; }
    .book-mini-cov {
      width: 42px;
      height: 58px;
      border-radius: 5px;
      flex-shrink: 0;
      background: linear-gradient(160deg, #4b2e1a, #24150b);
      border: 1px solid #6b4f2d;
      display: flex;
      align-items: center;
      justify-content: center;
      color: #e6c07b;
      font-size: 1.1rem;
      overflow: hidden;
    }
    .book-mini-cov img { width: 100%; height: 100%; object-fit: cover; display: block; }
    .book-card-info { flex: 1; min-width: 0; }
    .book-card-title { font-weight: 700; font-size: 0.92rem; color: #f3e8d7; line-height: 1.22; word-break: break-word; }
    .book-card-author { color: #b7a68e; font-size: 0.8rem; margin-top: 2px; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
    .book-card-progress { color: #e6c07b; font-size: 0.76rem; margin-top: 4px; display: flex; align-items: center; gap: 6px; }
    .book-card-bar { flex: 1; max-width: 90px; height: 4px; background: #33281d; border-radius: 99px; overflow: hidden; }
    .book-card-bar > i { display: block; height: 100%; background: #d4a259; }
    .book-card-play {
      width: 38px;
      height: 38px;
      border-radius: 50%;
      border: 1px solid #7d5d36;
      background: #2b2217;
      color: #e6c07b;
      display: inline-flex;
      align-items: center;
      justify-content: center;
      flex-shrink: 0;
      cursor: pointer;
      padding: 0;
    }
    .book-card-play:active { background: #c99748; color: #1a130b; }
    .book-card-play svg { width: 18px; height: 18px; fill: currentColor; }
    .book-chapters-wrap {
      border-top: 1px solid #30271e;
      background: #14110e;
      padding: 6px 8px 8px;
    }
    .book-chapters-list {
      max-height: 38vh;
      overflow-y: auto;
      -webkit-overflow-scrolling: touch;
    }
    .book-chapter-item {
      display: flex;
      align-items: center;
      justify-content: space-between;
      gap: 8px;
      width: 100%;
      text-align: left;
      background: transparent;
      color: #d6cbb9;
      border: none;
      border-bottom: 1px solid #262019;
      padding: 8px 6px;
      font-size: 0.85rem;
      cursor: pointer;
    }
    .book-chapter-item:last-child { border-bottom: none; }
    .book-chapter-item:active { background: #262019; }
    .book-chapter-item.current { color: #f3d28f; font-weight: 700; }
    .book-chapter-name { flex: 1; min-width: 0; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
    .book-chapter-dur { flex-shrink: 0; font-size: 0.76rem; color: #9c8c75; font-variant-numeric: tabular-nums; }
    .book-del-btn {
      display: block;
      width: 100%;
      margin-top: 8px;
      background: rgba(185,28,28,0.18);
      color: #fca5a5;
      border: 1px solid rgba(239,68,68,0.4);
      border-radius: 8px;
      padding: 8px 12px;
      min-height: 38px;
      font-size: 0.84rem;
      font-weight: 600;
      cursor: pointer;
    }
    .book-del-btn:active { background: #b91c1c; color: #fff; }
    .active-badge { color: #34d399; font-size: 0.82rem; margin-left: 6px; }
    .ym-badge { color: var(--ym); font-size: 0.82rem; font-weight: 600; }
    .mr-badge { color: #60a5fa; font-size: 0.82rem; font-weight: 600; }
    .wa-badge { color: #4ade80; font-size: 0.82rem; font-weight: 600; font-family: monospace; }
    .err-box { color: #fca5a5; font-size: 0.84rem; margin-top: 6px; }
    .ok-box { color: #86efac; font-size: 0.84rem; margin-top: 6px; }
    .weather-pill { font-size: 0.84rem; color: #bae6fd; font-weight: 600; white-space: nowrap; }
    .scroll-list {
      max-height: 54vh;
      overflow-y: auto;
      -webkit-overflow-scrolling: touch;
      overscroll-behavior-y: contain;
    }
    .pager { display: flex; align-items: center; justify-content: space-between; gap: 6px; margin: 10px 0 6px 0; }
    .pager-info { font-size: 0.82rem; color: var(--muted); text-align: center; flex: 1; }
    .crumbs {
      display: flex;
      flex-wrap: wrap;
      align-items: center;
      gap: 6px;
      margin-bottom: 10px;
      font-size: 0.85rem;
      background: #0f1d33;
      padding: 8px 10px;
      border-radius: 9px;
      border: 1px solid #22385c;
    }
    .crumbs.wa-crumbs { background: #020617; border-color: #334155; font-family: monospace; }
    .crumb { color: #60a5fa; cursor: pointer; font-weight: 600; padding: 2px 0; touch-action: manipulation; }
    .wa-crumbs .crumb { color: #4ade80; }
    .crumb:active { text-decoration: underline; }
    .crumb-cur { color: #f1f5f9; font-weight: 600; }
    .wa-crumbs .crumb-cur { color: #facc15; }
    .crumb-sep { color: #475569; }
    .fm-bar { display: flex; gap: 6px; margin-bottom: 9px; flex-wrap: wrap; }
    .fm-bar button { padding: 8px 10px; min-height: 38px; font-size: 0.82rem; flex: 1 1 auto; }
    .folder-row { cursor: pointer; touch-action: manipulation; }
    .folder-name { font-weight: 600; color: #fde047; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; padding: 3px 0; }
    .wa-track { color: #4ade80; font-family: ui-monospace, SFMono-Regular, Menlo, monospace; font-size: 0.88rem; }
    .sec-sep {
      font-size: 0.76rem;
      color: var(--muted);
      text-transform: uppercase;
      letter-spacing: 0.04em;
      padding: 8px 0 4px 0;
      border-bottom: 1px solid #22385c;
    }
    details summary {
      cursor: pointer;
      font-weight: 600;
      color: var(--accent);
      list-style: none;
      display: flex;
      justify-content: space-between;
      align-items: center;
      min-height: 36px;
      touch-action: manipulation;
    }
    details summary::-webkit-details-marker { display: none; }
    .pin-grid { display: grid; grid-template-columns: repeat(2, 1fr); gap: 8px; margin-top: 8px; }
    .pin-field { display: flex; flex-direction: column; gap: 3px; font-size: 0.8rem; color: var(--muted); }
    .pin-field input[type="number"], .pin-field select {
      width: 100%; background: #0f1d33; border: 1px solid #29426b; color: var(--text);
      padding: 8px 10px; border-radius: 8px; font-size: 0.92rem; min-height: 38px;
    }
    .pin-chk { display: flex; align-items: center; gap: 7px; font-size: 0.84rem; color: #e2e8f0; cursor: pointer; min-height: 34px; }
    .pin-chk input { width: auto; min-height: auto; accent-color: var(--accent); }
    .pin-sec { padding-top: 10px; margin-top: 10px; border-top: 1px solid #22385c; }
    .pin-sec-title { font-size: 0.86rem; font-weight: 700; color: #7dd3fc; margin-bottom: 6px; }
  </style>
</head>
<body>
<div class="container">
  <div class="tabs-sticky">
    <div class="mode-tabs">
      <button id="tabRadio" onclick="openTab('radio')"><span class="tab-dot"></span>Радио</button>
      <button id="tabYandex" onclick="openTab('yandex')"><span class="tab-dot"></span>Яндекс</button>
      <button id="tabMailru" onclick="openTab('mailru')"><span class="tab-dot"></span>Облако</button>
      <button id="tabMp3" onclick="openTab('mp3')"><span class="tab-dot"></span>SD / USB</button>
      <button id="tabPodcast" onclick="openTab('podcast')"><span class="tab-dot"></span>Подкасты</button>
      <button id="tabBook" onclick="openTab('book')"><span class="tab-dot"></span>Книга в ухе</button>
      <button id="tabLbook" onclick="openTab('lbook')"><span class="tab-dot"></span>Аудиокниги</button>
      <button id="tabStaroe" onclick="openTab('staroe')"><span class="tab-dot"></span>Старое радио</button>
      <button id="tabTorrent" onclick="openTab('torrent')"><span class="tab-dot"></span>Торрент</button>
      <button id="tabMds" onclick="openTab('mds')"><span class="tab-dot"></span>МДС</button>
      <button id="tabTv" onclick="openTab('tv')"><span class="tab-dot"></span>📺 ТВ</button>
      <button id="tabVideo" onclick="openTab('video')"><span class="tab-dot"></span>🎬 Видео</button>
      <button id="tabSettings" onclick="setSettingsView()">Настройки</button>
    </div>
  </div>

  <!-- КАРТОЧКА ТЕКУЩЕГО ВОСПРОИЗВЕДЕНИЯ -->
  <div class="card">
    <h2>
      <span id="modeHeader">Сейчас играет</span>
      <span class="now-hdr-right">
        <button id="recBtn" style="display:none; background:#1a3152; color:#cbd5e1; border:1px solid #2e5284; border-radius:999px; padding:4px 10px; min-height:28px; font-size:0.74rem; font-weight:700; cursor:pointer;" title="Запись эфира на microSD (/Records/)" onclick="toggleRadioRec()">⏺ REC</button>
        <button class="jump-active-btn" id="jumpActiveBtn" style="display:none;" onclick="jumpToActiveSource()">← К играющему</button>
        <span class="weather-pill" id="weatherBadge">--°C</span>
      </span>
    </h2>

    <div id="ghUpdateBanner" style="display:none; background:linear-gradient(135deg,#0f2d1e,#123828); border:1px solid #22c55e; border-radius:12px; padding:10px 12px; margin-bottom:10px; align-items:center; justify-content:space-between; gap:8px; flex-wrap:wrap;">
      <span id="ghUpdateBannerText" style="font-weight:700; color:#bbf7d0; font-size:0.88rem;">🚀 Доступна новая прошивка!</span>
      <div style="display:flex; gap:6px; flex-wrap:wrap;">
        <button class="sec-btn" style="padding:6px 10px; min-height:36px;" onclick="showOtaChangelog()">📋 Что нового?</button>
        <button class="ok" style="padding:6px 12px; min-height:36px;" onclick="startCloudOta()">⬇ Обновить</button>
      </div>
      <div id="ghBannerChangelog" style="display:none; width:100%; margin-top:6px; padding:8px 10px; border-radius:8px; background:#091a12; border:1px solid #166534; font-size:0.78rem; color:#d1fae5; white-space:pre-wrap; max-height:220px; overflow:auto; line-height:1.4;"></div>
    </div>
    <div id="alarmRingBanner" style="display:none; background:#7c2d12; border:1px solid #f59e0b; border-radius:12px; padding:10px 12px; margin-bottom:10px; align-items:center; justify-content:space-between; gap:8px; flex-wrap:wrap;">
      <span style="font-weight:700; color:#fef3c7;">⏰ БУДИЛЬНИК ЗВОНИТ!</span>
      <div style="display:flex; gap:8px;">
        <button class="sec-btn" onclick="alarmCmd('snooze')">Отложить</button>
        <button class="del" onclick="alarmCmd('dismiss')">Выключить</button>
      </div>
    </div>
    <div class="now-wrap">
      <img id="coverImg" class="cover-img" alt="Обложка" onerror="this.style.display='none'">
      <div class="now-meta">
        <div class="now-playing" id="stName">Загрузка...</div>
        <div class="track" id="trackTitle">—</div>
        <div class="stream-meta" id="streamMeta"></div>
      </div>
    </div>

    <!-- Яндекс Музыка: управление -->
    <div class="ctrl-bar" id="ymControls">
      <button title="Предыдущий" onclick="ymCmd('prev')">
        <svg viewBox="0 0 24 24"><path d="M6 6h2v12H6zm3.5 6 8.5 6V6z"/></svg>
      </button>
      <button class="ctrl-main" title="Пауза / Пуск" onclick="ymCmd('pause')" id="ymPauseBtn">
        <svg viewBox="0 0 24 24"><path d="M6 19h4V5H6v14zm8-14v14h4V5h-4z"/></svg>
      </button>
      <button title="Следующий" onclick="ymCmd('next')">
        <svg viewBox="0 0 24 24"><path d="M6 18l8.5-6L6 6v12zM16 6v12h2V6h-2z"/></svg>
      </button>
      <button title="Обновить плейлисты" onclick="ymCmd('refresh')">
        <svg viewBox="0 0 24 24"><path d="M17.65 6.35A7.95 7.95 0 0 0 12 4a8 8 0 1 0 7.45 11h-2.08A6 6 0 1 1 12 6c1.66 0 3.14.69 4.22 1.78L13 11h7V4l-2.35 2.35z"/></svg>
      </button>
    </div>

    <!-- Облако Mail.ru: управление -->
    <div class="ctrl-bar" id="mrControls">
      <button title="Предыдущий" onclick="mrCmd('prev')">
        <svg viewBox="0 0 24 24"><path d="M6 6h2v12H6zm3.5 6 8.5 6V6z"/></svg>
      </button>
      <button class="ctrl-main" title="Пауза / Пуск" onclick="mrCmd('pause')" id="mrPauseBtn">
        <svg viewBox="0 0 24 24"><path d="M6 19h4V5H6v14zm8-14v14h4V5h-4z"/></svg>
      </button>
      <button title="Следующий" onclick="mrCmd('next')">
        <svg viewBox="0 0 24 24"><path d="M6 18l8.5-6L6 6v12zM16 6v12h2V6h-2z"/></svg>
      </button>
      <button class="ctrl-shuf" title="Случайный порядок" onclick="mrCmd('shuffle')" id="mrShufBtn">
        <svg viewBox="0 0 24 24"><path d="M10.59 9.17 5.41 4 4 5.41l5.17 5.17 1.42-1.41zM14.5 4l2.04 2.04L4 18.59 5.41 20 17.96 7.46 20 9.5V4h-5.5zm.33 9.41-1.41 1.41 3.13 3.13L14.5 20H20v-5.5l-2.04 2.04-3.13-3.13z"/></svg>
      </button>
      <button title="Обновить папку" onclick="mrCmd('refresh')">
        <svg viewBox="0 0 24 24"><path d="M17.65 6.35A7.95 7.95 0 0 0 12 4a8 8 0 1 0 7.45 11h-2.08A6 6 0 1 1 12 6c1.66 0 3.14.69 4.22 1.78L13 11h7V4l-2.35 2.35z"/></svg>
      </button>
    </div>

    <!-- microSD / USB: управление -->
    <div class="ctrl-bar" id="mp3Controls">
      <button title="Предыдущий" onclick="mp3Cmd('prev')">
        <svg viewBox="0 0 24 24"><path d="M6 6h2v12H6zm3.5 6 8.5 6V6z"/></svg>
      </button>
      <button class="ctrl-main" title="Пауза / Пуск" onclick="mp3Cmd('pause')" id="mp3PauseBtn">
        <svg viewBox="0 0 24 24"><path d="M6 19h4V5H6v14zm8-14v14h4V5h-4z"/></svg>
      </button>
      <button title="Следующий" onclick="mp3Cmd('next')">
        <svg viewBox="0 0 24 24"><path d="M6 18l8.5-6L6 6v12zM16 6v12h2V6h-2z"/></svg>
      </button>
      <button class="ctrl-shuf" title="Случайный порядок" onclick="mp3Cmd('shuffle')" id="mp3ShufBtn">
        <svg viewBox="0 0 24 24"><path d="M10.59 9.17 5.41 4 4 5.41l5.17 5.17 1.42-1.41zM14.5 4l2.04 2.04L4 18.59 5.41 20 17.96 7.46 20 9.5V4h-5.5zm.33 9.41-1.41 1.41 3.13 3.13L14.5 20H20v-5.5l-2.04 2.04-3.13-3.13z"/></svg>
      </button>
      <button id="localRescanBtn" title="Пересканировать носитель" onclick="mp3Cmd('rescan')">
        <svg viewBox="0 0 24 24"><path d="M17.65 6.35A7.95 7.95 0 0 0 12 4a8 8 0 1 0 7.45 11h-2.08A6 6 0 1 1 12 6c1.66 0 3.14.69 4.22 1.78L13 11h7V4l-2.35 2.35z"/></svg>
      </button>
    </div>

    <!-- Подкасты: управление -->
    <div class="ctrl-bar" id="podControls">
      <button title="Назад 30 сек" onclick="podCmd('rw')">
        <svg viewBox="0 0 24 24"><path d="M11.99 5V1l-5 5 5 5V7c3.31 0 6 2.69 6 6s-2.69 6-6 6-6-2.69-6-6h-2c0 4.42 3.58 8 8 8s8-3.58 8-8-3.58-8-8-8z"/><text x="12" y="15.8" text-anchor="middle" font-size="6.8" font-weight="700" font-family="sans-serif" fill="currentColor">30</text></svg>
      </button>
      <button title="Предыдущий выпуск" onclick="podCmd('prev')">
        <svg viewBox="0 0 24 24"><path d="M6 6h2v12H6zm3.5 6 8.5 6V6z"/></svg>
      </button>
      <button class="ctrl-main" title="Пауза / Пуск" onclick="podCmd('pause')" id="podPlayBtn">
        <svg viewBox="0 0 24 24"><path d="M6 19h4V5H6v14zm8-14v14h4V5h-4z"/></svg>
      </button>
      <button title="Следующий выпуск" onclick="podCmd('next')">
        <svg viewBox="0 0 24 24"><path d="M6 18l8.5-6L6 6v12zM16 6v12h2V6h-2z"/></svg>
      </button>
      <button title="Вперёд 30 сек" onclick="podCmd('ff')">
        <svg viewBox="0 0 24 24"><path d="M12.01 5V1l5 5-5 5V7c-3.31 0-6 2.69-6 6s2.69 6 6 6 6-2.69 6-6h2c0 4.42-3.58 8-8 8s-8-3.58-8-8 3.58-8 8-8z"/><text x="12" y="15.8" text-anchor="middle" font-size="6.8" font-weight="700" font-family="sans-serif" fill="currentColor">30</text></svg>
      </button>
    </div>

    <!-- Книга в ухе: управление -->
    <div class="ctrl-bar" id="bookControls">
      <button title="Назад 30 сек" onclick="bookCmd('rw')">
        <svg viewBox="0 0 24 24"><path d="M11.99 5V1l-5 5 5 5V7c3.31 0 6 2.69 6 6s-2.69 6-6 6-6-2.69-6-6h-2c0 4.42 3.58 8 8 8s8-3.58 8-8-3.58-8-8-8z"/><text x="12" y="15.8" text-anchor="middle" font-size="6.8" font-weight="700" font-family="sans-serif" fill="currentColor">30</text></svg>
      </button>
      <button title="Предыдущая глава" onclick="bookCmd('prev')">
        <svg viewBox="0 0 24 24"><path d="M6 6h2v12H6zm3.5 6 8.5 6V6z"/></svg>
      </button>
      <button class="ctrl-main" title="Пауза / Пуск" onclick="bookCmd('pause')" id="bookPlayBtn">
        <svg viewBox="0 0 24 24"><path d="M6 19h4V5H6v14zm8-14v14h4V5h-4z"/></svg>
      </button>
      <button title="Следующая глава" onclick="bookCmd('next')">
        <svg viewBox="0 0 24 24"><path d="M6 18l8.5-6L6 6v12zM16 6v12h2V6h-2z"/></svg>
      </button>
      <button title="Вперёд 30 сек" onclick="bookCmd('ff')">
        <svg viewBox="0 0 24 24"><path d="M12.01 5V1l5 5-5 5V7c-3.31 0-6 2.69-6 6s2.69 6 6 6 6-2.69 6-6h2c0 4.42-3.58 8-8 8s-8-3.58-8-8 3.58-8 8-8z"/><text x="12" y="15.8" text-anchor="middle" font-size="6.8" font-weight="700" font-family="sans-serif" fill="currentColor">30</text></svg>
      </button>
    </div>

    <!-- Аудиокниги (SD/USB): управление -->
    <div class="ctrl-bar" id="lbookControls">
      <button title="Назад 30 сек" onclick="lbookCmd('rw')">
        <svg viewBox="0 0 24 24"><path d="M11.99 5V1l-5 5 5 5V7c3.31 0 6 2.69 6 6s-2.69 6-6 6-6-2.69-6-6h-2c0 4.42 3.58 8 8 8s8-3.58 8-8-3.58-8-8-8z"/><text x="12" y="15.8" text-anchor="middle" font-size="6.8" font-weight="700" font-family="sans-serif" fill="currentColor">30</text></svg>
      </button>
      <button title="Предыдущая глава" onclick="lbookCmd('prev')">
        <svg viewBox="0 0 24 24"><path d="M6 6h2v12H6zm3.5 6 8.5 6V6z"/></svg>
      </button>
      <button class="ctrl-main" title="Пауза / Пуск" onclick="lbookCmd('pause')" id="lbookPlayBtn">
        <svg viewBox="0 0 24 24"><path d="M6 19h4V5H6v14zm8-14v14h4V5h-4z"/></svg>
      </button>
      <button title="Следующая глава" onclick="lbookCmd('next')">
        <svg viewBox="0 0 24 24"><path d="M6 18l8.5-6L6 6v12zM16 6v12h2V6h-2z"/></svg>
      </button>
      <button title="Вперёд 30 сек" onclick="lbookCmd('ff')">
        <svg viewBox="0 0 24 24"><path d="M12.01 5V1l5 5-5 5V7c-3.31 0-6 2.69-6 6s2.69 6 6 6 6-2.69 6-6h2c0 4.42-3.58 8-8 8s-8-3.58-8-8 3.58-8 8-8z"/><text x="12" y="15.8" text-anchor="middle" font-size="6.8" font-weight="700" font-family="sans-serif" fill="currentColor">30</text></svg>
      </button>
    </div>

    <!-- Старое Радио: управление -->
    <div class="ctrl-bar" id="staroeControls">
      <button title="Назад 30 сек" onclick="staroeSeek(-30)">
        <svg viewBox="0 0 24 24"><path d="M11.99 5V1l-5 5 5 5V7c3.31 0 6 2.69 6 6s-2.69 6-6 6-6-2.69-6-6h-2c0 4.42 3.58 8 8 8s8-3.58 8-8-3.58-8-8-8z"/><text x="12" y="15.8" text-anchor="middle" font-size="6.8" font-weight="700" font-family="sans-serif" fill="currentColor">30</text></svg>
      </button>
      <button title="Предыдущая запись" onclick="staroeStepShelf(-1)">
        <svg viewBox="0 0 24 24"><path d="M6 6h2v12H6zm3.5 6 8.5 6V6z"/></svg>
      </button>
      <button class="ctrl-main" title="Пауза / Пуск" onclick="fetch('/api/pause',{method:'POST'}).then(fetchState)" id="staroePauseBtn">
        <svg viewBox="0 0 24 24"><path d="M6 19h4V5H6v14zm8-14v14h4V5h-4z"/></svg>
      </button>
      <button title="Следующая запись" onclick="staroeStepShelf(1)">
        <svg viewBox="0 0 24 24"><path d="M6 18l8.5-6L6 6v12zM16 6v12h2V6h-2z"/></svg>
      </button>
      <button title="Вперёд 30 сек" onclick="staroeSeek(30)">
        <svg viewBox="0 0 24 24"><path d="M12.01 5V1l5 5-5 5V7c-3.31 0-6 2.69-6 6s2.69 6 6 6 6-2.69 6-6h2c0 4.42-3.58 8-8 8s-8-3.58-8-8 3.58-8 8-8z"/><text x="12" y="15.8" text-anchor="middle" font-size="6.8" font-weight="700" font-family="sans-serif" fill="currentColor">30</text></svg>
      </button>
    </div>

    <!-- Торрент (TorrServer): управление -->
    <div class="ctrl-bar" id="torrControls">
      <button title="Предыдущий трек" onclick="torrStepTrack(-1)">
        <svg viewBox="0 0 24 24"><path d="M6 6h2v12H6zm3.5 6 8.5 6V6z"/></svg>
      </button>
      <button class="ctrl-main" title="Пауза / Пуск" onclick="fetch('/api/pause',{method:'POST'}).then(fetchState)" id="torrPauseBtn">
        <svg viewBox="0 0 24 24"><path d="M6 19h4V5H6v14zm8-14v14h4V5h-4z"/></svg>
      </button>
      <button title="Следующий трек" onclick="torrStepTrack(1)">
        <svg viewBox="0 0 24 24"><path d="M6 18l8.5-6L6 6v12zM16 6v12h2V6h-2z"/></svg>
      </button>
      <button title="Обновить список раздач" onclick="torrRefreshList()">
        <svg viewBox="0 0 24 24"><path d="M17.65 6.35A7.95 7.95 0 0 0 12 4a8 8 0 1 0 7.45 11h-2.08A6 6 0 1 1 12 6c1.66 0 3.14.69 4.22 1.78L13 11h7V4l-2.35 2.35z"/></svg>
      </button>
    </div>

    <!-- МДС (Модель для сборки): управление -->
    <div class="ctrl-bar" id="mdsControls">
      <button title="Назад 30 сек" onclick="mdsSeekDelta(-30)">
        <svg viewBox="0 0 24 24"><path d="M11.99 5V1l-5 5 5 5V7c3.31 0 6 2.69 6 6s-2.69 6-6 6-6-2.69-6-6h-2c0 4.42 3.58 8 8 8s8-3.58 8-8-3.58-8-8-8z"/><text x="12" y="15.8" text-anchor="middle" font-size="6.8" font-weight="700" font-family="sans-serif" fill="currentColor">30</text></svg>
      </button>
      <button title="Предыдущий рассказ" onclick="mdsStepTrack(-1)">
        <svg viewBox="0 0 24 24"><path d="M6 6h2v12H6zm3.5 6 8.5 6V6z"/></svg>
      </button>
      <button class="ctrl-main" title="Пауза / Пуск" onclick="fetch('/api/pause',{method:'POST'}).then(fetchState)" id="mdsPauseBtn">
        <svg viewBox="0 0 24 24"><path d="M6 19h4V5H6v14zm8-14v14h4V5h-4z"/></svg>
      </button>
      <button title="Следующий рассказ" onclick="mdsStepTrack(1)">
        <svg viewBox="0 0 24 24"><path d="M6 18l8.5-6L6 6v12zM16 6v12h2V6h-2z"/></svg>
      </button>
      <button title="Вперёд 30 сек" onclick="mdsSeekDelta(30)">
        <svg viewBox="0 0 24 24"><path d="M12.01 5V1l5 5-5 5V7c-3.31 0-6 2.69-6 6s2.69 6 6 6 6-2.69 6-6h2c0 4.42-3.58 8-8 8s-8-3.58-8-8 3.58-8 8-8z"/><text x="12" y="15.8" text-anchor="middle" font-size="6.8" font-weight="700" font-family="sans-serif" fill="currentColor">30</text></svg>
      </button>
    </div>

    <!-- Громкость сверху + кнопки EQ, Избранное, Усилитель, Сон под ней -->
    <div class="vol-wrap" id="volWrap">
      <div class="vol-box">
        <div class="vol-slider-row">
          <span class="vol-label">Громк: <b id="volVal">48</b>%</span>
          <input type="range" id="volSlider" min="0" max="21" value="10" oninput="onVolInput(this.value)" onchange="setVol(this.value)">
        </div>
        <div class="vol-actions">
          <button id="eqToggleBtn" title="Эквалайзер" onclick="toggleEqDropdown(event)">
            <svg viewBox="0 0 24 24"><path d="M3 17v2h6v-2H3zM3 5v2h10V5H3zm10 16v-2h8v-2h-8v-2h-2v6h2zM7 9v2H3v2h4v2h2V9H7zm14 4v-2H11v2h10zm-6-4h2V7h4V5h-4V3h-2v6z"/></svg>
          </button>
          <button class="fav" id="curFavBtn" title="В избранное / убрать" onclick="toggleCurrentFav()">
            <svg viewBox="0 0 24 24"><path d="M22 9.24l-7.19-.62L12 2 9.19 8.63 2 9.24l5.46 4.73L5.82 21 12 17.27 18.18 21l-1.63-7.03L22 9.24zM12 15.4l-3.76 2.27 1-4.28-3.32-2.88 4.38-.38L12 6.1l1.71 4.04 4.38.38-3.32 2.88 1 4.28L12 15.4z"/></svg>
          </button>
          <button class="sec-btn" id="ampBtn" style="display:none;" title="Питание внешнего усилителя" onclick="toggleAmp()">
            <svg viewBox="0 0 24 24"><path d="M7 2v11h3v9l7-12h-4l4-8z"/></svg>
          </button>
          <button id="pwrBtn" title="Ждущий режим (Сон / Вкл)" onclick="toggleStandby()">
            <svg viewBox="0 0 24 24"><path d="M13 3h-2v10h2V3zm4.83 2.17-1.42 1.42A6.92 6.92 0 0 1 19 12c0 3.87-3.13 7-7 7s-7-3.13-7-7c0-2.16.98-4.09 2.58-5.41L6.17 5.17A8.932 8.932 0 0 0 3 12a9 9 0 0 0 18 0c0-2.74-1.23-5.18-3.17-6.83z"/></svg>
          </button>
        </div>
      </div>

      <!-- Выпадающее окно эквалайзера -->
      <div class="eq-dropdown" id="eqDropdown" onclick="event.stopPropagation()">
        <div class="eq-drop-head">
          <span>Эквалайзер</span>
          <button class="eq-drop-close" onclick="closeEqDropdown()">✕</button>
        </div>
        <div class="eq-control">
          <label class="eq-label" for="dropEqBass"><span>НЧ (бас)</span><b id="dropEqBassVal">0&nbsp;дБ</b></label>
          <input type="range" id="dropEqBass" min="-12" max="12" step="1" value="0" oninput="syncEqFrom(this.value,'bass')" onchange="saveEq()">
          <div class="eq-scale"><span>-12</span><span>0</span><span>+12</span></div>
        </div>
        <div class="eq-control">
          <label class="eq-label" for="dropEqTreble"><span>ВЧ (высокие)</span><b id="dropEqTrebleVal">0&nbsp;дБ</b></label>
          <input type="range" id="dropEqTreble" min="-12" max="12" step="1" value="0" oninput="syncEqFrom(this.value,'treble')" onchange="saveEq()">
          <div class="eq-scale"><span>-12</span><span>0</span><span>+12</span></div>
        </div>
        <div class="eq-control eq-loudness">
          <label class="eq-label" for="dropEqLoud"><span>Тонкомпенсация</span><b id="dropEqLoudVal">0 / 10</b></label>
          <input type="range" id="dropEqLoud" min="0" max="10" step="1" value="0" oninput="syncEqFrom(this.value,'loud')" onchange="saveEq()">
          <div class="eq-scale"><span>0 (выкл)</span><span>5</span><span>10 (макс)</span></div>
        </div>
        <div class="eq-control">
          <label class="eq-label" for="dropEqBal"><span>Баланс (L / R)</span><b id="dropEqBalVal">Центр</b></label>
          <input type="range" id="dropEqBal" min="-10" max="10" step="1" value="0" oninput="syncEqFrom(this.value,'bal')" onchange="saveEq()">
          <div class="eq-scale"><span>L</span><span>0</span><span>R</span></div>
        </div>
        <div class="setting-row" style="padding:4px 0 8px; border-bottom:none;">
          <span style="font-size:0.86rem;">Автовыравнивание громкости</span>
          <label class="switch"><input id="dropEqNorm" type="checkbox" onchange="saveEq()"><span class="switch-track"></span></label>
        </div>
        <button class="sec-btn" style="width:100%;" onclick="resetEq()">Сбросить эквалайзер</button>
      </div>
    </div>
  </div>

  <!-- ИНТЕРНЕТ-ТВ (IPTV H.264) -->
  <div id="tvCard" class="card" style="display:none; background:linear-gradient(180deg,#0f1b2e 0%,#0b1322 100%); border-color:#264a78;">
    <div style="display:flex; justify-content:space-between; align-items:center; gap:8px; flex-wrap:wrap; margin-bottom:10px;">
      <h2 style="margin:0; color:#7dd3fc;">📺 Интернет-ТВ (IPTV H.264)</h2>
      <div style="display:flex; gap:6px; flex-wrap:wrap;">
        <button class="del" id="tvStopBtn" style="display:none;" onclick="tvStop()">⏹ Выйти из ТВ</button>
        <input type="file" id="tvImportFile" accept=".m3u,.m3u8,.txt,.json" style="display:none;" onchange="tvImportPlaylist(this)">
        <button class="sec-btn" onclick="document.getElementById('tvImportFile').click()" title="Импорт каналов (.m3u / .m3u8 / .json / .txt)">📂 Импорт</button>
        <button class="sec-btn" onclick="tvExportM3u()" title="Экспорт каналов в .m3u">⬇ Экспорт .m3u</button>
        <button class="sec-btn" onclick="tvResetDefaults()" title="Вернуть 22 заводских канала РФ">↩ Заводские</button>
      </div>
    </div>
    <div id="tvStatusLine" class="card-desc" style="margin-bottom:8px;">Прямой приём HLS (MPEG-TS + H.264 + I²S AAC) прямо на ESP32-S3 без серверов.</div>
    <div style="background:rgba(251,191,36,0.09); border:1px solid rgba(251,191,36,0.32); border-radius:9px; padding:8px 10px; margin-bottom:10px; font-size:0.78rem; color:#fde68a; line-height:1.4;">
      ⚡ <b>Нагрузка на CPU:</b> в режиме ТВ оба ядра ESP32-S3 заняты декодированием видео H.264 (~100%), поэтому веб-интерфейс может отвечать с задержкой. Для мгновенного переключения каналов, громкости и выхода используйте <b>энкодер, кнопки, тачскрин или ИК-пульт</b> (OK — список каналов, долгое OK — выход).
    </div>
    <div id="tvChannelsBox" style="max-height:360px; overflow-y:auto; margin-bottom:12px;"></div>
    <details style="border-top:1px solid #22385c; padding-top:8px;">
      <summary style="cursor:pointer; color:#7dd3fc; font-weight:600; font-size:0.86rem;">➕ Добавить свой канал (.m3u8)</summary>
      <div style="background:rgba(56,189,248,0.08); border:1px solid rgba(56,189,248,0.28); border-radius:9px; padding:8px 10px; margin-top:8px; font-size:0.77rem; color:#bae6fd; line-height:1.42;">
        💡 <b>Требования к своему потоку:</b> HLS <code>.m3u8</code> (MPEG-TS), видео <b>H.264 (AVC1)</b>, звук <b>AAC / MP3</b>.<br>
        • Оптимально: разрешение до <b>480×270</b> (или мастер-плейлист <code>variant.m3u8</code> — плеер сам выберет младший профиль) и битрейт до <b>~500 кбит/с</b> (сегмент ≤ 520 КБ).<br>
        • Потоки <b>720p/1080p</b>, кодек <b>H.265/HEVC</b> и высокий битрейт ESP32-S3 не потянет (будет 1–2 FPS или пропуск сегментов). Потоки меньшего разрешения (например, 240p/180p) пойдут ещё плавнее.
      </div>
      <div style="display:flex; flex-direction:column; gap:8px; margin-top:8px;">
        <input type="text" id="tvAddName" placeholder="Название канала">
        <input type="text" id="tvAddUrl" placeholder="https://.../playlist.m3u8">
        <button class="ok" onclick="tvAddChannel()">Добавить канал</button>
      </div>
    </details>
  </div>

  <!-- ВИДЕО С ФЛЕШКИ (microSD / USB .ts) -->
  <div id="videoCard" class="card" style="display:none; background:linear-gradient(180deg,#1c1910 0%,#12100a 100%); border-color:#6b5b1e;">
    <div style="display:flex; justify-content:space-between; align-items:center; gap:8px; flex-wrap:wrap; margin-bottom:10px;">
      <h2 style="margin:0; color:#fde047;">🎬 Видео с microSD / USB (.ts)</h2>
      <div style="display:flex; gap:6px;">
        <button class="del" id="videoStopBtn" style="display:none;" onclick="tvStop()">⏹ Выйти из Видео</button>
        <button class="sec-btn" onclick="loadTvVideos(true)">↻ Сканировать</button>
      </div>
    </div>
    <div id="videoStatusLine" class="card-desc" style="margin-bottom:8px;">Локальное воспроизведение видео MPEG-TS (.ts, H.264 Baseline + AAC) с microSD или USB-флешки.</div>
    <div style="background:rgba(251,191,36,0.09); border:1px solid rgba(251,191,36,0.32); border-radius:9px; padding:8px 10px; margin-bottom:10px; font-size:0.78rem; color:#fde68a; line-height:1.4;">
      💡 <b>Формат:</b> MPEG-TS (<code>.ts</code>), H.264 Baseline <b>320×180 (12 fps)</b> или <b>256×144 (15 fps)</b>, звук AAC 44.1 кГц. ПК-конвертер находится в папке <code>tools/video_conv/</code> (<code>run.bat</code>). Управление: энкодер — громкость, Вверх/Вниз — пред/след файл, OK — список, долгое OK — выход.
    </div>
    <div id="tvVideosBox" style="max-height:380px; overflow-y:auto;"><div class="card-desc">Нажмите «Сканировать» для поиска .ts файлов</div></div>
  </div>

  <!-- РАЗДЕЛ НАСТРОЕК -->
  <div id="settingsPanel" style="display:none;">
    <div class="card">
      <h2>Настройки устройства</h2>
      <p class="card-desc">Все параметры, распиновка GPIO и обновление прошивки собраны здесь.</p>
      <div class="setting-range" style="margin-top:10px;">
        <div class="setting-range-head"><span>☀ Яркость экрана</span><b id="brightPctVal">100%</b></div>
        <input id="brightPct" type="range" min="10" max="100" step="5" value="100" oninput="document.getElementById('brightPctVal').textContent=this.value+'%'" onchange="saveDeviceSettings()">
      </div>
    </div>

    <!-- 1.5. БУДИЛЬНИК (2 СЛОТА) -->
    <div class="card" id="alarmCard">
      <details ontoggle="if(this.open) loadAlarms()">
        <summary><span>⏰ Будильник</span><span class="st-url" id="nextAlarmBadge">▼</span></summary>
        <div id="alarmSlotsBox" style="margin-top:10px; display:flex; flex-direction:column; gap:12px;">
          <p class="card-desc">Загрузка настроек будильника...</p>
        </div>
      </details>
    </div>

    <!-- 1.6. ПОГОДА И ВРЕМЯ -->
    <div class="card" id="weatherTimeCard">
      <details>
        <summary><span>🌤 Погода и время</span><span class="st-url" id="weatherSummaryBadge">▼</span></summary>
        <div style="margin-top:10px; display:flex; flex-direction:column; gap:8px;">
          <div id="weatherLiveInfo" class="hint" style="background:#0c1729; border:1px solid #22385c; border-radius:8px; padding:7px 10px; color:#bae6fd; font-size:0.84rem;">Погода: загрузка...</div>
          <div class="setting-row"><span>Источник погоды</span>
            <select id="weatherProv" class="source-screensaver-select" onchange="onWeatherProvChange()">
              <option value="0">Open-Meteo (HTTP, без ключа)</option>
              <option value="1">Народный мониторинг (narodmon.ru)</option>
              <option value="2">OpenWeatherMap (HTTP, API-ключ)</option>
              <option value="3">MQTT датчик (Home Assistant)</option>
            </select>
          </div>
          <div class="row" style="gap:6px;">
            <input type="text" id="cityInput" placeholder="Город (например: Воронеж)" onkeydown="if(event.key==='Enter')searchWeatherCity()">
            <button class="sec-btn" style="flex:0 0 auto; padding:6px 10px;" onclick="searchWeatherCity()" title="Найти город и точные координаты">🔍 Найти</button>
          </div>
          <div id="citySearchResults" style="display:none; background:#0c1729; border:1px solid #2a4570; border-radius:8px; padding:4px; max-height:170px; overflow-y:auto;"></div>
          <div class="row" style="gap:6px;">
            <input type="text" id="weatherLatIn" placeholder="Широта (lat)" style="flex:1;">
            <input type="text" id="weatherLonIn" placeholder="Долгота (lon)" style="flex:1;">
            <button class="sec-btn" style="flex:0 0 auto; padding:6px 9px;" onclick="detectBrowserCoords()" title="Определить мои координаты">📍</button>
          </div>
          <div id="weatherNarodRow" class="row" style="display:none; gap:6px;">
            <input type="text" id="weatherSensorIn" placeholder="ID датчика Narodmon (напр. 32068)" style="flex:1;">
          </div>
          <div id="weatherKeyRow" class="row" style="display:none; gap:6px;">
            <input type="password" id="weatherKeyIn" placeholder="API-ключ (Narodmon / OpenWeatherMap)" style="flex:1;">
          </div>
          <div id="weatherMqttRow" class="row" style="display:none; gap:6px;">
            <input type="text" id="weatherMqttIn" placeholder="MQTT топик температуры (напр. home/outdoor/temp)" style="flex:1;">
          </div>
          <button class="ok" onclick="saveWeatherPro()">💾 Сохранить погоду и обновить</button>
          <div class="setting-group">
            <div class="setting-row"><span>Часовой пояс</span>
              <select id="tzPreset" class="source-screensaver-select" onchange="onTzPresetChange()">
                <option value="MSK-3">UTC+3 (Москва / Минск)</option>
                <option value="EET-2EEST,M3.5.0/3,M10.5.0/4">UTC+2/+3 (Киев / Рига)</option>
                <option value="KALT-2">UTC+2 (Калининград)</option>
                <option value="SAMT-4">UTC+4 (Самара / Баку / Тбилиси)</option>
                <option value="YEKT-5">UTC+5 (Екатеринбург / Ташкент)</option>
                <option value="OMST-6">UTC+6 (Омск / Алматы / Астана)</option>
                <option value="KRAT-7">UTC+7 (Красноярск / Новосибирск)</option>
                <option value="IRKT-8">UTC+8 (Иркутск)</option>
                <option value="YAKT-9">UTC+9 (Якутск)</option>
                <option value="VLAT-10">UTC+10 (Владивосток)</option>
                <option value="MAGT-11">UTC+11 (Магадан)</option>
                <option value="PETT-12">UTC+12 (Камчатка)</option>
                <option value="CET-1CEST,M3.5.0,M10.5.0/3">UTC+1/+2 (Берлин / Варшава)</option>
                <option value="UTC0">UTC+0 (Лондон / UTC)</option>
                <option value="__custom__">Свой POSIX TZ...</option>
              </select>
            </div>
            <div class="row" id="tzCustomRow" style="display:none; margin-top:6px;">
              <input id="tzInfo" placeholder="POSIX TZ, напр. MSK-3 или YEKT-5">
              <button class="play" onclick="saveDeviceSettings()">Применить</button>
            </div>
          </div>
        </div>
      </details>
    </div>

    <!-- 1.65. ОБУЧЕНИЕ ИК-ПУЛЬТА -->
    <div class="card" id="irLearnCard">
      <details ontoggle="if(this.open) loadIrLearn(); else stopIrLearnPoll();">
        <summary><span>📡 ИК-пульт (обучение и коды)</span><span class="st-url" id="irLearnBadge">▼</span></summary>
        <div style="margin-top:10px; display:flex; flex-direction:column; gap:8px;">
          <div class="hint" id="irLearnHint">Нажмите «🎯 Обучить» напротив нужного действия, затем нажмите кнопку на пульте (15 с). Удобно для Headless / без экрана.</div>
          <div id="irLastSeen" class="hint" style="background:#0c1729;border:1px solid #1e3354;border-radius:7px;padding:5px 8px;font-family:monospace;color:#7dd3fc;">Последний сигнал: —</div>
          <div id="irLearnBanner" style="display:none; padding:8px 10px; border-radius:8px; background:#231b05; border:1px solid #eab308; color:#fde047; font-size:12px; align-items:center; justify-content:space-between; gap:8px;">
            <span id="irLearnBannerText">🎯 Нажмите кнопку на пульте...</span>
            <button class="sec-btn" style="padding:4px 10px; min-height:28px;" onclick="cancelIrLearn()">Отмена</button>
          </div>
          <div id="irLearnList" style="display:flex; flex-direction:column; gap:4px; max-height:320px; overflow-y:auto;"></div>
          <div class="row" style="margin-top:4px;">
            <button class="sec-btn" style="flex:1;" onclick="loadIrLearn()">🔄 Обновить</button>
            <button class="del" style="flex:1;" onclick="clearIrKey(-1)">🗑 Сбросить все кнопки</button>
          </div>
        </div>
      </details>
    </div>

    <!-- 1.7. УМНЫЙ ДОМ — MQTT + HOME ASSISTANT -->
    <div class="card" id="mqttCard">
      <details ontoggle="if(this.open) loadMqttForm()">
        <summary><span>🏠 Умный дом (MQTT)</span><span class="st-url" id="mqttStatusBadge">▼</span></summary>
        <div style="margin-top:10px; display:flex; flex-direction:column; gap:9px;">
          <div class="setting-group" style="margin-top:0;">
            <div class="setting-row"><span>Включить MQTT</span><label class="switch"><input id="mqttEnabled" type="checkbox"><span class="switch-track"></span></label></div>
            <div class="setting-row"><span>Home Assistant Auto-Discovery</span><label class="switch"><input id="mqttHaDisc" type="checkbox" checked><span class="switch-track"></span></label></div>
          </div>
          <div class="row">
            <input type="text" id="mqttHost" placeholder="IP / хост брокера (напр. 192.168.1.50)" style="flex:2;">
            <input type="text" id="mqttPort" placeholder="1883" value="1883" style="flex:0.7;">
          </div>
          <div class="row">
            <input type="text" id="mqttUser" placeholder="Логин (если есть)">
            <input type="password" id="mqttPass" placeholder="Пароль (если есть)">
          </div>
          <input type="text" id="mqttTopic" placeholder="Базовый топик (напр. winegret)" value="winegret">
          <div class="row">
            <button class="ok" style="flex:1;" onclick="saveMqttForm()">💾 Сохранить и подключиться</button>
          </div>
          <div id="mqttFormMsg" class="card-desc">Топики: &lt;base&gt;/state (JSON), &lt;base&gt;/availability, команды &lt;base&gt;/cmd/(power|volume|brightness|mode|station|play_pause|next|prev|amp).</div>
        </div>
      </details>
    </div>

    <!-- 1.8. DLNA (КЛИЕНТ DMS + РЕНДЕРЕР DMR) -->
    <div class="card" id="dlnaCard">
      <details ontoggle="if(this.open) loadDlnaCfg()">
        <summary><span>📡 DLNA (Медиасерверы и приём с телефона)</span><span class="st-url" id="dlnaStatusBadge">▼</span></summary>
        <div style="margin-top:10px; display:flex; flex-direction:column; gap:9px;">
          <div class="setting-group" style="margin-top:0;">
            <div class="setting-row"><span>DLNA-рендерер (приём с телефона / BubbleUPnP)</span><label class="switch"><input id="dlnaDmrEn" type="checkbox" onchange="saveDlnaCfg()"><span class="switch-track"></span></label></div>
          </div>
          <div class="row">
            <button class="ok" style="flex:1;" onclick="dlnaDiscover()">🔍 Найти DLNA-серверы в сети</button>
          </div>
          <div id="dlnaMsg" class="card-desc">Поиск роутеров (Keenetic/MiniDLNA), NAS и ПК по SSDP без TLS.</div>
          <div id="dlnaServersBox" style="display:none;"></div>
          <div id="dlnaEntriesBox" class="scroll-list" style="display:none; max-height:260px;"></div>
        </div>
      </details>
    </div>


    <!-- Эквалайзер доступен через кнопку EQ под регулятором громкости -->

    <!-- 2. ИСТОЧНИКИ -->
    <div class="card" id="sourcesCard">
      <details>
        <summary><span>Источники (вкл / выкл)</span><span class="st-url">▼</span></summary>
        <div class="setting-list" style="margin-top:10px;">
          <div class="setting-row"><span>Радио</span><label class="switch"><input id="srcRadio" type="checkbox" onchange="saveDeviceSettings()"><span class="switch-track"></span></label></div>
          <div class="setting-row"><span>Яндекс Музыка</span><label class="switch"><input id="srcYandex" type="checkbox" onchange="saveDeviceSettings()"><span class="switch-track"></span></label></div>
          <div class="setting-row"><span>Облако Mail.ru</span><label class="switch"><input id="srcMailru" type="checkbox" onchange="saveDeviceSettings()"><span class="switch-track"></span></label></div>
          <div class="setting-row"><span>Музыка (SD / USB)</span><label class="switch"><input id="srcSd" type="checkbox" onchange="saveDeviceSettings()"><span class="switch-track"></span></label></div>
          <div class="setting-row"><span>Подкасты</span><label class="switch"><input id="srcUsb" type="checkbox" onchange="saveDeviceSettings()"><span class="switch-track"></span></label></div>
          <div class="setting-row"><span>Книга в ухе</span><label class="switch"><input id="srcBook" type="checkbox" onchange="saveDeviceSettings()"><span class="switch-track"></span></label></div>
          <div class="setting-row"><span>Аудиокниги (SD/USB)</span><label class="switch"><input id="srcLbook" type="checkbox" onchange="saveDeviceSettings()"><span class="switch-track"></span></label></div>
          <div class="setting-row"><span>Старое Радио</span><label class="switch"><input id="srcStaroe" type="checkbox" onchange="saveDeviceSettings()"><span class="switch-track"></span></label></div>
          <div class="setting-row"><span>Торрент (TorrServer)</span><label class="switch"><input id="srcTorrent" type="checkbox" onchange="saveDeviceSettings()"><span class="switch-track"></span></label></div>
          <div class="setting-row"><span>МДС (Модель для сборки)</span><label class="switch"><input id="srcMds" type="checkbox" onchange="saveDeviceSettings()"><span class="switch-track"></span></label></div>
        </div>
      </details>
    </div>

    <!-- 3. СКИНЫ ИСТОЧНИКОВ -->
    <div class="card" id="skinsCard">
      <details>
        <summary><span>Скины источников и меню</span><span class="st-url">▼</span></summary>
        <div class="setting-list" style="margin-top:10px;">
          <div class="setting-row"><span>Радио</span><select id="skinRadio" class="source-screensaver-select" onchange="saveDeviceSettings()"><option value="0">Skin 0 — классика</option><option value="1">Skin 1 — спектр</option><option value="11">Winamp 2 — VU</option><option value="12">Winamp 3 — VU</option><option value="20">Кассета</option><option value="21">Ретро-радио (зелёный)</option><option value="22">Ретро-радио (янтарный)</option><option value="23">Балтика-52 (6Е5С)</option><option value="24">ВЭФ / Спидола</option><option value="25">Звезда-54 (6Е5С)</option><option value="27">🟩 Матрица</option><option value="255">Как в JRadio</option></select></div>
          <div class="setting-row"><span>Яндекс Музыка</span><select id="skinYandex" class="source-screensaver-select" onchange="saveDeviceSettings()"><option value="0">Skin 0 — классика</option><option value="1">Skin 1 — спектр</option><option value="11">Winamp 2 — VU</option><option value="12">Winamp 3 — VU</option><option value="20">Кассета</option><option value="23">Балтика-52 (6Е5С)</option><option value="24">ВЭФ / Спидола</option><option value="25">Звезда-54 (6Е5С)</option><option value="27">🟩 Матрица</option><option value="255">Как в JRadio</option></select></div>
          <div class="setting-row"><span>Облако Mail.ru</span><select id="skinMailru" class="source-screensaver-select" onchange="saveDeviceSettings()"><option value="0">Skin 0 — классика</option><option value="1">Skin 1 — спектр</option><option value="11">Winamp 2 — VU</option><option value="12">Winamp 3 — VU</option><option value="20">Кассета</option><option value="23">Балтика-52 (6Е5С)</option><option value="24">ВЭФ / Спидола</option><option value="25">Звезда-54 (6Е5С)</option><option value="27">🟩 Матрица</option><option value="255">Как в JRadio</option></select></div>
          <div class="setting-row"><span>Музыка (SD / USB)</span><select id="skinSd" class="source-screensaver-select" onchange="saveDeviceSettings()"><option value="0">Skin 0 — классика</option><option value="1">Skin 1 — спектр</option><option value="11">Winamp 2 — VU</option><option value="12">Winamp 3 — VU</option><option value="20">Кассета</option><option value="23">Балтика-52 (6Е5С)</option><option value="24">ВЭФ / Спидола</option><option value="25">Звезда-54 (6Е5С)</option><option value="27">🟩 Матрица</option><option value="255">Winamp original</option></select></div>
          <div class="setting-row"><span>Подкасты</span><select id="skinUsb" class="source-screensaver-select" onchange="saveDeviceSettings()"><option value="30">On-Air Studio</option><option value="31">Broadcast Console</option><option value="32">Minimal Dark</option><option value="23">Балтика-52 (6Е5С)</option><option value="24">ВЭФ / Спидола</option><option value="25">Звезда-54 (6Е5С)</option><option value="27">🟩 Матрица</option><option value="255">Книжный скин</option></select></div>
          <div class="setting-row"><span>Книга в ухе</span><select id="skinBook" class="source-screensaver-select" onchange="saveDeviceSettings()"><option value="0">Книжный скин</option><option value="30">On-Air Studio</option><option value="31">Broadcast Console</option><option value="32">Minimal Dark</option><option value="23">Балтика-52 (6Е5С)</option><option value="24">ВЭФ / Спидола</option><option value="25">Звезда-54 (6Е5С)</option><option value="27">🟩 Матрица</option></select></div>
          <div class="setting-row"><span>Аудиокниги (SD/USB)</span><select id="skinLbook" class="source-screensaver-select" onchange="saveDeviceSettings()"><option value="0">Книжный скин</option><option value="30">On-Air Studio</option><option value="31">Broadcast Console</option><option value="32">Minimal Dark</option><option value="23">Балтика-52 (6Е5С)</option><option value="24">ВЭФ / Спидола</option><option value="25">Звезда-54 (6Е5С)</option><option value="27">🟩 Матрица</option></select></div>
          <div class="setting-row"><span>Старое Радио</span><select id="skinStaroe" class="source-screensaver-select" onchange="saveDeviceSettings()"><option value="23">Балтика-52 (6Е5С)</option><option value="24">ВЭФ / Спидола</option><option value="25">Звезда-54 (6Е5С)</option><option value="27">🟩 Матрица</option><option value="0">Skin 0 — классика</option><option value="1">Skin 1 — спектр</option><option value="11">Winamp 2 — VU</option><option value="12">Winamp 3 — VU</option><option value="20">Кассета</option></select></div>
          <div class="setting-row"><span>Торрент (TorrServer)</span><select id="skinTorrent" class="source-screensaver-select" onchange="saveDeviceSettings()"><option value="0">Skin 0 — классика</option><option value="1">Skin 1 — спектр</option><option value="11">Winamp 2 — VU</option><option value="12">Winamp 3 — VU</option><option value="20">Кассета</option><option value="23">Балтика-52 (6Е5С)</option><option value="24">ВЭФ / Спидола</option><option value="25">Звезда-54 (6Е5С)</option><option value="27">🟩 Матрица</option></select></div>
          <div class="setting-row"><span>МДС (Модель для сборки)</span><select id="skinMds" class="source-screensaver-select" onchange="saveDeviceSettings()"><option value="26">🌌 МДС Кибер-Орбита</option><option value="0">Skin 0 — классика</option><option value="1">Skin 1 — спектр</option><option value="11">Winamp 2 — VU</option><option value="12">Winamp 3 — VU</option><option value="20">Кассета</option><option value="23">Балтика-52 (6Е5С)</option><option value="24">ВЭФ / Спидола</option><option value="25">Звезда-54 (6Е5С)</option><option value="27">🟩 Матрица</option></select></div>
          <div class="setting-row"><span>Меню выбора источника</span><select id="menuStyle" class="source-screensaver-select" onchange="saveDeviceSettings()"><option value="0">Классический (старый)</option><option value="1">Hi-Fi Карусель</option><option value="2">Glass Neon 3×3</option><option value="3">Banner + Dock</option></select></div>
        </div>
        <div style="margin-top:12px; padding-top:10px; border-top:1px solid #22385c;">
          <div style="font-weight:600; color:#7dd3fc; font-size:0.88rem; margin-bottom:6px;">🎨 Свои скины (.wskin из редактора)</div>
          <div class="row" style="gap:6px; margin-bottom:6px;">
            <select id="wskinSlot" style="width:auto; flex:0 0 115px;">
              <option value="0">Слот #1</option><option value="1">Слот #2</option><option value="2">Слот #3</option><option value="3">Слот #4</option><option value="4">Слот #5</option>
            </select>
            <input type="file" id="wskinFile" accept=".wskin,.json" style="flex:1; min-width:0;">
            <button class="ok" style="white-space:nowrap;" onclick="uploadWskinFile()">⬆ Загрузить</button>
          </div>
          <div id="customSkinsList" class="card-desc"></div>
        </div>
      </details>
    </div>

    <!-- 4. СКРИНСЕЙВЕР И ЗАТЕМНЕНИЕ -->
    <div class="card" id="screenSaverCard">
      <details>
        <summary><span>Скринсейвер, затемнение и автоотключение</span><span class="st-url">▼</span></summary>
        <div style="margin-top:10px;">
          <div class="setting-group" id="saverSettingsGroup">
            <div class="setting-row"><span>Скринсейвер</span><label class="switch"><input id="saverEnabled" type="checkbox" onchange="updateDimControls(); saveDeviceSettings()"><span class="switch-track"></span></label></div>
            <div class="setting-row"><span>Заставка (для всех)</span><select id="ssGlobal" class="source-screensaver-select" onchange="saveDeviceSettings()"><option value="11">Обложка + VU</option><option value="15">Часы + обложка (плавающие)</option><option value="1">Неоновый спектр</option><option value="4">Outrun — машина и пальмы</option><option value="3">Двойные VFD-индикаторы</option></select></div>
            <div class="setting-row"><span>Таймер заставки</span><select id="saverSeconds" class="source-screensaver-select" onchange="saveDeviceSettings()"><option value="10">10 секунд</option><option value="30">30 секунд</option><option value="60">1 минута</option><option value="300">5 минут</option></select></div>
          </div>

          <div class="setting-group" id="dimSettingsGroup">
            <div class="setting-row"><span>Затемнение экрана</span><label class="switch"><input id="dimEnabled" type="checkbox" onchange="updateDimControls(); saveDeviceSettings()"><span class="switch-track"></span></label></div>
            <div class="setting-row"><span>Таймер затемнения</span><select id="dimSeconds" class="source-screensaver-select" onchange="saveDeviceSettings()"><option value="30">30 секунд</option><option value="60">1 минута</option><option value="120">2 минуты</option><option value="180">3 минуты</option><option value="240">4 минуты</option><option value="300">5 минут</option><option value="360">6 минут</option><option value="420">7 минут</option><option value="480">8 минут</option><option value="540">9 минут</option><option value="600">10 минут</option></select></div>
          </div>

          <div class="setting-group">
            <div class="setting-row"><span>Автоотключение</span><label class="switch"><input id="autoEnabled" type="checkbox" onchange="saveDeviceSettings()"><span class="switch-track"></span></label></div>
            <div class="setting-range">
              <div class="setting-range-head"><span>Время до отключения</span><b id="autoMinutesVal">30 мин</b></div>
              <input id="autoMinutes" type="range" min="10" max="180" step="10" oninput="document.getElementById('autoMinutesVal').textContent=this.value+' мин'" onchange="saveDeviceSettings()">
            </div>
          </div>
        </div>
      </details>
    </div>

    <!-- 3.5. ВОСПРОИЗВЕДЕНИЕ ПАПОК И ПРЕДБУФЕРИЗАЦИЯ РАДИО -->
    <div class="card">
      <h2>Воспроизведение и буфер</h2>
      <div class="setting-list">
        <div class="setting-row"><span>Предбуферизация радио</span><select id="prebufPct" class="source-screensaver-select" onchange="saveDeviceSettings()"><option value="0">Быстро (стандарт)</option><option value="30">30% буфера (~1 с)</option><option value="50">50% буфера (~2 с)</option><option value="70">70% буфера (макс. запас)</option></select></div>
        <div class="setting-row"><span>Автопереход к следующей папке</span><label class="switch"><input id="advFolder" type="checkbox" onchange="saveDeviceSettings()"><span class="switch-track"></span></label></div>
        <p class="card-desc" style="margin:8px 12px 4px;">Предбуферизация копит запас потока перед стартом радио (спасает от затыков при нестабильном Wi-Fi). Автопереход включает следующую папку SD/USB по окончании текущей.</p>
      </div>
    </div>

    <!-- 5. АККАУНТЫ И ОБЛАКО (ЯНДЕКС / MAIL.RU) -->
    <div class="card" id="accountsCard">
      <details>
        <summary><span>Аккаунты и облако (Яндекс / Mail.ru)</span><span class="st-url">▼</span></summary>
        <div style="margin-top:12px;">
          <div id="ymTokenCard" style="margin-bottom:14px; padding-bottom:12px; border-bottom:1px solid #22385c;">
            <div style="display:flex; justify-content:space-between; align-items:center; gap:8px; margin-bottom:8px;">
              <span style="color:var(--ym); font-weight:600; font-size:0.92rem;">Яндекс Музыка — OAuth токен</span>
              <span class="ym-badge" id="ymAccBadge">—</span>
            </div>
            <div class="row">
              <input type="password" id="ymTokenInput" placeholder="Вставьте токен (y0_...) или всю ссылку">
              <button class="ym-btn" onclick="saveYmToken()">Сохранить</button>
              <button class="del" onclick="clearYmToken()" title="Удалить токен">✕</button>
            </div>
            <div style="margin-top:8px; display:flex; align-items:center; gap:8px; flex-wrap:wrap;">
              <a href="https://oauth.yandex.ru/authorize?response_type=token&client_id=23cabbbdc6cd418abb4b39c32c41195d" target="_blank" rel="noopener" style="display:inline-flex; align-items:center; gap:6px; padding:7px 12px; border-radius:8px; background:#2b2310; border:1px solid #f59e0b; color:#fde68a; text-decoration:none; font-size:0.82rem; font-weight:600;">🔑 Получить токен на oauth.yandex.ru</a>
              <span class="card-desc" style="margin:0;">Войдите, скопируйте всю адресную строку после редиректа и вставьте выше.</span>
            </div>
            <div id="ymStatusMsg" class="card-desc" style="margin-top:6px;">Хранится локально в LittleFS на ESP32</div>
          </div>

          <div id="mrLinkCard">
            <div style="display:flex; justify-content:space-between; align-items:center; gap:8px; margin-bottom:8px;">
              <span style="color:#60a5fa; font-weight:600; font-size:0.92rem;">Облако Mail.ru — Публичная папка</span>
              <span class="mr-badge" id="mrStatusBadge">—</span>
            </div>
            <div class="row">
              <input type="text" id="mrLinkInput" placeholder="https://cloud.mail.ru/public/XXXX/YYYY">
              <button class="mr-btn" onclick="saveMrLink()">Сохранить</button>
            </div>
            <div id="mrStatusMsg" class="card-desc" style="margin-top:6px;">Файловый менеджер: открывайте папки и выбирайте, из какой играть</div>
          </div>
        </div>
      </details>
    </div>

    <!-- 9. НАСТРОЙКИ WI-FI -->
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

    <!-- ОБНОВЛЕНИЕ ПРОШИВКИ ПО WI-FI (OTA) -->
    <div class="card">
      <h2>Мониторинг системы (ESP32-S3)</h2>
      <div class="setting-list">
        <div class="setting-row"><span>Температура чипа</span><b id="sysChipTemp">-- °C</b></div>
        <div class="setting-row"><span>Загрузка CPU (Аудио / UI)</span><b id="sysCpuLoad">--% / --%</b></div>
        <div class="setting-row"><span>Свободно DRAM</span><b id="sysDram">-- КБ</b></div>
        <div class="setting-row"><span>Свободно PSRAM</span><b id="sysPsram">-- КБ</b></div>
        <div class="setting-row"><span>Время работы (Uptime)</span><b id="sysUptime">--</b></div>
        <div class="setting-row"><span>Сигнал Wi-Fi (RSSI)</span><b id="sysRssi">-- dBm</b></div>
        <div class="setting-row"><span>Аудио-буфер</span><b id="sysAudioBuf">--</b></div>
      </div>
    </div>

    <!-- 1. РАСПИНОВКА И ДИСПЛЕЙ (GPIO) -->
    <div class="card" id="pinsCard">
      <details id="pinsDetails" ontoggle="if(this.open&&!pinsLoaded)loadPinsForm()">
        <summary style="cursor:pointer; display:flex; align-items:center; justify-content:space-between; gap:8px; width:100%; min-height:46px; padding:10px 14px; border-radius:10px; background:linear-gradient(180deg, #1b3a5c 0%, #132842 100%); border:1px solid #38bdf8; color:#e0f2fe; font-weight:700; font-size:0.92rem; list-style:none;">
          <span>🔌 Пины и дисплей (GPIO)</span>
          <span style="display:flex; align-items:center; gap:6px;"><span class="mr-badge" id="pinsModeBadge">По умолчанию</span><span>▾</span></span>
        </summary>
        <div style="margin-top:10px;">
          <p class="card-desc">Смена контроллера и частоты дисплея, пинов экрана, энкодеров, кнопок, ЦАП, microSD и ИК без перекомпиляции. <b>-1</b> = отключить пин. Запрещены <b>GPIO 22–37</b> (Flash/OPI PSRAM).</p>
          <div id="pinsSafeWarn" class="err-box" style="display:none; margin-top:8px;">Аварийный режим: после 3 сбоев загружены заводские пины. Исправьте распиновку и сохраните.</div>

          <div class="pin-sec">
            <div class="pin-sec-title">Дисплей (TFT SPI)</div>
            <div class="pin-grid">
              <label class="pin-field">Контроллер
                <select id="p_tftType">
                  <option value="0">ST7789V (240×320)</option>
                  <option value="1">ILI9341 (240×320)</option>
                  <option value="2">ILI9488 (480×320, зум)</option>
                  <option value="3">ST7796S (480×320, зум)</option>
                  <option value="4">ILI9486 (480×320, зум)</option>
                  <option value="5">ILI9342 (320×240)</option>
                  <option value="6">ILI9481 (480×320, зум)</option>
                  <option value="7">Без дисплея (Headless)</option>
                </select>
              </label>
              <label class="pin-field">Частота SPI
                <select id="p_tftFreqMhz">
                  <option value="20">20 МГц (макс. стабильность)</option>
                  <option value="27">27 МГц</option>
                  <option value="40">40 МГц (рекомендуется)</option>
                  <option value="60">60 МГц</option>
                  <option value="80">80 МГц (только ST7789V)</option>
                </select>
              </label>
              <label class="pin-field">CS<input type="number" id="p_tftCs" min="-1" max="48"></label>
              <label class="pin-field">DC<input type="number" id="p_tftDc" min="0" max="48"></label>
              <label class="pin-field">RST (-1=нет)<input type="number" id="p_tftRst" min="-1" max="48"></label>
              <label class="pin-field">BLK (-1=нет)<input type="number" id="p_tftBlk" min="-1" max="48"></label>
              <label class="pin-field">SCLK<input type="number" id="p_tftSclk" min="0" max="48"></label>
              <label class="pin-field">MOSI<input type="number" id="p_tftMosi" min="0" max="48"></label>
            </div>
            <div class="pin-grid" style="margin-top:6px;">
              <label class="pin-chk"><input type="checkbox" id="p_tftRgb"> RGB порядок (BGR↔RGB)</label>
              <input type="checkbox" id="p_tftInvert" style="display:none;">
            </div>
            <div class="setting-list" style="margin-top:8px;">
              <div class="setting-row"><span>Переворот экрана на 180°</span><label class="switch"><input id="tftRotate180" type="checkbox" onchange="saveDeviceSettings()"><span class="switch-track"></span></label></div>
              <div class="setting-row"><span>Инверсия цветов (негатив ST7789)</span><label class="switch"><input id="tftInvert" type="checkbox" onchange="if($('p_tftInvert'))$('p_tftInvert').checked=this.checked;saveDeviceSettings()"><span class="switch-track"></span></label></div>
            </div>
          </div>

          <div class="pin-sec">
            <div class="pin-sec-title">Энкодер 1 (громкость / меню) и Энкодер 2 (станции / треки)</div>
            <div class="pin-grid">
              <label class="pin-chk"><input type="checkbox" id="p_enc1En"> Включить Энкодер 1</label>
              <label class="pin-chk"><input type="checkbox" id="p_enc1Rev"> Реверс Энкодер 1</label>
              <label class="pin-field">ENC1 CLK<input type="number" id="p_enc1Clk" min="-1" max="48"></label>
              <label class="pin-field">ENC1 DT<input type="number" id="p_enc1Dt" min="-1" max="48"></label>
              <label class="pin-field">ENC1 SW (-1=нет)<input type="number" id="p_enc1Sw" min="-1" max="48"></label>
              <label class="pin-field">Шагов/щелчок
                <select id="p_enc1Steps"><option value="4">4 (EC11 / KY-040)</option><option value="2">2 (полушаговый)</option></select>
              </label>
            </div>
            <div class="pin-grid" style="margin-top:8px;">
              <label class="pin-chk"><input type="checkbox" id="p_enc2En"> Включить Энкодер 2</label>
              <label class="pin-chk"><input type="checkbox" id="p_enc2Rev"> Реверс Энкодер 2</label>
              <label class="pin-field">ENC2 CLK<input type="number" id="p_enc2Clk" min="-1" max="48"></label>
              <label class="pin-field">ENC2 DT<input type="number" id="p_enc2Dt" min="-1" max="48"></label>
              <label class="pin-field">ENC2 SW (-1=нет)<input type="number" id="p_enc2Sw" min="-1" max="48"></label>
            </div>
          </div>

          <div class="pin-sec">
            <div class="pin-sec-title">Кнопки, ИК-приёмник и LED Standby (-1 = отключить)</div>
            <div class="pin-grid">
              <label class="pin-field">BTN UP<input type="number" id="p_btnUp" min="-1" max="48"></label>
              <label class="pin-field">BTN DOWN<input type="number" id="p_btnDown" min="-1" max="48"></label>
              <label class="pin-field">BTN OK<input type="number" id="p_btnOk" min="-1" max="48"></label>
              <label class="pin-field">BTN PWR (Сон)<input type="number" id="p_btnPwr" min="-1" max="48"></label>
              <label class="pin-chk"><input type="checkbox" id="p_irEn"> Включить ИК-пульт</label>
              <label class="pin-field">IR PIN<input type="number" id="p_irPin" min="-1" max="48"></label>
              <label class="pin-field">LED Standby (-1=нет)<input type="number" id="p_ledPin" min="-1" max="48"></label>
            </div>
          </div>

          <div class="pin-sec">
            <div class="pin-sec-title">I²S ЦАП (PCM5100A / PCM5102A / MAX98357A) и Усилитель</div>
            <div class="pin-grid">
              <label class="pin-field">I2S BCLK<input type="number" id="p_i2sBclk" min="0" max="48"></label>
              <label class="pin-field">I2S LRC / WS<input type="number" id="p_i2sLrc" min="0" max="48"></label>
              <label class="pin-field">I2S DOUT<input type="number" id="p_i2sDout" min="0" max="48"></label>
              <label class="pin-field">AMP_PIN (-1=нет)<input type="number" id="p_ampPin" min="-1" max="48"></label>
              <label class="pin-chk"><input type="checkbox" id="p_ampEn"> Управление усилителем</label>
              <label class="pin-chk"><input type="checkbox" id="p_ampHigh"> Усилитель Active HIGH</label>
            </div>
          </div>

          <div class="pin-sec">
            <div class="pin-sec-title">microSD (SPI)</div>
            <label class="pin-chk" style="margin-bottom:6px;"><input type="checkbox" id="p_sdShared"> Общая шина SPI2 с дисплеем (SD_SCK=TFT_SCLK, SD_MOSI=TFT_MOSI)</label>
            <div class="pin-grid">
              <label class="pin-field">SD CS (-1=нет)<input type="number" id="p_sdCs" min="-1" max="48"></label>
              <label class="pin-field">SD SCK<input type="number" id="p_sdSck" min="-1" max="48"></label>
              <label class="pin-field">SD MOSI<input type="number" id="p_sdMosi" min="-1" max="48"></label>
              <label class="pin-field">SD MISO<input type="number" id="p_sdMiso" min="-1" max="48"></label>
            </div>
          </div>

          <div class="pin-sec">
            <div class="pin-sec-title">Тачскрин (XPT2046 SPI / FT6336 / CST816 / GT911 I2C)</div>
            <div class="pin-grid">
              <label class="pin-field" style="grid-column:1 / -1;">Контроллер тачскрина
                <select id="p_touchType">
                  <option value="0">Отключён</option>
                  <option value="1">XPT2046 (резистивный SPI2, общий SCLK/MOSI)</option>
                  <option value="2">FT6336 (ёмкостный I2C 0x38)</option>
                  <option value="3">CST816 (ёмкостный I2C 0x15)</option>
                  <option value="4">GT911 (ёмкостный I2C 0x5D/0x14)</option>
                  <option value="5">CST328 (ёмкостный I2C 0x1A, Waveshare v1)</option>
                  <option value="6">CST3530 (ёмкостный I2C 0x58, Waveshare v2)</option>
                </select>
              </label>
              <label class="pin-field">T_CS (XPT2046)<input type="number" id="p_touchCs" min="-1" max="48"></label>
              <label class="pin-field">T_MISO (XPT2046)<input type="number" id="p_touchMiso" min="-1" max="48"></label>
              <label class="pin-field">T_IRQ (-1=опрос)<input type="number" id="p_touchIrq" min="-1" max="48"></label>
              <label class="pin-field">I2C SDA<input type="number" id="p_touchSda" min="-1" max="48"></label>
              <label class="pin-field">I2C SCL<input type="number" id="p_touchScl" min="-1" max="48"></label>
              <label class="pin-field">T_RST (-1=нет)<input type="number" id="p_touchRst" min="-1" max="48"></label>
            </div>
            <button class="sec-btn" style="width:100%; margin-top:8px;" onclick="startTouchCal()">🎯 Запустить 4-точечную калибровку XPT2046 на экране</button>
          </div>

          <p class="card-desc" style="margin-top:10px;">USB Host (<b>D-=19, D+=20</b>) аппаратно фиксирован. Аварийный сброс: удерживайте <b>BOOT (GPIO 0)</b> &gt;2.5 сек при включении.</p>
          <div id="pinsStatusMsg" style="margin-top:8px; font-size:0.86rem;"></div>
          <div class="row" style="margin-top:10px; gap:8px;">
            <button class="play" style="flex:1; min-height:46px;" onclick="savePinsForm()">💾 Сохранить и перезагрузить</button>
            <button class="sec-btn" style="min-height:46px;" onclick="resetPinsForm()">↩ По умолчанию</button>
          </div>
          <div class="row" style="margin-top:8px; gap:8px;">
            <input type="file" id="pinsImportFile" accept=".json" style="display:none;" onchange="importPinsJson(this)">
            <button class="sec-btn" style="flex:1; min-height:40px;" onclick="exportPinsJson()">⬇ Экспорт pins.json</button>
            <button class="sec-btn" style="flex:1; min-height:40px;" onclick="document.getElementById('pinsImportFile').click()">📂 Импорт pins.json</button>
          </div>
        </div>
      </details>
    </div>

    <!-- РЕЗЕРВНАЯ КОПИЯ (ВЫБОРОЧНЫЙ ЭКСПОРТ / ИМПОРТ) -->
    <div class="card" id="backupCard">
      <details>
        <summary><span>💾 Резервная копия (Экспорт / Импорт)</span><span class="st-url">▼</span></summary>
        <div style="margin-top:10px;">
          <p class="card-desc" style="margin-bottom:8px;">Отметьте разделы, которые нужно сохранить в файл или восстановить из бэкапа:</p>
          <div class="setting-list" style="margin-bottom:10px;">
            <label class="pin-chk"><input type="checkbox" id="bkUi" checked> ⚙ Настройки интерфейса (скины, яркость, скринсейвер, EQ, погода)</label>
            <label class="pin-chk"><input type="checkbox" id="bkStations" checked> 📻 Радиостанции и избранное</label>
            <label class="pin-chk"><input type="checkbox" id="bkShelves" checked> 📚 Полки (Книги / Подкасты / Старое Радио)</label>
            <label class="pin-chk"><input type="checkbox" id="bkAccounts"> 🔑 Аккаунты (токен Яндекса, ссылка Mail.ru)</label>
            <label class="pin-chk"><input type="checkbox" id="bkPins" checked> 🔌 Пины и дисплей (GPIO)</label>
            <label class="pin-chk"><input type="checkbox" id="bkIr" checked> 📡 ИК-пульт (коды кнопок)</label>
            <label class="pin-chk"><input type="checkbox" id="bkTv" checked> 📺 ТВ-каналы (IPTV)</label>
          </div>
          <div class="row" style="gap:8px;">
            <button class="play" style="flex:1; min-height:44px;" onclick="exportBackupJson()">⬇ Сохранить бэкап</button>
            <input type="file" id="bkFileIn" accept=".json" style="display:none;" onchange="previewBackupFile(this)">
            <button class="sec-btn" style="flex:1; min-height:44px;" onclick="document.getElementById('bkFileIn').click()">📂 Загрузить бэкап</button>
          </div>
          <div id="bkImportBox" style="display:none; margin-top:10px; padding:10px; border-radius:10px; background:#0f1d33; border:1px solid #38bdf8;">
            <div id="bkFileInfo" style="font-size:0.84rem; color:#bae6fd; margin-bottom:8px;"></div>
            <button class="ok" style="width:100%; min-height:44px;" onclick="applyBackupRestore()">⬆ Восстановить отмеченные разделы</button>
          </div>
          <div id="bkStatusMsg" class="card-desc" style="margin-top:8px;"></div>
        </div>
      </details>
    </div>

    <div class="card">
      <details>
        <summary><span>Обновление прошивки по Wi-Fi (OTA)</span><span class="st-url" id="fwVerBadge">v39.23</span></summary>
        <div class="form-group" style="margin-top:11px;">
          <div style="padding:10px; border-radius:10px; background:#0b172a; border:1px solid #22385c; margin-bottom:10px;">
            <div style="font-weight:600; color:#7dd3fc; margin-bottom:6px;">☁ Обновление по воздуху (GitHub)</div>
            <div style="padding:7px 9px; border-radius:8px; background:#3b1414; border:1px solid #ef4444; color:#fecaca; font-size:0.78rem; line-height:1.4; margin-bottom:8px;">
              ⚠ <b>Внимание:</b> с GitHub скачивается универсальная прошивка со <b>стандартной распиновкой</b>. Если вы настроили свои пины/дисплей в вебе («Пины и дисплей»), они сохранятся автоматически. Если собирали прошивку с правкой <code>config.h</code> или через Web Builder — сначала нажмите «Сохранить» в разделе «Пины и дисплей»!
            </div>
            <div id="ghOtaStatus" class="card-desc" style="margin-bottom:8px;">Нажмите «Проверить», чтобы узнать последнюю версию.</div>
            <div class="book-prog-wrap" id="ghOtaProgWrap" style="display:none; margin:6px 0;">
              <div class="book-prog-track"><div class="book-prog-fill" id="ghOtaProgFill"></div></div>
            </div>
            <div class="row" style="gap:8px; margin-bottom:8px; flex-wrap:wrap;">
              <button class="sec-btn" style="flex:1;" onclick="checkCloudOta()">🔍 Проверить</button>
              <button class="sec-btn" style="flex:1;" onclick="showOtaChangelog('ghOtaChangelog')">📋 Что нового?</button>
              <button id="ghOtaInstallBtn" class="ok" style="flex:1; display:none;" onclick="startCloudOta()">⬇ Установить</button>
            </div>
            <div id="ghOtaChangelog" style="display:none; margin:6px 0 8px; padding:8px 10px; border-radius:8px; background:#071020; border:1px solid #29426b; font-size:0.78rem; color:#e2e8f0; white-space:pre-wrap; max-height:240px; overflow:auto; line-height:1.4;"></div>
            <div class="setting-row" style="border-bottom:none; padding:2px 0;">
              <span style="font-size:0.84rem;">Проверять обновления с GitHub</span>
              <label class="switch"><input id="ghCheckChk" type="checkbox" checked onchange="saveDeviceSettings()"><span class="switch-track"></span></label>
            </div>
            <div class="setting-row" style="border-bottom:none; padding:2px 0;">
              <span style="font-size:0.84rem;">Автообновление в режиме Standby (Сон)</span>
              <label class="switch"><input id="autoOtaChk" type="checkbox" onchange="saveDeviceSettings()"><span class="switch-track"></span></label>
            </div>
          </div>
          <div class="card-desc" style="margin-bottom:6px;">Или вручную выберите файл прошивки <code>firmware.bin</code> (<code>*_ota.bin</code>). Настройки сохранятся.</div>
          <input type="file" id="otaFileIn" accept=".bin">
          <div class="book-prog-wrap" id="otaProgWrap" style="display:none; margin:6px 0;">
            <div class="book-prog-track"><div class="book-prog-fill" id="otaProgFill"></div></div>
          </div>
          <button id="otaUploadBtn" class="ok" onclick="uploadOtaFirmware()">Загрузить файл и обновить</button>
          <div id="otaStatusMsg" class="card-desc"></div>
        </div>
      </details>
    </div>

    <!-- УСТАНОВКА КАК ПРИЛОЖЕНИЕ (PWA) -->
    <div class="card" id="pwaInstallCard">
      <div class="setting-row" style="border-bottom:none; padding:2px 0;">
        <div>
          <div style="font-weight:600;">Установить как приложение</div>
          <div class="card-desc">Ярлык «Радио Wинегрет» на главном экране без адресной строки</div>
        </div>
        <button id="pwaInstallBtn" class="sec-btn" style="white-space:nowrap;" onclick="triggerPwaInstall()">📲 Установить</button>
      </div>
      <div id="pwaInstallHint" class="card-desc" style="display:none; margin-top:8px; padding:9px 11px; border-radius:9px; background:#0f1d33; border:1px solid #29426b; color:#e2e8f0; line-height:1.45;"></div>
    </div>

    <!-- ПЕРЕЗАГРУЗКА УСТРОЙСТВА -->
    <div class="card">
      <div class="setting-row" style="border-bottom:none; padding:2px 0;">
        <div>
          <div style="font-weight:600;">Перезагрузка устройства</div>
          <div id="rebootStatusMsg" class="card-desc">Сохраняет прогресс аудиокниги и мягко перезапускает ESP32</div>
        </div>
        <button id="rebootBtn" class="del" style="white-space:nowrap;" onclick="rebootDevice()">🔄 Перезагрузить</button>
      </div>
    </div>
  </div>

  <!-- ОБЛАКО MAIL.RU: ФАЙЛОВЫЙ МЕНЕДЖЕР -->
  <div class="card" id="mrListCard" style="display:none;">
    <h2>
      <span style="color:#60a5fa">Файловый менеджер</span>
      <span style="display:flex;align-items:center;gap:8px;">
        <span class="st-url" id="mrDirStats"></span>
        <button class="activate-src-btn" id="btnActivateMr" style="display:none;" onclick="activateSource('mailru')">▶ Включить Облако</button>
      </span>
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
      <input type="text" id="mrSearchInput" placeholder="Фильтр папок и треков..." oninput="onMrSearchInput()">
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

  <!-- MP3 (microSD / USB): WINAMP ФАЙЛОВЫЙ МЕНЕДЖЕР -->
  <div class="card wa-card" id="mp3ListCard" style="display:none;">
    <h2>
      <span id="localPlaylistTitle" style="color:#facc15;font-family:monospace;">WINAMP PLAYLIST (SD / USB)</span>
      <span style="display:flex;align-items:center;gap:6px;flex-wrap:wrap;">
        <button class="sec-btn" id="sdMediaSdBtn" style="padding:4px 9px;font-size:0.78rem;" onclick="sdSetMedia('sd')">microSD</button>
        <button class="sec-btn" id="sdMediaUsbBtn" style="padding:4px 9px;font-size:0.78rem;" onclick="sdSetMedia('usb')">USB</button>
        <span class="wa-badge" id="sdStatusBadge">—</span>
        <button class="activate-src-btn" id="btnActivateLocal" style="display:none;" onclick="activateSource('mp3')">▶ Включить</button>
      </span>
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
      <input type="text" id="sdSearchInput" placeholder="Фильтр папок и MP3..." oninput="onSdSearchInput()">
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

  <!-- ПОДКАСТЫ (RSS + ПОИСК ITUNES) -->
  <div class="card book-card" id="podCard" style="display:none;">
    <h2>
      <span>Подкасты (RSS)</span>
      <button class="activate-src-btn" id="btnActivatePod" style="display:none;" onclick="activateSource('podcast')">▶ Включить</button>
    </h2>

    <div class="book-prog-wrap" id="podProgBox" style="display:none; margin-bottom:8px;">
      <div class="book-prog-track" style="cursor:pointer; height:10px;" title="Нажмите для перемотки" onclick="seekByBar(event, this, 'podProgFill')"><div class="book-prog-fill" id="podProgFill"></div></div>
      <div class="book-prog-time">
        <span id="podTimeElapsed">0:00</span>
        <span id="podTimeTotal">0:00</span>
      </div>
    </div>

    <div class="row" style="margin-top:8px;">
      <input type="text" id="podSearchInput" placeholder="Поиск подкастов в iTunes (напр. Арзамас, IT)..." onkeydown="if(event.key==='Enter')podSearch()">
      <button class="ok" onclick="podSearch()">Найти</button>
    </div>
    <div id="podSearchMsg" class="card-desc" style="margin:6px 0;"></div>
    <div id="podSearchList" class="scroll-list" style="display:none; max-height:240px; margin-bottom:10px;"></div>

    <div class="row" style="margin-top:6px;">
      <input type="text" id="podRssInput" placeholder="Или вставьте RSS-ссылку (https://.../feed.xml)" onkeydown="if(event.key==='Enter')podOpenRssInput()">
      <button class="sec-btn" onclick="podOpenRssInput()">Открыть RSS</button>
    </div>

    <div class="book-shelf-head" style="margin-top:12px;">
      <span>Мои подписки</span>
      <span class="st-url" id="podSubCount">0</span>
    </div>
    <div id="podSubsList" class="scroll-list" style="max-height:240px; margin-bottom:10px;">
      <div class="card-desc">Подписок пока нет — найдите подкаст выше или вставьте RSS-ссылку.</div>
    </div>

    <div class="book-shelf-head">
      <span id="podEpHeader">Выпуски</span>
      <span class="st-url" id="podEpCount"></span>
    </div>
    <div id="podEpList" class="scroll-list" style="max-height:280px;">
      <div class="card-desc">Откройте подкаст, чтобы увидеть выпуски.</div>
    </div>
  </div>

  <!-- ЯНДЕКС МУЗЫКА: ИСТОЧНИКИ И ОЧЕРЕДЬ -->
  <div class="card" id="ymSourcesCard" style="display:none;">
    <h2 style="color:var(--ym)">
      <span>Источники и плейлисты</span>
      <button class="activate-src-btn" id="btnActivateYm" style="display:none;" onclick="activateSource('yandex')">▶ Включить Яндекс</button>
    </h2>
    <div id="ymSourceList" class="scroll-list"></div>
  </div>

  <div class="card" id="ymQueueCard" style="display:none;">
    <h2 style="color:var(--ym)">Очередь треков (<span id="ymQueueCount">0</span>)</h2>
    <div id="ymQueueList" class="scroll-list"></div>
  </div>

  <!-- РАДИО: СПИСОК + ДОБАВЛЕНИЕ ВНИЗУ -->
  <div class="card" id="radioListCard">
    <h2>
      <span>Список станций (<span id="stCount">0</span>)</span>
      <span style="display:flex; gap:6px; align-items:center;">
        <button class="sec-btn" style="padding:5px 9px; min-height:32px; font-size:0.78rem;" title="Автоматически подобрать логотипы через Radio Browser" onclick="autoMatchAllLogos(this)">✨ Логотипы</button>
        <button class="activate-src-btn" id="btnActivateRadio" style="display:none;" onclick="activateSource('radio')">▶ Включить Радио</button>
      </span>
    </h2>
    <input type="file" id="stationLogoFileIn" accept="image/*" style="display:none;" onchange="onStationLogoFilePicked(this)">
    <div class="row" style="margin-bottom:8px; gap:6px;">
      <input type="text" id="radioFilterInput" style="flex:1; min-width:0;" placeholder="Поиск станции..." oninput="renderRadioList()">
      <select id="radioGenreFilter" style="max-width:136px; min-height:42px; background:#0f1d33; border:1px solid #29426b; color:#e2e8f0; border-radius:8px; padding:0 8px; font-size:0.84rem;" onchange="renderRadioList(true)">
        <option value="">Все жанры</option>
      </select>
      <button class="sec-btn" style="padding:0 11px;" onclick="document.getElementById('radioFilterInput').value='';document.getElementById('radioGenreFilter').value='';renderRadioList(true)">✕</button>
    </div>
    <div id="stationList" class="scroll-list"></div>
  </div>

  <div class="card" id="radioAddCardBottom">
    <details id="rbDetails" style="margin-bottom:14px;">
      <summary style="cursor:pointer; display:flex; align-items:center; justify-content:space-between; gap:8px; width:100%; min-height:46px; padding:10px 14px; border-radius:10px; background:linear-gradient(180deg, #1b4d3e 0%, #13382d 100%); border:1px solid #2f855a; color:#a7f3d0; font-weight:700; font-size:0.9rem; white-space:nowrap; overflow:hidden; text-overflow:ellipsis; list-style:none; box-shadow:inset 0 1px 0 rgba(255,255,255,0.1), 0 2px 6px rgba(0,0,0,0.28);">
        <span style="overflow:hidden; text-overflow:ellipsis;">🔍 Каталог Radio Browser (40 000+)</span>
        <span style="flex-shrink:0; opacity:0.85;">▾</span>
      </summary>
      <div style="margin-top:10px; display:flex; flex-direction:column; gap:8px;">
        <div class="row" style="gap:6px;">
          <input type="text" id="rbQuery" placeholder="Название или жанр (например: Retro, Jazz, Rock)..." onkeydown="if(event.key==='Enter')searchRadioBrowser()">
          <select id="rbCountry" style="max-width:110px;">
            <option value="RU" selected>Россия</option>
            <option value="BY">Беларусь</option>
            <option value="KZ">Казахстан</option>
            <option value="UA">Украина</option>
            <option value="">Все страны</option>
            <option value="US">США</option>
            <option value="DE">Германия</option>
            <option value="GB">Британия</option>
            <option value="FR">Франция</option>
            <option value="IT">Италия</option>
            <option value="BY">Беларусь</option>
            <option value="KZ">Казахстан</option>
            <option value="JP">Япония</option>
          </select>
          <button onclick="searchRadioBrowser()">Найти</button>
        </div>
        <div style="display:flex; flex-wrap:wrap; gap:5px;">
          <button class="sec-btn" style="padding:4px 8px; font-size:0.78rem;" onclick="searchRadioBrowserTag('rock')">Rock</button>
          <button class="sec-btn" style="padding:4px 8px; font-size:0.78rem;" onclick="searchRadioBrowserTag('jazz')">Jazz</button>
          <button class="sec-btn" style="padding:4px 8px; font-size:0.78rem;" onclick="searchRadioBrowserTag('retro')">Retro</button>
          <button class="sec-btn" style="padding:4px 8px; font-size:0.78rem;" onclick="searchRadioBrowserTag('80s')">80s</button>
          <button class="sec-btn" style="padding:4px 8px; font-size:0.78rem;" onclick="searchRadioBrowserTag('chillout')">Chillout</button>
          <button class="sec-btn" style="padding:4px 8px; font-size:0.78rem;" onclick="searchRadioBrowserTag('pop')">Pop</button>
          <button class="sec-btn" style="padding:4px 8px; font-size:0.78rem;" onclick="searchRadioBrowserTag('classical')">Classic</button>
          <button class="sec-btn" style="padding:4px 8px; font-size:0.78rem;" onclick="searchRadioBrowserTag('trance')">Trance</button>
          <button class="sec-btn" style="padding:4px 8px; font-size:0.78rem;" onclick="searchRadioBrowserTag('news')">News</button>
        </div>
        <div id="rbStatus" style="font-size:0.82rem; color:#9fb3c8;">Введите название или нажмите на жанр — поиск идёт напрямую в браузере без нагрузки на ESP32.</div>
        <div id="rbResults" class="scroll-list" style="max-height:260px;"></div>
      </div>
    </details>
    <h2 style="margin-top:4px;">Добавить радиостанцию вручную</h2>
    <div class="form-group">
      <input type="text" id="newNameBottom" placeholder="Название (например: Maximum)">
      <input type="text" id="newUrlBottom" placeholder="URL потока (http://...)">
      <input type="text" id="newGenreBottom" list="genreSuggestions" placeholder="Жанр (необязательно: выберите или введите)">
      <datalist id="genreSuggestions"></datalist>
      <button onclick="addStation('Bottom')">Добавить в список</button>
    </div>
    <div style="margin-top:12px; padding-top:10px; border-top:1px solid rgba(255,255,255,0.08); display:flex; flex-direction:column; gap:8px;">
      <div style="display:flex; flex-wrap:wrap; gap:6px; align-items:center;">
        <input type="file" id="radioPlaylistFile" accept=".m3u,.m3u8,.pls,.txt,.csv,.json" style="display:none;" onchange="importRadioPlaylist(this)">
        <button class="sec-btn" onclick="document.getElementById('radioPlaylistFile').click()">📂 Загрузить плейлист (.m3u / .pls / .txt / .csv / .json)</button>
        <button class="sec-btn" onclick="exportRadioPlaylist()">⬇ Экспорт .m3u</button>
        <button class="sec-btn" onclick="resetDefaultStations()">↩ Заводские</button>
        <button class="sec-btn" style="color:#feb2b2; border-color:rgba(245,101,101,0.45);" onclick="clearAllStations()">🗑 Очистить все</button>
      </div>
      <label style="display:flex; align-items:center; gap:6px; font-size:0.82rem; color:#9fb3c8; cursor:pointer;">
        <input type="checkbox" id="radioImportReplace" style="width:auto;">
        <span>При загрузке файла заменить текущий список станций</span>
      </label>
      <div id="radioImportStatus" style="font-size:0.82rem; color:#9fb3c8;"></div>
    </div>
  </div>

  <!-- СТАРОЕ РАДИО (staroeradio.ru / staroeradio.com: 3 живых эфира + архив 40 000+) -->
  <div class="card" id="staroeCard" style="display:none; background:linear-gradient(180deg,#211810 0%,#17110b 100%); border-color:#594126;">
    <h2 style="color:#f3d28f;">
      <span>📻 Старое Радио</span>
      <button class="activate-src-btn" id="btnActivateStaroe" style="display:none;" onclick="activateSource('staroe')">▶ Включить</button>
    </h2>
    <div id="srProgWrap" style="display:none; margin-bottom:10px;">
      <div class="book-prog-track" style="height:10px; cursor:pointer;" title="Нажмите для перемотки" onclick="seekByBar(event, this, 'srProgFill')"><div class="book-prog-fill" id="srProgFill"></div></div>
      <div class="book-prog-time"><span id="srTimeCur">00:00</span><span id="srTimeDur">00:00</span></div>
    </div>
    <div style="display:flex; gap:6px; flex-wrap:wrap; margin-bottom:10px;">
      <button id="srLive0" style="flex:1; min-width:96px; background:#593d1c; color:#fef3c7; border:1px solid #8c6230;" onclick="staroePlayLive(0)">📡 Эфир</button>
      <button id="srLive1" style="flex:1; min-width:96px; background:#593d1c; color:#fef3c7; border:1px solid #8c6230;" onclick="staroePlayLive(1)">🧸 Детское</button>
      <button id="srLive2" style="flex:1; min-width:96px; background:#593d1c; color:#fef3c7; border:1px solid #8c6230;" onclick="staroePlayLive(2)">🎵 Музыка</button>
    </div>
    <div class="book-shelf-head"><span>🔍 Поиск по архиву (40 000+ записей)</span></div>
    <div class="book-add-row">
      <input type="text" id="srSearchIn" placeholder="Автор, спектакль, актёр (напр. Булгаков)..." onkeydown="if(event.key==='Enter')staroeSearch()">
      <button id="srSearchBtn" onclick="staroeSearch()">Найти</button>
      <button class="sec-btn" style="padding:0 11px; min-height:42px;" title="Очистить поиск" onclick="staroeClearSearch()">✕</button>
    </div>
    <div id="srSearchStatus" class="card-desc" style="margin-bottom:6px; display:none;"></div>
    <div id="srSearchList" class="scroll-list" style="max-height:240px; display:none; margin-bottom:10px;"></div>
    <div class="book-shelf-head"><span>Полка архивных записей</span></div>
    <div class="book-add-row">
      <input type="text" id="srUrlIn" placeholder="staroeradio.ru/audio/35914 или ID..." onkeydown="if(event.key==='Enter')staroeAdd()">
      <button onclick="staroeAdd()">+ На полку</button>
    </div>
    <div id="srMsg" class="card-desc" style="margin-bottom:8px;">Поддерживаются ссылки staroeradio.ru, staroeradio.com и числовой ID.</div>
    <div id="srShelfList" class="scroll-list" style="max-height:260px;"></div>
  </div>

  <!-- МДС — МОДЕЛЬ ДЛЯ СБОРКИ -->
  <div class="card" id="mdsCard" style="display:none; background:linear-gradient(180deg,#1a1230 0%,#100c1f 100%); border-color:#4c2d85;">
    <h2 style="color:#c4b5fd;">
      <span>🌌 Модель для сборки (МДС)</span>
      <button class="activate-src-btn" id="btnActivateMds" style="display:none;" onclick="activateSource('mds')">▶ Включить</button>
    </h2>
    <div id="mdsProgWrap" style="display:none; margin-bottom:10px;">
      <div class="book-prog-track" style="height:10px; cursor:pointer;" title="Нажмите для перемотки" onclick="mdsSeekBar(event, this)"><div class="book-prog-fill" id="mdsProgFill" style="background:linear-gradient(90deg,#8b5cf6,#38bdf8);"></div></div>
      <div class="book-prog-time"><span id="mdsTimeCur">00:00</span><span id="mdsTimeDur">00:00</span></div>
    </div>
    <div class="row" style="gap:8px; margin-bottom:8px;">
      <button style="flex:1; background:#5b21b6; color:#fff;" onclick="mdsPlayLive()">📡 Прямой эфир МДС</button>
      <button style="flex:1; background:#0369a1; color:#fff;" onclick="mdsPlayRandom()">🎲 Случайный рассказ</button>
    </div>
    <div class="row" style="gap:8px; align-items:center; margin-bottom:10px; background:#140e26; border:1px solid #352360; border-radius:8px; padding:6px 10px;">
      <span style="font-size:12px; color:#c4b5fd; white-space:nowrap;">💾 Сохранять на:</span>
      <select id="mdsSaveStorage" style="flex:1; min-height:34px;">
        <option value="sd">microSD (/MDS/)</option>
        <option value="usb">USB-флешка (/usb/MDS/)</option>
      </select>
    </div>
    <div id="mdsDlBox" style="display:none; margin-bottom:10px; padding:8px 10px; border-radius:8px; background:#121f38; border:1px solid #38bdf8;">
      <div style="display:flex; align-items:center; justify-content:space-between; gap:8px; margin-bottom:5px;">
        <span id="mdsDlText" style="font-size:12px; color:#e0f2fe; overflow:hidden; text-overflow:ellipsis; white-space:nowrap;">Сохранение...</span>
        <button class="del" style="padding:2px 8px; min-height:26px; font-size:11px;" onclick="mdsCancelDl()">Отмена</button>
      </div>
      <div class="book-prog-track" style="height:8px;"><div class="book-prog-fill" id="mdsDlFill" style="width:0%; background:#38bdf8;"></div></div>
    </div>
    <div class="book-shelf-head"><span>🔍 Поиск по архиву МДС</span></div>
    <div class="book-add-row">
      <input type="text" id="mdsSearchIn" placeholder="Автор или рассказ (напр. Шекли, Брэдбери)..." onkeydown="if(event.key==='Enter')mdsSearch()">
      <button id="mdsSearchBtn" onclick="mdsSearch()">Найти</button>
      <button class="sec-btn" style="padding:0 11px; min-height:42px;" title="Очистить поиск" onclick="mdsClearSearch()">✕</button>
    </div>
    <div id="mdsSearchStatus" class="card-desc" style="margin-bottom:6px; display:none;"></div>
    <div id="mdsSearchList" class="scroll-list" style="max-height:240px; display:none; margin-bottom:10px;"></div>
    <div class="book-shelf-head" style="display:flex;align-items:center;justify-content:space-between;">
      <span>📂 Каталог архива (<span id="mdsPathLbl">корень</span>)</span>
      <div style="display:flex;gap:6px;">
        <button class="sec-btn" style="padding:2px 8px; min-height:26px; font-size:11px;" onclick="mdsBrowseUp()">⬆ Назад</button>
        <button class="sec-btn" style="padding:2px 8px; min-height:26px; font-size:11px;" onclick="mdsBrowse('')">🔄 Корень</button>
      </div>
    </div>
    <div id="mdsCatalogStatus" class="card-desc" style="margin-bottom:6px; display:none;"></div>
    <div id="mdsCatalogList" class="scroll-list" style="max-height:250px; margin-bottom:10px;"></div>
    <div class="book-shelf-head"><span>⭐ Полка МДС (запоминание позиции)</span></div>
    <div id="mdsShelfList" class="scroll-list" style="max-height:240px;"></div>
  </div>

  <!-- ТОРРЕНТ-РАЗДАЧИ ЧЕРЕЗ TORRSERVER -->
  <div class="card" id="torrentCard" style="display:none; background:linear-gradient(180deg,#0f1f30 0%,#0b1522 100%); border-color:#1e4a6d;">
    <h2 style="color:#7dd3fc;">
      <span>🧲 Торрент (TorrServer)</span>
      <button class="activate-src-btn" id="btnActivateTorrent" style="display:none;" onclick="activateSource('torrent')">▶ Включить</button>
    </h2>
    <details id="torrCfgBox" style="margin-bottom:10px;">
      <summary style="cursor:pointer; font-size:0.88rem; color:#93c5fd; font-weight:600;">⚙ Сервер TorrServer (телефон / ПК / роутер / VPS)</summary>
      <div class="form-group" style="margin-top:8px;">
        <input type="text" id="torrUrlIn" placeholder="http://192.168.1.45:8090">
        <div class="row">
          <input type="text" id="torrUserIn" placeholder="Логин (если есть)">
          <input type="password" id="torrPassIn" placeholder="Пароль (если есть)">
        </div>
        <div class="row">
          <button class="ok" style="flex:1;" onclick="torrSaveConfig()">💾 Сохранить</button>
          <button class="sec-btn" style="flex:1;" onclick="torrPing()">🔌 Проверить связь</button>
        </div>
      </div>
    </details>

    <div class="book-shelf-head"><span>Добавить раздачу (magnet или .torrent)</span></div>
    <div class="book-add-row">
      <input type="text" id="torrMagnetIn" placeholder="magnet:?xt=urn:btih:..." onkeydown="if(event.key==='Enter')torrAddMagnet()">
      <button id="torrAddBtn" onclick="torrAddMagnet()">+ Добавить</button>
      <input type="file" id="torrFileIn" accept=".torrent" style="display:none;" onchange="torrUploadFile(this)">
      <button class="sec-btn" title="Загрузить .torrent-файл напрямую в TorrServer" onclick="$('torrFileIn').click()">📎 .torrent</button>
    </div>
    <div id="torrMsg" class="card-desc" style="margin-bottom:8px;">Запустите TorrServe на телефоне/ПК/роутере и укажите его адрес выше.</div>

    <div id="torrDlBox" style="display:none; margin-bottom:10px; padding:9px 11px; border-radius:10px; background:#0c2235; border:1px solid #38bdf8;">
      <div style="display:flex; justify-content:space-between; align-items:center; gap:8px; margin-bottom:6px;">
        <span id="torrDlText" style="font-size:0.84rem; color:#bae6fd;">Скачивание на microSD...</span>
        <button class="del" style="padding:4px 10px; min-height:30px;" onclick="torrCancelDl()">✕ Стоп</button>
      </div>
      <div class="book-prog-track"><div class="book-prog-fill" id="torrDlFill" style="width:0%;"></div></div>
    </div>

    <div class="book-shelf-head"><span>Раздачи на сервере</span></div>
    <div id="torrListEl" class="scroll-list" style="max-height:190px; margin-bottom:10px;"></div>

    <div id="torrTracksWrap" style="display:none;">
      <div class="book-shelf-head" style="display:flex; justify-content:space-between; align-items:center;">
        <span id="torrTracksTitle">Треки раздачи</span>
        <button class="sec-btn" style="padding:4px 10px; min-height:32px; font-size:0.8rem;" onclick="torrDownloadToSd()">⬇ Сохранить на microSD</button>
      </div>
      <div id="torrTracksEl" class="scroll-list" style="max-height:240px;"></div>
    </div>
  </div>

  <!-- КНИГА В УХЕ: ПЛЕЕР + ДОБАВЛЕНИЕ ПО ССЫЛКЕ + КНИЖНАЯ ПОЛКА -->
  <div class="card" id="bookCard" style="display:none;">
    <h2 style="color:#e6c07b; display:flex; align-items:center; justify-content:space-between;">
      <span>Книга в ухе</span>
      <button class="activate-src-btn" id="btnActivateBook" style="display:none;" onclick="activateSource('book')">▶ Включить книги</button>
    </h2>

    <!-- Текущая книга -->
    <div class="book-now" id="bookNowBox" style="display:none;">
      <div class="book-now-cover" id="bookNowCover">📖</div>
      <div class="book-now-meta">
        <div class="book-now-top">
          <span class="book-now-badge" id="bookNowBadge">Читаю</span>
          <span style="font-size:0.75rem; color:#b5a389;" id="bookNowChCount"></span>
        </div>
        <div class="book-now-title" id="bookNowTitle">—</div>
        <div class="book-now-author" id="bookNowAuthor"></div>
        <div class="book-now-ch" id="bookNowCh"></div>
        <div class="book-prog-wrap">
          <div class="book-prog-track" style="cursor:pointer; height:10px;" title="Нажмите для перемотки" onclick="seekByBar(event, this, 'bookProgFill')"><div class="book-prog-fill" id="bookProgFill"></div></div>
          <div class="book-prog-time">
            <span id="bookTimeElapsed">0:00</span>
            <span id="bookTimeTotal">0:00</span>
          </div>
        </div>
      </div>
    </div>

    <!-- Поиск по knigavuhe.org или добавление по ссылке -->
    <div class="book-add-row">
      <input type="text" id="bookUrlInput" placeholder="Поиск книги, автора или ссылка knigavuhe.org/book/..." onkeydown="if(event.key==='Enter')bookSmartSubmit()">
      <button class="ok" id="bookOpenBtn" onclick="bookSmartSubmit()">🔍 Найти</button>
    </div>
    <div id="bookStatusMsg" class="book-status-line">Введите название книги / автора для поиска на knigavuhe.org или вставьте прямую ссылку</div>
    <div id="bookSearchWrap" style="display:none; margin:8px 0 10px; background:#1c1610; border:1px solid #4a3b28; border-radius:10px; padding:8px;">
      <div style="display:flex; align-items:center; justify-content:space-between; margin-bottom:6px;">
        <span id="bookSearchHead" style="font-size:0.82rem; font-weight:600; color:#e6c07b;">Результаты поиска</span>
        <button class="sec-btn" style="padding:2px 8px; min-height:24px; font-size:0.75rem;" onclick="closeBookSearch()">✕ Закрыть</button>
      </div>
      <div id="bookSearchResults" class="scroll-list" style="max-height:310px;"></div>
    </div>

    <!-- Книжная полка (с ESP) -->
    <div class="book-shelf-head">
      <span>Книжная полка</span>
      <span id="bookShelfCount" style="color:#b5a389; font-weight:500;">0</span>
    </div>
    <div id="bookShelf" style="margin-bottom:6px;"></div>
  </div>

  <!-- АУДИОКНИГИ (microSD / USB): ПЛЕЕР + ВЫБОР ПАПКИ + ПОЛКА -->
  <div class="card" id="lbookCard" style="display:none;">
    <h2 style="color:#e6c07b; display:flex; align-items:center; justify-content:space-between;">
      <span>Аудиокниги (SD / USB)</span>
      <button class="activate-src-btn" id="btnActivateLbook" style="display:none;" onclick="activateSource('lbook')">▶ Включить</button>
    </h2>

    <!-- Текущая локальная аудиокнига -->
    <div class="book-now" id="lbookNowBox" style="display:none;">
      <div class="book-now-cover" id="lbookNowIcon">🎧</div>
      <div class="book-now-meta">
        <div class="book-now-top">
          <span class="book-now-badge" id="lbookNowBadge">Читаю</span>
          <span style="font-size:0.75rem; color:#b5a389;" id="lbookNowChCount"></span>
        </div>
        <div class="book-now-title" id="lbookNowTitle">—</div>
        <div class="book-now-author" id="lbookNowMedia"></div>
        <div class="book-now-ch" id="lbookNowCh"></div>
        <div class="book-prog-wrap">
          <div class="book-prog-track" style="cursor:pointer; height:10px;" title="Нажмите для перемотки" onclick="seekByBar(event, this, 'lbookProgFill')"><div class="book-prog-fill" id="lbookProgFill"></div></div>
          <div class="book-prog-time">
            <span id="lbookTimeElapsed">0:00</span>
            <span id="lbookTimeTotal">0:00</span>
          </div>
        </div>
      </div>
    </div>

    <!-- Выбор папки на microSD или USB -->
    <div class="book-shelf-head" style="margin-top:2px;">
      <span>Выбрать книгу с носителя</span>
      <div style="display:flex; gap:6px;">
        <button class="sec-btn" id="lbMediaSd" style="padding:4px 10px; font-size:0.78rem;" onclick="lbookSetMedia('sd')">microSD</button>
        <button class="sec-btn" id="lbMediaUsb" style="padding:4px 10px; font-size:0.78rem;" onclick="lbookSetMedia('usb')">USB</button>
      </div>
    </div>
    <div style="display:flex; align-items:center; justify-content:space-between; gap:6px; margin-bottom:6px;">
      <div id="lbookBrowsePath" class="card-desc" style="margin:0; overflow:hidden; text-overflow:ellipsis; white-space:nowrap;">/</div>
      <div style="display:flex; gap:6px; flex-shrink:0;">
        <button class="sec-btn" id="lbUpBtn" style="padding:5px 10px; font-size:0.8rem;" onclick="lbookBrowseUp()">⬆ Вверх</button>
        <button class="ok" id="lbOpenHereBtn" style="display:none; padding:5px 10px; font-size:0.8rem;" onclick="lbookOpenFolder(lbookBrowseCurPath)">📖 Слушать эту папку</button>
      </div>
    </div>
    <div id="lbookStatusMsg" class="book-status-line">Выберите папку с аудиокнигой на microSD или USB-флешке</div>
    <div id="lbookBrowserList" class="scroll-list" style="max-height:30vh; margin-bottom:10px;"></div>

    <!-- Книжная полка локальных аудиокниг -->
    <div class="book-shelf-head">
      <span>Книжная полка (SD / USB)</span>
      <span id="lbookShelfCount" style="color:#b5a389; font-weight:500;">0</span>
    </div>
    <div id="lbookShelf" style="margin-bottom:6px;"></div>
  </div>
</div>

<script>
const $ = id => document.getElementById(id);
const SVG_PAUSE = '<svg viewBox="0 0 24 24"><path d="M6 19h4V5H6v14zm8-14v14h4V5h-4z"/></svg>';
const SVG_PLAY  = '<svg viewBox="0 0 24 24"><path d="M8 5v14l11-7z"/></svg>';

let cityEdited = false;
let mrEdited = false;
let settingsView = false;
let pinsView = false;
let pinsLoaded = false;
let viewMode = 'radio';
let activeMode = 'radio';
let modeInitialized = false;
let stateInFlight = false;
let pollTimer = null;
let volTimer = null;
let volDragging = false;

let radioCache = [];
let lastStationsVer = -1;
let stationsFetchBusy = false;
let radioCurrent = 0;
let radioStandby = false;
let lastRadioSig = '';
let lastYmSig = '';

let mrPageOffset = 0;
const PAGE_SIZE = 100;
let mrLastVer = -1;
let mrLastCurrent = -1;
let mrLastPlayDir = '';
let mrWasBusy = false;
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
let bookShelfLastMs = 0;

$('cityInput').addEventListener('input', () => { cityEdited = true; });
$('mrLinkInput').addEventListener('input', () => { mrEdited = true; });

function escapeHtml(s) {
  return String(s || '').replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
}

/* Переключение вкладок БЕЗ прерывания играющего источника */
function openTab(m) {
  settingsView = false;
  pinsView = false;
  viewMode = m;
  if (m === 'radio') lastRadioSig = '';
  if (m === 'yandex') lastYmSig = '';
  if (m === 'mailru') mrLastVer = -1;
  if (m === 'mp3' || m === 'usb') sdLastVer = -1;
  if (m === 'tv') loadTvList();
  if (m === 'video') { loadTvList(); loadTvVideos(false); }
  fetchState();
}

function setSettingsView() {
  settingsView = true;
  pinsView = false;
  fetchState();
}

function setPinsView() {
  settingsView = false;
  pinsView = true;
  if (!pinsLoaded) loadPinsForm();
  fetchState();
}

async function loadPinsForm() {
  try {
    const r = await fetch('/api/pins', { cache: 'no-store' });
    if (!r.ok) return;
    const p = await r.json();
    pinsLoaded = true;
    const setVal = (id, v) => { const el = $(id); if (el) el.value = String(v); };
    const setChk = (id, v) => { const el = $(id); if (el) el.checked = !!v; };
    setVal('p_tftType', p.tftType);
    setVal('p_tftFreqMhz', p.tftFreqMhz);
    setVal('p_tftCs', p.tftCs); setVal('p_tftDc', p.tftDc);
    setVal('p_tftRst', p.tftRst); setVal('p_tftBlk', p.tftBlk);
    setVal('p_tftSclk', p.tftSclk); setVal('p_tftMosi', p.tftMosi);
    setChk('p_tftInvert', p.tftInvert); setChk('p_tftRgb', p.tftRgb);
    setVal('p_i2sBclk', p.i2sBclk); setVal('p_i2sLrc', p.i2sLrc); setVal('p_i2sDout', p.i2sDout);
    setChk('p_ampEn', p.ampEn); setVal('p_ampPin', p.ampPin); setChk('p_ampHigh', p.ampHigh);
    setChk('p_sdShared', p.sdShared);
    setVal('p_sdCs', p.sdCs); setVal('p_sdSck', p.sdSck);
    setVal('p_sdMosi', p.sdMosi); setVal('p_sdMiso', p.sdMiso);
    setVal('p_touchType', p.touchType ?? 0);
    setVal('p_touchCs', p.touchCs ?? -1); setVal('p_touchMiso', p.touchMiso ?? -1);
    setVal('p_touchIrq', p.touchIrq ?? -1); setVal('p_touchSda', p.touchSda ?? -1);
    setVal('p_touchScl', p.touchScl ?? -1); setVal('p_touchRst', p.touchRst ?? -1);
    setChk('p_enc1En', p.enc1En); setVal('p_enc1Clk', p.enc1Clk);
    setVal('p_enc1Dt', p.enc1Dt); setVal('p_enc1Sw', p.enc1Sw);
    setVal('p_enc1Steps', p.enc1Steps); setChk('p_enc1Rev', p.enc1Rev);
    setChk('p_enc2En', p.enc2En); setVal('p_enc2Clk', p.enc2Clk);
    setVal('p_enc2Dt', p.enc2Dt); setVal('p_enc2Sw', p.enc2Sw);
    setChk('p_enc2Rev', p.enc2Rev);
    setVal('p_btnUp', p.btnUp); setVal('p_btnDown', p.btnDown);
    setVal('p_btnOk', p.btnOk); setVal('p_btnPwr', p.btnPwr);
    setChk('p_irEn', p.irEn); setVal('p_irPin', p.irPin);
    setVal('p_ledPin', p.ledPin);
    if ($('pinsModeBadge')) $('pinsModeBadge').textContent = p.safeMode ? 'SAFE MODE' : (p.custom ? 'Свои пины' : 'По умолчанию');
    if ($('pinsSafeWarn')) $('pinsSafeWarn').style.display = p.safeMode ? 'block' : 'none';
  } catch (e) {}
}

async function savePinsForm() {
  const msg = $('pinsStatusMsg');
  if (msg) { msg.style.color = '#7dd3fc'; msg.textContent = 'Проверка и сохранение пинов...'; }
  const b = new URLSearchParams();
  const numIds = ['tftType','tftFreqMhz','tftCs','tftDc','tftRst','tftBlk','tftSclk','tftMosi',
    'i2sBclk','i2sLrc','i2sDout','ampPin','sdCs','sdSck','sdMosi','sdMiso',
    'enc1Clk','enc1Dt','enc1Sw','enc1Steps','enc2Clk','enc2Dt','enc2Sw',
    'btnUp','btnDown','btnOk','btnPwr','irPin','ledPin',
    'touchType','touchCs','touchMiso','touchIrq','touchSda','touchScl','touchRst'];
  const chkIds = ['tftInvert','tftRgb','ampEn','ampHigh','sdShared','enc1En','enc1Rev','enc2En','enc2Rev','irEn'];
  numIds.forEach(k => b.set(k, $('p_' + k).value));
  chkIds.forEach(k => b.set(k, $('p_' + k).checked ? '1' : '0'));
  try {
    const r = await fetch('/api/pins', { method: 'POST', body: b });
    const txt = await r.text();
    if (r.ok) {
      if (msg) { msg.style.color = '#86efac'; msg.textContent = 'Пины сохранены! ESP32 перезагружается (5–8 сек)...'; }
      pinsLoaded = false;
      setTimeout(() => location.reload(), 6500);
    } else {
      if (msg) { msg.style.color = '#fca5a5'; msg.textContent = 'Ошибка: ' + txt; }
    }
  } catch (e) {
    if (msg) { msg.style.color = '#fca5a5'; msg.textContent = 'Ошибка связи: ' + e.message; }
  }
}

async function resetPinsForm() {
  if (!confirm('Сбросить все пины на заводские (по умолчанию) и перезагрузить ESP32?')) return;
  const msg = $('pinsStatusMsg');
  if (msg) { msg.style.color = '#7dd3fc'; msg.textContent = 'Сброс пинов и перезагрузка...'; }
  try {
    await fetch('/api/pins/reset', { method: 'POST' });
    pinsLoaded = false;
    setTimeout(() => location.reload(), 6500);
  } catch (e) {}
}

let loadedBackupObj = null;
async function exportBackupJson() {
  const msg = $('bkStatusMsg');
  const wantUi = $('bkUi').checked, wantSt = $('bkStations').checked,
        wantSh = $('bkShelves').checked, wantAcc = $('bkAccounts').checked,
        wantPins = $('bkPins').checked, wantIr = $('bkIr') && $('bkIr').checked,
        wantTv = $('bkTv') && $('bkTv').checked;
  if (!wantUi && !wantSt && !wantSh && !wantAcc && !wantPins && !wantIr && !wantTv) {
    if (msg) msg.textContent = 'Отметьте хотя бы один раздел для сохранения.';
    return;
  }
  if (msg) msg.textContent = 'Собираю резервную копию...';
  try {
    const out = { app: 'wifi_radio_esp32s3', createdAt: new Date().toISOString() };
    if (wantUi) {
      const r = await fetch('/api/state');
      const d = await r.json();
      out.fw = d.fwVersion || '';
      out.ui = {
        srcRadio: d.srcRadio, srcYandex: d.srcYandex, srcMailru: d.srcMailru, srcSd: d.srcSd,
        srcUsb: d.srcUsb, srcBook: d.srcBook, srcLbook: d.srcLbook, srcStaroe: d.srcStaroe,
        skinRadio: d.skinRadio, skinYandex: d.skinYandex, skinMailru: d.skinMailru, skinSd: d.skinSd,
        skinUsb: d.skinUsb, skinBook: d.skinBook, skinLbook: d.skinLbook, skinStaroe: d.skinStaroe,
        menuStyle: d.menuStyle, tftRotate180: d.tftRotate180, tftInvert: d.tftInvert,
        ssGlobal: d.ssMode ?? d.ssRadio ?? 15, dimEnabled: d.screenDimEnabled ?? d.screenDimEn,
        dimSeconds: d.screenDimSeconds ?? (d.screenDimMin ? d.screenDimMin * 60 : 120),
        saverEnabled: d.screensaverEnabled ?? d.ssEn, saverSeconds: d.screensaverSeconds ?? d.ssSec ?? 30,
        autoEnabled: d.autoOffEnabled ?? d.autoOffEn, autoMinutes: d.autoOffMinutes ?? d.autoOffMin ?? 60,
        brightPct: d.brightPct ?? 100, advFolder: d.advFolder,
        eqBass: d.eqBass ?? 0, eqTreble: d.eqTreble ?? 0, eqLoud: d.eqLoud ?? 0,
        weatherCity: d.weatherCity || '', tzInfo: d.tzInfo || ''
      };
    }
    if (wantSt || wantSh || wantAcc) {
      const r = await fetch(`/api/backup/export?stations=${wantSt?1:0}&shelves=${wantSh?1:0}&accounts=${wantAcc?1:0}`);
      if (r.ok) {
        const b = await r.json();
        if (wantSt && b.stationsTxt !== undefined) out.stationsTxt = b.stationsTxt;
        if (wantSh) out.shelves = { staroeTxt: b.staroeTxt || '', booksTxt: b.booksTxt || '', podcastsTxt: b.podcastsTxt || '' };
        if (wantAcc) out.accounts = { ymToken: b.ymToken || '', mrLink: b.mrLink || '' };
      }
    }
    if (wantPins) {
      const r = await fetch('/api/pins');
      if (r.ok) out.pins = await r.json();
    }
    if (wantIr) {
      const r = await fetch('/api/ir/state');
      if (r.ok) {
        const ir = await r.json();
        out.irKeys = (ir.keys || []).filter(k => k.valid && k.code).map(k => ({
          idx: k.idx, name: k.name, proto: k.proto, protoName: k.protoName || '', code: k.code
        }));
      }
    }
    if (wantTv) {
      const r = await fetch('/api/tv/list', { cache: 'no-store' });
      if (r.ok) {
        const tv = await r.json();
        out.tvChannels = Array.isArray(tv.channels) ? tv.channels.map(c => ({ name: c.name || '', url: c.url || '' })) : [];
      }
    }
    const parts = [];
    if (wantSt)   parts.push('playList');
    if (wantSh)   parts.push('bookList');
    if (wantPins) parts.push('gpio');
    if (wantUi)   parts.push('options');
    if (wantAcc)  parts.push('token');
    if (wantIr)   parts.push('ircodes');
    if (wantTv)   parts.push('tvlist');
    const allSel = (wantUi && wantSt && wantSh && wantAcc && wantPins && wantIr && wantTv);
    const onlyIr = (wantIr && !wantUi && !wantSt && !wantSh && !wantAcc && !wantPins && !wantTv);
    const onlyTv = (wantTv && !wantUi && !wantSt && !wantSh && !wantAcc && !wantPins && !wantIr);
    const dateStr = new Date().toISOString().slice(0,10);
    const fileName = onlyIr
      ? `ircodes_backup_${dateStr}.json`
      : (onlyTv ? `tvlist_backup_${dateStr}.json` : `${allSel ? 'all' : parts.join('_')}_radio_backup_${dateStr}.json`);
    const blob = new Blob([JSON.stringify(out, null, 2)], { type: 'application/json' });
    const a = document.createElement('a');
    a.href = URL.createObjectURL(blob);
    a.download = fileName;
    a.click();
    setTimeout(() => URL.revokeObjectURL(a.href), 2000);
    if (msg) msg.textContent = `✅ Сохранено: ${fileName}`;
  } catch (e) {
    if (msg) msg.textContent = 'Ошибка создания бэкапа.';
  }
}
function previewBackupFile(inp) {
  const f = inp && inp.files && inp.files[0];
  if (!f) return;
  const rd = new FileReader();
  rd.onload = () => {
    try {
      const obj = JSON.parse(String(rd.result || '{}'));
      loadedBackupObj = obj;
      const hasUi = !!obj.ui, hasSt = (obj.stationsTxt !== undefined),
            hasSh = !!obj.shelves, hasAcc = !!obj.accounts, hasPins = !!obj.pins,
            hasIr = Array.isArray(obj.irKeys) && obj.irKeys.length > 0,
            hasTv = Array.isArray(obj.tvChannels) && obj.tvChannels.length > 0;
      $('bkUi').checked = hasUi;
      $('bkStations').checked = hasSt;
      $('bkShelves').checked = hasSh;
      $('bkAccounts').checked = hasAcc;
      $('bkPins').checked = hasPins;
      if ($('bkIr')) $('bkIr').checked = hasIr;
      if ($('bkTv')) $('bkTv').checked = hasTv;
      const found = [];
      if (hasUi) found.push('Интерфейс');
      if (hasSt) found.push('Станции');
      if (hasSh) found.push('Полки');
      if (hasAcc) found.push('Аккаунты');
      if (hasPins) found.push('Пины');
      if (hasIr) found.push('ИК-пульт (' + obj.irKeys.length + ')');
      if (hasTv) found.push('ТВ-каналы (' + obj.tvChannels.length + ')');
      $('bkFileInfo').textContent = found.length
        ? ('Файл «' + f.name + '» — найдено: ' + found.join(', ') + '. Снимите галочки с лишнего и нажмите «Восстановить».')
        : 'В файле не найдено знакомых разделов бэкапа.';
      $('bkImportBox').style.display = found.length ? 'block' : 'none';
      $('bkStatusMsg').textContent = '';
    } catch (_) {
      loadedBackupObj = null;
      $('bkImportBox').style.display = 'none';
      $('bkStatusMsg').textContent = 'Ошибка чтения JSON-файла.';
    }
    inp.value = '';
  };
  rd.readAsText(f);
}
async function applyBackupRestore() {
  if (!loadedBackupObj) return;
  const msg = $('bkStatusMsg');
  const obj = loadedBackupObj;
  const done = [];
  try {
    if ($('bkUi').checked && obj.ui) {
      const u = obj.ui;
      const body = new URLSearchParams();
      ['srcRadio','srcYandex','srcMailru','srcSd','srcUsb','srcBook','srcLbook','srcStaroe'].forEach(k => { if (u[k] !== undefined) body.set(k, u[k] ? '1' : '0'); });
      ['skinRadio','skinYandex','skinMailru','skinSd','skinUsb','skinBook','skinLbook','skinStaroe','menuStyle','dimSeconds','saverSeconds','autoMinutes','brightPct'].forEach(k => { if (u[k] !== undefined) body.set(k, String(u[k])); });
      if (u.ssGlobal !== undefined) {
        body.set('ssGlobal', String(u.ssGlobal));
        ['ssRadio','ssYandex','ssMailru','ssSd','ssUsb','ssBook','ssLbook','ssStaroe'].forEach(k => body.set(k, String(u.ssGlobal)));
      }
      ['tftRotate180','tftInvert','dimEnabled','saverEnabled','autoEnabled','advFolder'].forEach(k => { if (u[k] !== undefined) body.set(k, u[k] ? '1' : '0'); });
      if (u.tzInfo) body.set('tzInfo', String(u.tzInfo));
      await fetch('/api/settings', { method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body: body.toString() });
      await fetch(`/api/eq?bass=${u.eqBass||0}&treble=${u.eqTreble||0}&loud=${u.eqLoud||0}`, { method: 'POST' });
      if (u.weatherCity) await fetch(`/api/city?name=${encodeURIComponent(u.weatherCity)}`, { method: 'POST' });
      done.push('Интерфейс');
    }
    if (($('bkStations').checked && obj.stationsTxt !== undefined) || ($('bkShelves').checked && obj.shelves)) {
      const b = new URLSearchParams();
      if ($('bkStations').checked && obj.stationsTxt !== undefined) { b.set('stationsTxt', obj.stationsTxt); done.push('Станции'); }
      if ($('bkShelves').checked && obj.shelves) {
        if (obj.shelves.staroeTxt !== undefined) b.set('staroeTxt', obj.shelves.staroeTxt);
        if (obj.shelves.booksTxt !== undefined) b.set('booksTxt', obj.shelves.booksTxt);
        if (obj.shelves.podcastsTxt !== undefined) b.set('podcastsTxt', obj.shelves.podcastsTxt);
        done.push('Полки');
      }
      await fetch('/api/backup/import', { method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body: b.toString() });
    }
    if ($('bkAccounts').checked && obj.accounts) {
      if (obj.accounts.ymToken) await fetch('/api/ym/token', { method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body: 'token=' + encodeURIComponent(obj.accounts.ymToken) });
      if (obj.accounts.mrLink) await fetch('/api/mr/link', { method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body: 'url=' + encodeURIComponent(obj.accounts.mrLink) });
      done.push('Аккаунты');
    }
    if ($('bkIr') && $('bkIr').checked && Array.isArray(obj.irKeys) && obj.irKeys.length) {
      const lines = obj.irKeys.filter(k => k && k.code).map(k => `${k.idx}|${k.proto || 0}|${k.code}`).join('\n');
      if (lines) {
        await fetch('/api/ir/import', { method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body: 'data=' + encodeURIComponent(lines) });
        done.push('ИК-пульт');
      }
    }
    if ($('bkTv') && $('bkTv').checked && Array.isArray(obj.tvChannels) && obj.tvChannels.length) {
      const lines = obj.tvChannels.filter(c => c && c.name && c.url).map(c => `${c.name}|${c.url}`).join('\n');
      if (lines) {
        await fetch('/api/tv/import', { method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body: 'replace=1&data=' + encodeURIComponent(lines) });
        done.push('ТВ-каналы');
      }
    }
    if ($('bkPins').checked && obj.pins) {
      await fetch('/api/pins', { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(obj.pins) });
      done.push('Пины (перезагрузка)');
    }
    $('bkImportBox').style.display = 'none';
    if (msg) msg.textContent = done.length ? ('✅ Восстановлено: ' + done.join(', ') + '!') : 'Нечего восстанавливать.';
    setTimeout(fetchState, 600);
  } catch (e) {
    if (msg) msg.textContent = 'Ошибка восстановления бэкапа.';
  }
}
async function exportPinsJson() {
  if (!pinsLoaded) await loadPinsForm();
  const numIds = ['tftType','tftFreqMhz','tftCs','tftDc','tftRst','tftBlk','tftSclk','tftMosi',
    'i2sBclk','i2sLrc','i2sDout','ampPin','sdCs','sdSck','sdMosi','sdMiso',
    'enc1Clk','enc1Dt','enc1Sw','enc1Steps','enc2Clk','enc2Dt','enc2Sw',
    'btnUp','btnDown','btnOk','btnPwr','irPin','ledPin',
    'touchType','touchCs','touchMiso','touchIrq','touchSda','touchScl','touchRst'];
  const chkIds = ['tftInvert','tftRgb','ampEn','ampHigh','sdShared','enc1En','enc1Rev','enc2En','enc2Rev','irEn'];
  const obj = { format: 'wifi_radio_pins_v1' };
  numIds.forEach(k => obj[k] = Number($('p_' + k).value));
  chkIds.forEach(k => obj[k] = !!$('p_' + k).checked);
  const blob = new Blob([JSON.stringify(obj, null, 2)], { type: 'application/json' });
  const a = document.createElement('a');
  a.href = URL.createObjectURL(blob);
  a.download = 'wifi_radio_pins.json';
  a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 1500);
}

async function importPinsJson(input) {
  const f = input && input.files && input.files[0];
  if (!f) return;
  const msg = $('pinsStatusMsg');
  try {
    const obj = JSON.parse(await f.text());
    Object.entries(obj).forEach(([k, v]) => {
      const el = $('p_' + k);
      if (!el) return;
      if (el.type === 'checkbox') el.checked = !!v;
      else el.value = String(v);
    });
    pinsLoaded = true;
    if (msg) { msg.style.color = '#86efac'; msg.textContent = 'Профиль загружен из файла! Нажмите «💾 Сохранить и перезагрузить» для применения.'; }
  } catch (e) {
    if (msg) { msg.style.color = '#fca5a5'; msg.textContent = 'Ошибка чтения JSON: ' + e.message; }
  }
  input.value = '';
}

let staroeCurLive = 0;
let staroeListLoaded = false;
async function loadStaroeList() {
  try {
    const r = await fetch('/api/staroe/list', { cache: 'no-store' });
    if (!r.ok) return;
    const d = await r.json();
    staroeListLoaded = true;
    staroeShelfCache = d.shelf || [];
    staroeActiveId = d.activeArchId || 0;
    const el = $('srShelfList');
    if (!el) return;
    const list = staroeShelfCache;
    if (!list.length) {
      el.innerHTML = '<div class="st-url">Полка пуста — вставьте ссылку с staroeradio.ru или staroeradio.com выше.</div>';
      return;
    }
    el.innerHTML = list.map(it => {
      const posSec = it.bytePos ? Math.floor(it.bytePos / 16000) : 0;
      const fmtT = s => { const m = Math.floor(s / 60), sc = s % 60; return m + ':' + String(sc).padStart(2, '0'); };
      let meta = 'ID #' + it.id;
      if (posSec > 5 && it.durSec > 0) meta += ' · ' + fmtT(Math.min(posSec, it.durSec)) + ' / ' + fmtT(it.durSec);
      else if (posSec > 5) meta += ' · с ' + fmtT(posSec);
      else if (it.durSec > 0) meta += ' · ' + fmtT(it.durSec);
      const covHtml = it.cover
        ? `<img src="${escapeHtml(it.cover)}" style="width:40px;height:40px;object-fit:cover;border-radius:6px;flex-shrink:0;margin-right:10px;background:#261c12;" onerror="this.style.display='none'">`
        : '';
      return `
      <div class="station-item" style="${(d.playingArchive && d.activeArchId === it.id) ? 'border-color:#eab308;' : ''}">
        ${covHtml}
        <div class="st-info">
          <div class="st-name">${escapeHtml(it.title)}</div>
          <div class="st-url">${meta}</div>
        </div>
        <div class="st-actions">
          <button class="play" onclick="staroePlay(${it.id})">▶</button>
          <button class="del" onclick="staroeDel(${it.id})">✕</button>
        </div>
      </div>`;
    }).join('');
  } catch (_) {}
}
let staroeShelfCache = [];
let staroeActiveId = 0;
async function staroeStepShelf(dir) {
  if (!staroeShelfCache.length) return;
  let idx = staroeShelfCache.findIndex(x => x.id === staroeActiveId);
  if (idx < 0) idx = 0;
  else idx = (idx + dir + staroeShelfCache.length) % staroeShelfCache.length;
  await staroePlay(staroeShelfCache[idx].id);
}
async function staroePlayLive(ch) {
  await fetch(`/api/staroe/live?ch=${ch}`, { method: 'POST' });
  staroeListLoaded = false;
  fetchState();
}
async function staroePlay(id) {
  const prev = staroeShelfCache.find(x => x.id === id);
  const hadCover = !!(prev && prev.cover);
  await fetch(`/api/staroe/play?id=${id}`, { method: 'POST' });
  staroeListLoaded = false;
  fetchState();
  if (!hadCover) setTimeout(() => { staroeListLoaded = false; loadStaroeList(); }, 3500);
}
async function staroeAdd() {
  const inp = $('srUrlIn');
  const raw = (inp && inp.value || '').trim();
  if (!raw) return;
  const r = await fetch('/api/staroe/add', { method: 'POST', body: new URLSearchParams({ url: raw }) });
  if (r.ok) {
    inp.value = '';
    if ($('srMsg')) $('srMsg').textContent = 'Добавлено на полку и запущено!';
    staroeListLoaded = false;
    setTimeout(loadStaroeList, 2500);
    fetchState();
  } else {
    if ($('srMsg')) $('srMsg').textContent = await r.text();
  }
}
async function staroeDel(id) {
  await fetch(`/api/staroe/del?id=${id}`, { method: 'POST' });
  loadStaroeList();
}
async function staroeSeek(delta) {
  await fetch(`/api/staroe/seek?delta=${delta}`, { method: 'POST' });
  fetchState();
}
let staroeSearchItems = [];
let staroeSearchTimer = null;
function staroeClearSearch() {
  if ($('srSearchIn')) $('srSearchIn').value = '';
  if ($('srSearchStatus')) { $('srSearchStatus').style.display = 'none'; $('srSearchStatus').textContent = ''; }
  if ($('srSearchList')) { $('srSearchList').style.display = 'none'; $('srSearchList').innerHTML = ''; }
  staroeSearchItems = [];
}
async function staroeSearch() {
  const inp = $('srSearchIn');
  const q = (inp && inp.value || '').trim();
  const st = $('srSearchStatus');
  const listEl = $('srSearchList');
  if (q.length < 2) {
    if (st) { st.style.display = 'block'; st.textContent = 'Введите минимум 2 символа для поиска.'; }
    return;
  }
  if (staroeSearchTimer) { clearTimeout(staroeSearchTimer); staroeSearchTimer = null; }
  if (st) { st.style.display = 'block'; st.textContent = '🔍 Ищу в архиве staroeradio.ru...'; }
  if (listEl) { listEl.style.display = 'none'; listEl.innerHTML = ''; }
  if ($('srSearchBtn')) $('srSearchBtn').disabled = true;
  try {
    const r = await fetch('/api/staroe/search?q=' + encodeURIComponent(q));
    if (!r.ok) {
      if (st) st.textContent = 'Ошибка запуска поиска.';
      if ($('srSearchBtn')) $('srSearchBtn').disabled = false;
      return;
    }
    let tries = 0;
    const poll = async () => {
      tries++;
      try {
        const rr = await fetch('/api/staroe/search/res');
        if (rr.ok) {
          const d = await rr.json();
          if (d.done) {
            if ($('srSearchBtn')) $('srSearchBtn').disabled = false;
            if (d.err) {
              if (st) st.textContent = d.err;
              return;
            }
            staroeSearchItems = d.items || [];
            if (!staroeSearchItems.length) {
              if (st) st.textContent = 'Ничего не найдено по запросу «' + q + '».';
              return;
            }
            if (st) st.textContent = 'Найдено записей: ' + staroeSearchItems.length + (staroeSearchItems.length >= 35 ? ' (показаны первые 35)' : '');
            if (listEl) {
              listEl.style.display = 'block';
              listEl.innerHTML = staroeSearchItems.map((it, idx) => `
                <div class="station-item">
                  <div class="st-info">
                    <div class="st-name">${escapeHtml(it.title)}</div>
                    <div class="st-url">ID #${it.id}</div>
                  </div>
                  <div class="st-actions">
                    <button class="sec-btn" style="padding:0 10px; min-height:38px;" title="Добавить на полку" onclick="staroeAddFound(${idx}, true)">＋</button>
                    <button class="play" title="Слушать" onclick="staroeAddFound(${idx}, false)">▶</button>
                  </div>
                </div>`).join('');
            }
            return;
          }
        }
      } catch (_) {}
      if (tries < 22) {
        staroeSearchTimer = setTimeout(poll, 350);
      } else {
        if ($('srSearchBtn')) $('srSearchBtn').disabled = false;
        if (st) st.textContent = 'Таймаут поиска — попробуйте ещё раз.';
      }
    };
    staroeSearchTimer = setTimeout(poll, 350);
  } catch (_) {
    if ($('srSearchBtn')) $('srSearchBtn').disabled = false;
    if (st) st.textContent = 'Ошибка соединения с устройством.';
  }
}
async function staroeAddFound(idx, noPlay) {
  const it = staroeSearchItems[idx];
  if (!it) return;
  const params = new URLSearchParams({ id: String(it.id), title: it.title });
  if (noPlay) params.set('noplay', '1');
  const r = await fetch('/api/staroe/add', { method: 'POST', body: params });
  if (r.ok) {
    if ($('srMsg')) $('srMsg').textContent = noPlay ? ('Добавлено на полку: ' + it.title) : ('Запущено: ' + it.title);
    staroeListLoaded = false;
    loadStaroeList();
    if (!noPlay) fetchState();
  }
}

function jumpToActiveSource() {
  settingsView = false;
  pinsView = false;
  viewMode = activeMode || 'radio';
  if (viewMode === 'radio') lastRadioSig = '';
  if (viewMode === 'yandex') lastYmSig = '';
  if (viewMode === 'mailru') mrLastVer = -1;
  if (viewMode === 'mp3' || viewMode === 'usb') sdLastVer = -1;
  fetchState();
}

async function activateSource(m) {
  viewMode = m;
  activeMode = m;
  settingsView = false;
  pinsView = false;
  await fetch(`/api/mode?m=${m}`, { method: 'POST' });
  lastRadioSig = '';
  lastYmSig = '';
  mrLastVer = -1;
  sdLastVer = -1;
  fetchState();
}

async function ensureActiveMode(m) {
  if (activeMode !== m || radioStandby) {
    activeMode = m;
    await fetch(`/api/mode?m=${m}`, { method: 'POST' });
  }
}

/* Выпадающее окно эквалайзера */
function toggleEqDropdown(e) {
  if (e) e.stopPropagation();
  const dd = $('eqDropdown');
  const btn = $('eqToggleBtn');
  const willOpen = !dd.classList.contains('open');
  dd.classList.toggle('open', willOpen);
  btn.classList.toggle('open', willOpen);
}
function closeEqDropdown() {
  $('eqDropdown').classList.remove('open');
  $('eqToggleBtn').classList.remove('open');
}
document.addEventListener('click', (e) => {
  const wrap = $('volWrap');
  if (wrap && !wrap.contains(e.target)) closeEqDropdown();
});
document.addEventListener('keydown', (e) => {
  if (e.key === 'Escape') closeEqDropdown();
});

const PRESET_GENRES = ['pop','rock','dance','chill','lounge','house','deep','techno','90s','retro','jazz','blues','rap','shanson','classical','news','kids','AI'];
function getAllGenreOptions() {
  const set = new Set(PRESET_GENRES);
  radioCache.forEach(s => { if (s.genre && s.genre.trim()) set.add(s.genre.trim()); });
  return Array.from(set).sort((a, b) => a.localeCompare(b, 'ru', { sensitivity: 'base' }));
}
function populateRadioGenres() {
  const dl = $('genreSuggestions');
  if (dl) dl.innerHTML = getAllGenreOptions().map(g => `<option value="${escapeHtml(g)}">`).join('');
  const sel = $('radioGenreFilter');
  if (!sel) return;
  const prev = sel.value;
  const set = new Set();
  let hasFav = false;
  radioCache.forEach(s => {
    if (s.fav) hasFav = true;
    if (s.genre && s.genre.trim()) set.add(s.genre.trim());
  });
  const sorted = Array.from(set).sort((a, b) => a.localeCompare(b, 'ru', { sensitivity: 'base' }));
  let opts = '<option value="">Все жанры</option>';
  if (hasFav) opts += '<option value="__FAV__">★ Избранное</option>';
  sorted.forEach(g => { opts += `<option value="${escapeHtml(g)}">${escapeHtml(g)}</option>`; });
  sel.innerHTML = opts;
  if ([...sel.options].some(o => o.value === prev)) sel.value = prev;
  else sel.value = '';
}

let radioExpandedIdx = -1;
let radioLogoMenuOpen = false;
let radioLogoMsg = '';
function toggleRadioMenu(ev, idx) {
  if (ev) ev.stopPropagation();
  if (radioExpandedIdx === idx) {
    radioExpandedIdx = -1;
    radioLogoMenuOpen = false;
    radioLogoMsg = '';
  } else {
    radioExpandedIdx = idx;
    radioLogoMenuOpen = false;
    radioLogoMsg = '';
  }
  renderRadioList(true);
}
function toggleRadioLogoSub(ev) {
  if (ev) ev.stopPropagation();
  radioLogoMenuOpen = !radioLogoMenuOpen;
  radioLogoMsg = '';
  renderRadioList(true);
}
function moveStationKeepOpen(idx, dir) {
  const target = idx + dir;
  if (target < 0 || target >= radioCache.length) return;
  radioExpandedIdx = target;
  moveStation(idx, dir);
}
function confirmDelStation(idx) {
  const st = radioCache[idx];
  const nm = st ? st.name : ('#' + (idx + 1));
  if (!confirm(`Удалить радиостанцию «${nm}»?`)) return;
  radioExpandedIdx = -1;
  radioLogoMenuOpen = false;
  delStation(idx);
}

function renderRadioList(force) {
  const q = ($('radioFilterInput').value || '').trim().toLowerCase();
  const gf = $('radioGenreFilter') ? $('radioGenreFilter').value : '';
  const sig = JSON.stringify([q, gf, radioStandby, activeMode === 'radio' ? radioCurrent : -1, radioExpandedIdx, radioLogoMenuOpen, radioLogoMsg, radioCache]);
  if (!force && sig === lastRadioSig) return;
  lastRadioSig = sig;

  const list = $('stationList');
  let shown = 0;
  let html = '';
  const canSort = (!q && !gf);
  radioCache.forEach((st, idx) => {
    if (gf === '__FAV__' && !st.fav) return;
    if (gf && gf !== '__FAV__' && (st.genre || '').toLowerCase() !== gf.toLowerCase()) return;
    if (q && !(st.name || '').toLowerCase().includes(q) && !(st.genre || '').toLowerCase().includes(q)) return;
    shown++;
    const isPlaying = (!radioStandby && activeMode === 'radio' && idx === radioCurrent);
    const active = isPlaying ? '<span class="active-badge">●</span>' : '';
    const isFav = !!st.fav;
    const isOpen = (radioExpandedIdx === idx);
    const gSub = st.genre
      ? `<span style="display:inline-block;padding:1px 6px;border-radius:5px;background:#1a3152;color:#7dd3fc;font-size:0.7rem;font-weight:600;">${escapeHtml(st.genre)}</span>`
      : '';
    const logoImg = st.logo
      ? `<img src="/api/station/logo?h=${escapeHtml(st.logo)}&v=${lastStationsVer}_${logoCacheBust}" loading="lazy" decoding="async" alt="" style="width:32px;height:32px;border-radius:7px;object-fit:cover;flex-shrink:0;background:#0b1424;border:1px solid #22385c;" onerror="this.style.display='none'">`
      : '';
    const rowStyle = isPlaying
      ? 'padding:7px 6px 7px 8px; min-height:44px; border-left:3px solid #38bdf8; background:rgba(56,189,248,0.08); border-radius:8px; margin:2px 0;'
      : 'padding:7px 2px; min-height:44px;';
    html += `
      <div class="station-item" style="${rowStyle}${isOpen ? ' border-bottom:none;' : ''}">
        <div onclick="playStation(${idx})" style="display:flex; align-items:center; gap:8px; flex:1; min-width:0; cursor:pointer;">
          ${logoImg}
          <div class="st-info">
            <div class="st-name" style="font-size:0.9rem;">${idx + 1}. ${escapeHtml(st.name)}${active}</div>
            ${gSub ? `<div style="margin-top:2px;">${gSub}</div>` : ''}
          </div>
        </div>
        <div class="st-actions" style="gap:5px;">
          <button class="fav ${isFav ? 'on' : ''}" style="padding:0; width:34px; min-height:34px; font-size:0.9rem;" title="${isFav ? 'Убрать из избранного' : 'В избранное'}" onclick="toggleFavStation(${idx}, ${isFav ? 0 : 1})">${isFav ? '★' : '☆'}</button>
          <button class="sec-btn" style="padding:0; width:34px; min-height:34px; font-size:1.05rem; ${isOpen ? 'background:#274470;color:#7dd3fc;' : ''}" title="Действия со станцией" onclick="toggleRadioMenu(event, ${idx})">⋮</button>
        </div>
      </div>`;
    if (isOpen) {
      html += `
      <div style="padding:6px 8px 8px; margin-bottom:5px; background:#0d1a2e; border:1px solid #22385c; border-radius:9px;">
        <div class="st-url" style="margin-bottom:6px; font-size:0.73rem;">${escapeHtml(st.url)}</div>
        <div style="display:flex; gap:5px; flex-wrap:nowrap; align-items:center;">
          ${canSort ? `<button class="sec-btn" style="padding:0; width:36px; min-height:32px; font-size:0.82rem; flex-shrink:0;" title="Переместить выше" ${idx === 0 ? 'disabled' : ''} onclick="moveStationKeepOpen(${idx}, -1)">▲</button><button class="sec-btn" style="padding:0; width:36px; min-height:32px; font-size:0.82rem; flex-shrink:0;" title="Переместить ниже" ${idx === radioCache.length - 1 ? 'disabled' : ''} onclick="moveStationKeepOpen(${idx}, 1)">▼</button>` : ''}
          <button class="sec-btn" style="flex:1; min-width:0; padding:4px 6px; min-height:32px; font-size:0.77rem; white-space:nowrap;" onclick="openGenrePicker(event, ${idx})">🏷 Жанр</button>
          <button class="sec-btn" style="flex:1; min-width:0; padding:4px 6px; min-height:32px; font-size:0.77rem; white-space:nowrap; ${radioLogoMenuOpen ? 'background:#274470;color:#7dd3fc;' : ''}" onclick="toggleRadioLogoSub(event)">🖼 Лого</button>
          <button class="del" style="padding:0; width:36px; min-height:32px; font-size:0.86rem; flex-shrink:0;" title="Удалить станцию" onclick="confirmDelStation(${idx})">✕</button>
        </div>
        ${radioLogoMenuOpen ? `
        <div style="display:flex; gap:5px; margin-top:6px; padding-top:6px; border-top:1px solid #1d3252;">
          <button class="sec-btn" style="flex:1; padding:5px 6px; min-height:32px; font-size:0.76rem; white-space:nowrap;" onclick="pickStationLogoFile(${idx})">📂 Файл</button>
          <button class="ok" style="flex:1; padding:5px 6px; min-height:32px; font-size:0.76rem; white-space:nowrap;" onclick="searchStationLogoBtn(${idx})">🔍 Найти</button>
          <button class="del" style="padding:5px 9px; min-height:32px; font-size:0.76rem; white-space:nowrap;" ${st.logo ? '' : 'disabled'} onclick="deleteStationLogoBtn(${idx})">🗑 Убрать</button>
        </div>` : ''}
        ${radioLogoMsg ? `<div style="margin-top:5px; font-size:0.76rem; color:#bae6fd;">${escapeHtml(radioLogoMsg)}</div>` : ''}
      </div>`;
    }
  });
  $('stCount').textContent = (gf || q) ? `${shown} / ${radioCache.length}` : radioCache.length;
  list.innerHTML = html || '<div class="st-url">Станции не найдены</div>';
}

function renderBreadcrumbs(elId, relPath, rootTitle, fnName) {
  const el = $(elId);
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
  const q = $('mrSearchInput').value.trim();
  const listEl = $('mrBrowserList');
  try {
    const url = `/api/mr/dir?offset=${mrPageOffset}&limit=${PAGE_SIZE}&q=${encodeURIComponent(q)}`;
    const res = await fetch(url);
    const d = await res.json();
    if (d.busy) {
      listEl.innerHTML = '<div class="st-url">Открытие папки...</div>';
      return;
    }

    renderBreadcrumbs('mrBreadcrumbs', d.relPath || '', d.rootTitle || 'Корень', 'mrCd');
    $('mrUpBtn').disabled = (!!d.atRoot && !d.inFavs);
    $('mrPlayDirBtn').disabled = !(d.totalTracks > 0);
    const shufBtn = $('mrPlayShufBtn');
    shufBtn.disabled = !(d.totalTracks > 0 || d.totalFolders > 0);
    shufBtn.textContent = (d.totalFolders > 0) ? '🔀 Случайно (все)' : '🔀 Играть случайно';
    $('mrJumpBtn').style.display = (d.isPlayingDir && d.totalTracks > PAGE_SIZE) ? 'inline-block' : 'none';

    const folders = d.folders || [];
    const tracks  = d.tracks  || [];
    mrMatchedTracks = d.matchedTracks || 0;
    $('mrDirStats').textContent = d.inFavs
      ? `Избранное: ${d.totalTracks || 0}`
      : `Папок: ${d.totalFolders || 0} · Треков: ${d.totalTracks || 0}`;

    const pagerEl = $('mrPager');
    if (mrMatchedTracks > PAGE_SIZE) {
      pagerEl.style.display = 'flex';
      const from = d.offset + 1, to = d.offset + tracks.length;
      $('mrPagerInfo').textContent = `${from}–${to} из ${mrMatchedTracks}`;
      $('mrPrevPage').disabled = (mrPageOffset <= 0);
      $('mrNextPage').disabled = (to >= mrMatchedTracks);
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
        const active = (!mrLastStandby && activeMode === 'mailru' && d.isPlayingDir && tr.idx === mrLastCurrent) ? '<span class="active-badge">●</span>' : '';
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
    listEl.innerHTML = html || (d.inFavs ? '<div class="st-url">Избранное пусто</div>' : '<div class="st-url">В этой папке нет папок и аудиофайлов</div>');
  } catch (e) {}
}

function onMrSearchInput() { clearTimeout(mrSearchTimer); mrSearchTimer = setTimeout(() => { mrPageOffset = 0; fetchMrDir(); }, 240); }
function clearMrSearch() { const el = $('mrSearchInput'); if (!el.value) return; el.value = ''; mrPageOffset = 0; fetchMrDir(); }
function mrStepPage(dir) { const n = mrPageOffset + dir * PAGE_SIZE; if (n < 0) mrPageOffset = 0; else if (n < mrMatchedTracks) mrPageOffset = n; fetchMrDir(); }
function mrJumpCurrent() { $('mrSearchInput').value = ''; mrPageOffset = Math.max(0, Math.floor(Math.max(0, mrLastCurrent) / PAGE_SIZE) * PAGE_SIZE); fetchMrDir(); }

// --- microSD / USB Winamp File Manager ---
async function fetchSdDir() {
  const q = $('sdSearchInput').value.trim();
  const listEl = $('sdBrowserList');
  const localLabel = localIsUsb ? 'USB' : 'microSD';
  if (activeMode !== 'mp3') {
    renderBreadcrumbs('sdBreadcrumbs', '', localLabel, 'sdCd');
    listEl.innerHTML = `<div class="st-url" style="padding:10px 4px;">Сейчас активен другой источник. Нажмите <button class="activate-src-btn" style="display:inline-block;margin-left:6px;" onclick="activateSource('mp3')">▶ Включить SD / USB</button></div>`;
    $('sdUpBtn').disabled = true;
    $('sdPlayDirBtn').disabled = true;
    $('sdPlayShufBtn').disabled = true;
    $('sdJumpBtn').style.display = 'none';
    return;
  }
  try {
    const url = `/api/mp3/dir?offset=${sdPageOffset}&limit=${PAGE_SIZE}&q=${encodeURIComponent(q)}`;
    const res = await fetch(url);
    const d = await res.json();
    if (!d.sdOk) {
      listEl.innerHTML = `<div class="st-url">${localIsUsb ? 'USB-флешка' : 'microSD карта'} не обнаружена</div>`;
      $('sdUpBtn').disabled = true;
      $('sdPlayDirBtn').disabled = true;
      $('sdPlayShufBtn').disabled = true;
      return;
    }

    renderBreadcrumbs('sdBreadcrumbs', d.relPath || '', localLabel, 'sdCd');
    $('sdUpBtn').disabled = (!!d.atRoot && !d.inFavs);
    $('sdPlayDirBtn').disabled = !(d.totalTracks > 0);
    const shufBtn = $('sdPlayShufBtn');
    shufBtn.disabled = !(d.totalTracks > 0 || d.totalFolders > 0);
    shufBtn.textContent = (d.totalFolders > 0) ? '🔀 Случайно (все)' : '🔀 Играть случайно';
    $('sdJumpBtn').style.display = (d.isPlayingDir && d.totalTracks > PAGE_SIZE) ? 'inline-block' : 'none';

    const folders = d.folders || [];
    const tracks  = d.tracks  || [];
    sdMatchedTracks = d.matchedTracks || 0;

    const pagerEl = $('sdPager');
    if (sdMatchedTracks > PAGE_SIZE) {
      pagerEl.style.display = 'flex';
      const from = d.offset + 1, to = d.offset + tracks.length;
      $('sdPagerInfo').textContent = `${from}–${to} из ${sdMatchedTracks}`;
      $('sdPrevPage').disabled = (sdPageOffset <= 0);
      $('sdNextPage').disabled = (to >= sdMatchedTracks);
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
        const active = (!sdLastStandby && (activeMode === 'mp3' || activeMode === 'usb') && d.isPlayingDir && tr.idx === sdLastCurrent) ? '<span class="active-badge">●</span>' : '';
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
    listEl.innerHTML = html || (d.inFavs ? '<div class="st-url">Избранное пусто</div>' : '<div class="st-url">В этой папке нет папок и аудиофайлов</div>');
  } catch (e) {}
}

function onSdSearchInput() { clearTimeout(sdSearchTimer); sdSearchTimer = setTimeout(() => { sdPageOffset = 0; fetchSdDir(); }, 220); }
function clearSdSearch() { const el = $('sdSearchInput'); if (!el.value) return; el.value = ''; sdPageOffset = 0; fetchSdDir(); }
function sdStepPage(dir) { const n = sdPageOffset + dir * PAGE_SIZE; if (n < 0) sdPageOffset = 0; else if (n < sdMatchedTracks) sdPageOffset = n; fetchSdDir(); }
function sdJumpCurrent() { $('sdSearchInput').value = ''; sdPageOffset = Math.max(0, Math.floor(Math.max(0, sdLastCurrent) / PAGE_SIZE) * PAGE_SIZE); fetchSdDir(); }

function setPauseBtnState(btnId, paused) {
  const btn = $(btnId);
  if (!btn) return;
  btn.classList.toggle('is-paused', !!paused);
  btn.title = paused ? 'Воспроизведение' : 'Пауза';
  btn.innerHTML = paused ? SVG_PLAY : SVG_PAUSE;
}

function scheduleNextPoll(delay) {
  if (pollTimer) clearTimeout(pollTimer);
  if (document.hidden) return;
  const effDelay = window._tvActive ? Math.max(delay || 3000, 8000) : (delay || 3000);
  pollTimer = setTimeout(fetchState, effDelay);
}

document.addEventListener('visibilitychange', () => {
  if (document.hidden) {
    if (pollTimer) { clearTimeout(pollTimer); pollTimer = null; }
  } else {
    fetchState();
  }
});

async function fetchState() {
  if (stateInFlight) return;
  stateInFlight = true;
  if (pollTimer) { clearTimeout(pollTimer); pollTimer = null; }

  const ctrl = (typeof AbortController !== 'undefined') ? new AbortController() : null;
  const abortTimer = ctrl ? setTimeout(() => ctrl.abort(), 4500) : null;

  try {
    const res = await fetch('/api/state', ctrl ? { signal: ctrl.signal } : undefined);
    const data = await res.json();

    activeMode = data.mode || 'radio';
    if (!modeInitialized) {
      viewMode = activeMode;
      modeInitialized = true;
    }

    const vRadio   = (viewMode === 'radio');
    const vYandex  = (viewMode === 'yandex');
    const vMailru  = (viewMode === 'mailru');
    const vMp3     = (viewMode === 'mp3');
    const vPodcast = (viewMode === 'podcast');
    const vBook    = (viewMode === 'book');
    const vLbook   = (viewMode === 'lbook');
    const vStaroe  = (viewMode === 'staroe');
    const vTorrent = (viewMode === 'torrent');
    const vMds     = (viewMode === 'mds');
    const vLocal   = vMp3;
    localIsUsb = (data.localMedia === 'usb');

    const tabMap = [
      ['tabRadio', 'radio', 'active'],
      ['tabYandex', 'yandex', 'active-ym'],
      ['tabMailru', 'mailru', 'active-mr'],
      ['tabMp3', 'mp3', 'active-wa'],
      ['tabPodcast', 'podcast', 'active'],
      ['tabBook', 'book', 'active'],
      ['tabLbook', 'lbook', 'active'],
      ['tabStaroe', 'staroe', 'active-ym'],
      ['tabTorrent', 'torrent', 'active'],
      ['tabMds', 'mds', 'active'],
      ['tabTv', 'tv', 'active'],
      ['tabVideo', 'video', 'active-ym']
    ];
    const specialView = settingsView || pinsView;
    tabMap.forEach(([id, modeKey, activeCls]) => {
      const btn = $(id);
      if (!btn) return;
      const cls = [];
      if (!specialView && viewMode === modeKey) cls.push(activeCls);
      if (!data.standby && activeMode === modeKey) cls.push('is-playing');
      btn.className = cls.join(' ');
    });
    $('tabSettings').className = settingsView ? 'active' : '';
    $('settingsPanel').style.display = settingsView ? 'block' : 'none';
    if ($('tabPins')) $('tabPins').className = pinsView ? 'active' : '';
    if ($('pinsPanel')) $('pinsPanel').style.display = pinsView ? 'block' : 'none';

    const hdr = data.standby ? 'Ждущий режим'
      : (activeMode === 'yandex' ? 'Яндекс Музыка'
      : (activeMode === 'mailru' ? 'Облако Mail.ru'
      : (activeMode === 'podcast' ? 'Подкасты'
      : (activeMode === 'book' ? 'Книга в ухе'
      : (activeMode === 'lbook' ? 'Аудиокниги'
      : (activeMode === 'staroe' ? 'Старое Радио'
      : (activeMode === 'torrent' ? 'Торрент'
      : (activeMode === 'mds' ? 'Модель для сборки'
      : (activeMode === 'mp3' ? (localIsUsb ? 'Музыка (USB)' : 'Музыка (microSD)') : 'Wi-Fi Радио')))))))));
    $('modeHeader').textContent = hdr;
    if (data.fwVersion && $('fwVerBadge')) $('fwVerBadge').textContent = data.fwVersion + ' ▼';
    if ($('ghUpdateBanner')) {
      const showBan = (data.ghCheckEn !== false) && !!data.ghUpdateAvail && !data.ghOtaRunning;
      $('ghUpdateBanner').style.display = showBan ? 'flex' : 'none';
      if (showBan && $('ghUpdateBannerText')) {
        $('ghUpdateBannerText').textContent = '🚀 Доступна новая прошивка ' + (data.ghLatestVer || '') + '!';
      }
    }
    if ($('ghOtaStatus') && data.ghCheckMsg) $('ghOtaStatus').textContent = data.ghCheckMsg;
    if ($('ghOtaInstallBtn')) {
      $('ghOtaInstallBtn').style.display = (data.ghUpdateAvail && !data.ghOtaRunning) ? 'inline-flex' : 'none';
      if (data.ghLatestVer) $('ghOtaInstallBtn').textContent = '⬇ Установить ' + data.ghLatestVer;
    }
    if ($('ghOtaProgWrap')) {
      $('ghOtaProgWrap').style.display = data.ghOtaRunning ? 'block' : 'none';
      if (data.ghOtaRunning && $('ghOtaProgFill')) $('ghOtaProgFill').style.width = (data.ghOtaPct || 0) + '%';
    }
    if ($('ghCheckChk') && document.activeElement !== $('ghCheckChk') && data.ghCheckEn !== undefined) {
      $('ghCheckChk').checked = !!data.ghCheckEn;
    }
    if ($('autoOtaChk') && document.activeElement !== $('autoOtaChk') && data.ghAutoUpdate !== undefined) {
      $('autoOtaChk').checked = !!data.ghAutoUpdate;
    }
    if ($('prebufPct') && document.activeElement !== $('prebufPct') && data.prebufPct !== undefined) {
      $('prebufPct').value = String(data.prebufPct);
    }

    $('jumpActiveBtn').style.display = (!data.standby && (specialView || viewMode !== activeMode)) ? 'inline-block' : 'none';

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
    $('weatherBadge').textContent = wIcon + ' ' + data.city + ': ' + (data.weatherOk ? data.temp : '--°C');
    if (!cityEdited && document.activeElement !== $('cityInput')) {
      $('cityInput').value = data.city || '';
      if ($('weatherLatIn') && document.activeElement !== $('weatherLatIn') && data.weatherLat !== undefined) $('weatherLatIn').value = Number(data.weatherLat).toFixed(4);
      if ($('weatherLonIn') && document.activeElement !== $('weatherLonIn') && data.weatherLon !== undefined) $('weatherLonIn').value = Number(data.weatherLon).toFixed(4);
      if ($('weatherProv') && document.activeElement !== $('weatherProv') && data.weatherProv !== undefined) {
        $('weatherProv').value = String(data.weatherProv);
        onWeatherProvChange();
      }
      if ($('weatherSensorIn') && document.activeElement !== $('weatherSensorIn')) $('weatherSensorIn').value = data.weatherSensor ? String(data.weatherSensor) : '';
      if ($('weatherMqttIn') && document.activeElement !== $('weatherMqttIn')) $('weatherMqttIn').value = data.weatherMqttTopic || '';
      if ($('weatherKeyIn') && document.activeElement !== $('weatherKeyIn')) {
        $('weatherKeyIn').placeholder = data.weatherHasKey ? '•••••••• (ключ сохранён)' : 'API-ключ (Narodmon / OpenWeatherMap)';
      }
    }
    if ($('weatherLiveInfo')) {
      if (data.weatherOk) {
        const parts = [(data.city ? data.city + ': ' : '') + (data.temp || '--')];
        if (data.weatherPres > 0) parts.push(data.weatherPres + ' мм');
        if (data.weatherHum >= 0) parts.push(data.weatherHum + '%');
        if (data.weatherWind >= 0) parts.push(Math.round(data.weatherWind) + ' м/с');
        $('weatherLiveInfo').textContent = '🌤 ' + parts.join(' · ');
        if ($('weatherSummaryBadge')) $('weatherSummaryBadge').textContent = data.temp || '▼';
      } else {
        $('weatherLiveInfo').textContent = '🌤 Погода: ожидание обновления...';
      }
    }

    $('stName').textContent = data.standby ? 'ЖДУЩИЙ РЕЖИМ' : data.station;
    $('trackTitle').textContent = data.standby ? 'Воспроизведение остановлено' : (data.title || '—');
    $('streamMeta').textContent = data.standby ? '' : (data.meta || '');

    if (!volDragging && document.activeElement !== $('volSlider')) {
      $('volVal').textContent = Math.round(data.volume * 100 / 21);
      $('volSlider').value = data.volume;
    }

    if (document.activeElement !== $('dropEqBass')) {
      $('dropEqBass').value = data.eqBass ?? 0;
    }
    if (document.activeElement !== $('dropEqTreble')) {
      $('dropEqTreble').value = data.eqTreble ?? 0;
    }
    if (document.activeElement !== $('dropEqLoud')) {
      $('dropEqLoud').value = data.eqLoud ?? 0;
    }
    if ($('dropEqBal') && document.activeElement !== $('dropEqBal')) {
      $('dropEqBal').value = data.eqBal ?? 0;
    }
    if ($('dropEqNorm') && document.activeElement !== $('dropEqNorm')) {
      $('dropEqNorm').checked = !!data.eqNorm;
    }
    updateEqLabels();

    const settingFields = [
      ['srcRadio','srcRadio'],['srcYandex','srcYandex'],['srcMailru','srcMailru'],['srcSd','srcSd'],['srcUsb','srcUsb'],['srcBook','srcBook'],['srcLbook','srcLbook'],
      ['dimEnabled','screenDimEnabled'],['saverEnabled','screensaverEnabled'],['autoEnabled','autoOffEnabled']
    ];
    settingFields.forEach(([id,key]) => { const el = $(id); if (document.activeElement !== el) el.checked = !!data[key]; });

    const skinFields = [['skinRadio','skinRadio'],['skinYandex','skinYandex'],['skinMailru','skinMailru'],['skinSd','skinSd'],['skinUsb','skinUsb'],['skinBook','skinBook'],['skinLbook','skinLbook'],['skinStaroe','skinStaroe'],['skinTorrent','skinTorrent'],['skinMds','skinMds']];
    skinFields.forEach(([id,key]) => {
      const el = $(id);
      if (!el || document.activeElement === el) return;
      let v = String(data[key] ?? (id === 'skinStaroe' ? 23 : 0));
      if (id === 'skinUsb' && v !== '30' && v !== '31' && v !== '32' && v !== '23' && v !== '24' && v !== '25' && v !== '255') v = '30';
      el.value = v;
    });
    if ($('srcStaroe') && document.activeElement !== $('srcStaroe') && data.srcStaroe !== undefined) {
      $('srcStaroe').checked = !!data.srcStaroe;
    }
    if ($('srcTorrent') && document.activeElement !== $('srcTorrent') && data.srcTorrent !== undefined) {
      $('srcTorrent').checked = !!data.srcTorrent;
    }
    if ($('srcMds') && document.activeElement !== $('srcMds') && data.srcMds !== undefined) {
      $('srcMds').checked = !!data.srcMds;
    }
    syncSourceTabsVisibility(data);
    if ($('menuStyle') && document.activeElement !== $('menuStyle') && data.menuStyle !== undefined) {
      $('menuStyle').value = String(data.menuStyle);
    }
    if ($('tftRotate180') && data.tftRotate180 !== undefined) $('tftRotate180').checked = !!data.tftRotate180;
    if ($('tftInvert') && data.tftInvert !== undefined) $('tftInvert').checked = !!data.tftInvert;
    if ($('tzInfo') && data.tzInfo && document.activeElement !== $('tzInfo') && document.activeElement !== $('tzPreset')) {
      $('tzInfo').value = data.tzInfo;
      const sel = $('tzPreset');
      if (sel) {
        const found = Array.from(sel.options).some(o => o.value === data.tzInfo);
        sel.value = found ? data.tzInfo : '__custom__';
        if ($('tzCustomRow')) $('tzCustomRow').style.display = found ? 'none' : 'flex';
      }
    }
    if ($('alarmRingBanner')) $('alarmRingBanner').style.display = data.alarmRinging ? 'flex' : 'none';
    if ($('nextAlarmBadge')) $('nextAlarmBadge').textContent = data.nextAlarm ? `${data.nextAlarm} ▼` : '▼';
    if ($('mqttStatusBadge')) {
      const mText = !data.mqttEnabled ? 'выкл' : (data.mqttConnected ? '● онлайн' : '○ нет связи');
      $('mqttStatusBadge').textContent = `${mText} ▼`;
      $('mqttStatusBadge').style.color = !data.mqttEnabled ? '' : (data.mqttConnected ? '#4ade80' : '#fbbf24');
    }
    if ($('recBtn')) {
      const canRec = !data.standby && activeMode === 'radio' && !!data.sdMounted;
      $('recBtn').style.display = canRec ? 'inline-flex' : 'none';
      if (canRec) {
        if (data.recActive) {
          const mb = (data.recKB >= 1024) ? ((data.recKB / 1024).toFixed(1) + ' МБ') : (data.recKB + ' КБ');
          $('recBtn').textContent = `⏹ ${fmtSec(data.recSec || 0)} · ${mb}`;
          $('recBtn').style.background = '#dc2626';
          $('recBtn').style.borderColor = '#f87171';
          $('recBtn').style.color = '#ffffff';
          $('recBtn').title = 'Остановить запись: /Records/' + (data.recFile || '');
        } else {
          $('recBtn').textContent = '⏺ REC';
          $('recBtn').style.background = '#1a3152';
          $('recBtn').style.borderColor = '#2e5284';
          $('recBtn').style.color = '#cbd5e1';
          $('recBtn').title = 'Записать эфир на microSD в /Records/';
        }
      }
    }
    if ($('sysChipTemp') && data.chipTemp !== undefined) $('sysChipTemp').textContent = `${Number(data.chipTemp).toFixed(1)} °C`;
    if ($('sysCpuLoad') && data.cpu0 !== undefined) $('sysCpuLoad').textContent = `Core0: ${data.cpu0}% · Core1: ${data.cpu1}%`;
    if ($('sysDram') && data.freeDram !== undefined) {
      const f = Math.round(data.freeDram / 1024), t = Math.round((data.totalDram || 327680) / 1024);
      $('sysDram').textContent = `${f} / ${t} КБ`;
    }
    if ($('sysPsram') && data.freePsram !== undefined) {
      const f = Math.round(data.freePsram / 1024), t = Math.round((data.totalPsram || 8388608) / 1024);
      $('sysPsram').textContent = `${f} / ${t} КБ`;
    }
    if ($('sysUptime') && data.uptimeSec !== undefined) {
      const u = Number(data.uptimeSec) || 0;
      const d = Math.floor(u / 86400), h = Math.floor((u % 86400) / 3600), m = Math.floor((u % 3600) / 60), s = u % 60;
      $('sysUptime').textContent = (d > 0 ? `${d}д ` : '') + `${String(h).padStart(2,'0')}:${String(m).padStart(2,'0')}:${String(s).padStart(2,'0')}`;
    }
    if ($('sysRssi') && data.rssi !== undefined) $('sysRssi').textContent = `${data.rssi} dBm`;
    if ($('sysAudioBuf')) {
      const bf = Number(data.audioBufFill || 0), bfr = Number(data.audioBufFree || 0), bt = bf + bfr;
      $('sysAudioBuf').textContent = bt > 0 ? `${Math.round(bf / 1024)} / ${Math.round(bt / 1024)} КБ (${Math.round(bf * 100 / bt)}%)` : '--';
    }

    const ssEl = $('ssGlobal');
    if (document.activeElement !== ssEl) {
      ssEl.value = String(data.ssGlobal ?? data.ssRadio ?? 11);
    }

    updateDimControls();
    if (document.activeElement !== $('dimSeconds')) $('dimSeconds').value = String(data.screenDimSeconds || 30);
    if (document.activeElement !== $('saverSeconds')) $('saverSeconds').value = String(data.screensaverSeconds || 10);
    if (document.activeElement !== $('autoMinutes')) $('autoMinutes').value = data.autoOffMinutes || 30;
    $('autoMinutesVal').textContent = (data.autoOffMinutes || 30) + ' мин';
    if ($('brightPct') && data.brightPct !== undefined && document.activeElement !== $('brightPct')) {
      $('brightPct').value = data.brightPct;
      if ($('brightPctVal')) $('brightPctVal').textContent = data.brightPct + '%';
    }

    const advEl = $('advFolder');
    if (document.activeElement !== advEl) advEl.checked = !!data.advFolder;

    const pwrBtn = $('pwrBtn');
    pwrBtn.classList.toggle('is-standby', !!data.standby);
    pwrBtn.title = data.standby ? 'Включить радио' : 'Ждущий режим (Сон)';
    const cfBtn = $('curFavBtn');
    cfBtn.className = data.curFav ? 'fav on' : 'fav';
    cfBtn.title = data.curFav ? 'Убрать из избранного' : 'Добавить в избранное';
    cfBtn.innerHTML = data.curFav
      ? '<svg viewBox="0 0 24 24"><path d="M12 17.27 18.18 21l-1.64-7.03L22 9.24l-7.19-.61L12 2 9.19 8.63 2 9.24l5.46 4.73L5.82 21z"/></svg>'
      : '<svg viewBox="0 0 24 24"><path d="M22 9.24l-7.19-.62L12 2 9.19 8.63 2 9.24l5.46 4.73L5.82 21 12 17.27 18.18 21l-1.63-7.03L22 9.24zM12 15.4l-3.76 2.27 1-4.28-3.32-2.88 4.38-.38L12 6.1l1.71 4.04 4.38.38-3.32 2.88 1 4.28L12 15.4z"/></svg>';
    cfBtn.disabled = !!data.standby;

    const ampBtn = $('ampBtn');
    if (data.ampEnabled) {
      ampBtn.style.display = 'inline-flex';
      ampBtn.className = data.ampOn ? 'play' : 'sec-btn';
      ampBtn.title = data.ampOn ? 'Усилитель: ВКЛ' : 'Усилитель: ВЫКЛ';
      ampBtn.innerHTML = '<svg viewBox="0 0 24 24"><path d="M7 2v11h3v9l7-12h-4l4-8z"/></svg>';
      ampBtn.disabled = !!data.standby;
    } else {
      ampBtn.style.display = 'none';
    }

    const aYandex  = (activeMode === 'yandex');
    const aMailru  = (activeMode === 'mailru');
    const aLocal   = (activeMode === 'mp3');
    const aPodcast = (activeMode === 'podcast');
    const aBook    = (activeMode === 'book');
    const aLbook   = (activeMode === 'lbook');
    const aStaroe  = (activeMode === 'staroe');
    const aTorrent = (activeMode === 'torrent');
    $('ymControls').className     = (!specialView && !data.standby && aYandex)  ? 'ctrl-bar show' : 'ctrl-bar';
    $('mrControls').className     = (!specialView && !data.standby && aMailru)  ? 'ctrl-bar show' : 'ctrl-bar';
    $('mp3Controls').className    = (!specialView && !data.standby && aLocal)   ? 'ctrl-bar show' : 'ctrl-bar';
    $('podControls').className    = (!specialView && !data.standby && aPodcast) ? 'ctrl-bar show' : 'ctrl-bar';
    $('bookControls').className   = (!specialView && !data.standby && aBook)    ? 'ctrl-bar show' : 'ctrl-bar';
    $('lbookControls').className  = (!specialView && !data.standby && aLbook)   ? 'ctrl-bar show' : 'ctrl-bar';
    $('staroeControls').className = (!specialView && !data.standby && aStaroe)  ? 'ctrl-bar show' : 'ctrl-bar';
    $('torrControls').className   = (!specialView && !data.standby && aTorrent) ? 'ctrl-bar show' : 'ctrl-bar';
    if ($('mdsControls')) $('mdsControls').className = (!specialView && !data.standby && activeMode === 'mds') ? 'ctrl-bar show' : 'ctrl-bar';

    $('localRescanBtn').title = localIsUsb ? 'Пересканировать USB' : 'Пересканировать microSD';
    $('localRescanBtn').innerHTML =
      '<svg viewBox="0 0 24 24"><path d="M17.65 6.35A7.95 7.95 0 0 0 12 4a8 8 0 1 0 7.45 11h-2.08A6 6 0 1 1 12 6c1.66 0 3.14.69 4.22 1.78L13 11h7V4l-2.35 2.35z"/></svg>';

    setPauseBtnState('ymPauseBtn', data.paused);
    setPauseBtnState('mrPauseBtn', data.paused);
    setPauseBtnState('mp3PauseBtn', data.paused);
    setPauseBtnState('podPlayBtn', data.paused);
    setPauseBtnState('bookPlayBtn', data.paused);
    setPauseBtnState('lbookPlayBtn', data.paused);
    setPauseBtnState('staroePauseBtn', data.paused);
    setPauseBtnState('torrPauseBtn', data.paused);
    if ($('mdsPauseBtn')) setPauseBtnState('mdsPauseBtn', data.paused);
    $('mrShufBtn').className  = 'ctrl-shuf' + (data.mrShuffle ? ' on' : '');
    $('mp3ShufBtn').className = 'ctrl-shuf' + (data.sdShuffle ? ' on-wa' : '');

    $('radioListCard').style.display      = (!specialView && vRadio)   ? 'block' : 'none';
    $('radioAddCardBottom').style.display = (!specialView && vRadio)   ? 'block' : 'none';
    $('ymSourcesCard').style.display      = (!specialView && vYandex)  ? 'block' : 'none';
    $('ymQueueCard').style.display        = (!specialView && vYandex)  ? 'block' : 'none';
    $('mrListCard').style.display         = (!specialView && vMailru)  ? 'block' : 'none';
    $('mp3ListCard').style.display        = (!specialView && vLocal)   ? 'block' : 'none';
    $('podCard').style.display            = (!specialView && vPodcast) ? 'block' : 'none';
    $('bookCard').style.display           = (!specialView && vBook)    ? 'block' : 'none';
    $('lbookCard').style.display          = (!specialView && vLbook)   ? 'block' : 'none';
    if ($('staroeCard')) $('staroeCard').style.display = (!specialView && vStaroe) ? 'block' : 'none';
    if ($('torrentCard')) $('torrentCard').style.display = (!specialView && vTorrent) ? 'block' : 'none';
    if ($('mdsCard')) $('mdsCard').style.display = (!specialView && vMds) ? 'block' : 'none';
    if ($('tvCard')) $('tvCard').style.display = (!specialView && viewMode === 'tv') ? 'block' : 'none';
    if ($('videoCard')) $('videoCard').style.display = (!specialView && viewMode === 'video') ? 'block' : 'none';
    if (!specialView && viewMode === 'tv') loadTvList();
    if (!specialView && viewMode === 'video') { loadTvList(); loadTvVideos(false); }

    $('btnActivateRadio').style.display = (data.standby || activeMode !== 'radio')   ? 'inline-block' : 'none';
    $('btnActivateYm').style.display    = (data.standby || activeMode !== 'yandex')  ? 'inline-block' : 'none';
    $('btnActivateMr').style.display    = (data.standby || activeMode !== 'mailru')  ? 'inline-block' : 'none';
    $('btnActivatePod').style.display   = (data.standby || activeMode !== 'podcast') ? 'inline-block' : 'none';
    $('btnActivateBook').style.display  = (data.standby || activeMode !== 'book')    ? 'inline-block' : 'none';
    $('btnActivateLbook').style.display = (data.standby || activeMode !== 'lbook')   ? 'inline-block' : 'none';
    if ($('btnActivateStaroe')) $('btnActivateStaroe').style.display = (data.standby || activeMode !== 'staroe') ? 'inline-block' : 'none';
    if ($('btnActivateTorrent')) $('btnActivateTorrent').style.display = (data.standby || activeMode !== 'torrent') ? 'inline-block' : 'none';
    if ($('btnActivateMds')) $('btnActivateMds').style.display = (data.standby || activeMode !== 'mds') ? 'inline-block' : 'none';
    if (vMds && !specialView) {
      const mShowProg = (activeMode === 'mds' && !!data.mdsIsArch && (data.mdsDuration || 0) > 0);
      if ($('mdsProgWrap')) $('mdsProgWrap').style.display = mShowProg ? 'block' : 'none';
      if (mShowProg) {
        const el = data.mdsElapsed || 0, dur = data.mdsDuration || 1;
        const pct = Math.min(100, Math.max(0, (el * 100) / dur));
        if ($('mdsProgFill')) $('mdsProgFill').style.width = pct.toFixed(1) + '%';
        if ($('mdsTimeCur')) $('mdsTimeCur').textContent = fmtTime(el);
        if ($('mdsTimeDur')) $('mdsTimeDur').textContent = fmtTime(dur);
      }
      if ($('mdsDlBox')) {
        const showDl = !!data.mdsDlActive || (!!data.mdsDlMsg && data.mdsDlPct === 100);
        $('mdsDlBox').style.display = data.mdsDlActive ? 'block' : 'none';
        if (data.mdsDlActive) {
          if ($('mdsDlText')) $('mdsDlText').textContent = (data.mdsDlMsg || 'Сохранение...') + ' (' + (data.mdsDlPct || 0) + '%)';
          if ($('mdsDlFill')) $('mdsDlFill').style.width = (data.mdsDlPct || 0) + '%';
        }
      }
      if (!mdsInitLoaded) {
        mdsInitLoaded = true;
        mdsLoadState();
        mdsBrowse('');
      }
    }
    if (vTorrent && !specialView) {
      if ($('torrUrlIn') && document.activeElement !== $('torrUrlIn') && !$('torrUrlIn').value && data.torrUrl) {
        $('torrUrlIn').value = data.torrUrl;
      }
      if ($('torrUserIn') && document.activeElement !== $('torrUserIn') && !$('torrUserIn').value && data.torrUser) {
        $('torrUserIn').value = data.torrUser;
      }
      if ($('torrCfgBox') && !data.torrUrl) $('torrCfgBox').open = true;
      if ($('torrDlBox')) {
        $('torrDlBox').style.display = data.torrDlActive ? 'block' : 'none';
        if (data.torrDlActive) {
          if ($('torrDlText')) $('torrDlText').textContent = (data.torrDlMsg || 'Скачивание...') + ' (' + (data.torrDlPct || 0) + '%)';
          if ($('torrDlFill')) $('torrDlFill').style.width = (data.torrDlPct || 0) + '%';
        }
      }
      if (!torrInitLoaded && data.torrUrl) {
        torrInitLoaded = true;
        torrRefreshList();
      }
    }
    if (vStaroe && !specialView) {
      if (!staroeListLoaded) loadStaroeList();
      const pw = $('srProgWrap');
      const showSrProg = (activeMode === 'staroe' && data.staroeIsArch && (data.staroeDuration > 0 || data.staroeElapsed > 0));
      if (pw) pw.style.display = showSrProg ? 'block' : 'none';
      if (showSrProg) {
        if ($('srProgFill')) $('srProgFill').style.width = (data.staroeDuration > 0 ? Math.min(100, Math.round((data.staroeElapsed * 100) / data.staroeDuration)) : 0) + '%';
        if ($('srTimeCur')) $('srTimeCur').textContent = fmtSec(data.staroeElapsed || 0);
        if ($('srTimeDur')) $('srTimeDur').textContent = data.staroeDuration > 0 ? fmtSec(data.staroeDuration) : '--:--';
      }
    }
    const actLocBtn = $('btnActivateLocal');
    actLocBtn.style.display = (data.standby || activeMode !== 'mp3') ? 'inline-block' : 'none';
    actLocBtn.textContent = '▶ Включить SD/USB';

    const sdMBtn = $('sdMediaSdBtn'), usbMBtn = $('sdMediaUsbBtn');
    if (sdMBtn) sdMBtn.style.borderColor = !localIsUsb ? '#facc15' : '';
    if (usbMBtn) usbMBtn.style.borderColor = localIsUsb ? '#facc15' : '';

    // Автозагрузка книжных полок, подкастов и синхронизация плееров
    updateBookNowUi(data);
    updateLbookNowUi(data);
    updatePodNowUi(data);
    if (vPodcast && !specialView) loadPodData(data);
    if (vBook && !specialView) loadBookChapters();
    if (vLbook && !specialView) {
      loadLbookShelf();
      if (!lbookBrowseLoaded) lbookBrowse(lbookBrowseCurPath);
    }

    $('localPlaylistTitle').textContent = localIsUsb ? 'WINAMP PLAYLIST (USB)' : 'WINAMP PLAYLIST (microSD)';
    $('sdSearchInput').placeholder = `Фильтр папок и MP3 на ${localIsUsb ? 'USB' : 'microSD'}...`;

    const img = $('coverImg');
    if (!data.standby && data.cover) {
      if (img.src !== data.cover) img.src = data.cover;
      img.style.display = 'block';
    } else {
      img.style.display = 'none';
    }

    if (data.stations !== undefined) {
      radioCache = data.stations || [];
      populateRadioGenres();
    } else if (data.stationsVer !== undefined && data.stationsVer !== lastStationsVer && !stationsFetchBusy) {
      stationsFetchBusy = true;
      fetch('/api/stations').then(r => r.json()).then(sd => {
        lastStationsVer = sd.ver ?? data.stationsVer;
        radioCache = sd.stations || [];
        populateRadioGenres();
        if (vRadio) renderRadioList(true);
      }).catch(() => {}).finally(() => { stationsFetchBusy = false; });
    }
    radioCurrent = data.current;
    radioStandby = data.standby;
    if (vRadio) renderRadioList(false);

    if (!mrEdited && document.activeElement !== $('mrLinkInput')) {
      $('mrLinkInput').value = data.mrLink || '';
    }
    const mrBadge = $('mrStatusBadge');
    const mrMsg = $('mrStatusMsg');
    if (data.mrBusy) {
      mrBadge.textContent = 'Загрузка...';
      mrMsg.className = 'card-desc';
      mrMsg.textContent = data.mrStatus || 'Запрос к Облаку Mail.ru...';
    } else if (data.mrError) {
      mrBadge.textContent = 'Ошибка';
      mrMsg.className = 'err-box';
      mrMsg.textContent = data.mrError;
    } else if (data.mrPlayCount > 0) {
      mrBadge.textContent = data.mrPlayIsMix ? (data.mrCurFolder || 'Микс') : (data.mrPlayFolder || 'Играет');
      mrMsg.className = 'ok-box';
      if (data.mrPlayIsMix) {
        mrMsg.textContent = `${data.mrPlayFolder} (${data.mrPlayCount} тр.)` + (data.mrCurFolder ? ` · Папка: ${data.mrCurFolder}` : '');
      } else {
        mrMsg.textContent = `Играет папка «${data.mrPlayFolder}» (${data.mrPlayCount} тр.)` + (data.mrShuffle ? ' · Случайно' : '');
      }
    } else {
      mrBadge.textContent = data.mrBrowseTitle || 'Выбор папки';
      mrMsg.className = 'card-desc';
      mrMsg.textContent = 'Укажите публичную ссылку выше или выберите папку ниже';
    }

    if (vMailru) {
      const verChanged  = (data.mrBrowseVer !== mrLastVer);
      const curChanged  = (data.mrCurrent !== mrLastCurrent || data.standby !== mrLastStandby);
      const pdirChanged = ((data.mrPlayFolder || '') !== mrLastPlayDir);
      const busyDone    = (mrWasBusy && !data.mrBusy);
      if (verChanged) {
        mrLastVer = data.mrBrowseVer;
        mrPageOffset = 0;
        $('mrSearchInput').value = '';
      }
      mrLastCurrent = data.mrCurrent;
      mrLastStandby = data.standby;
      mrLastPlayDir = data.mrPlayFolder || '';
      mrWasBusy     = !!data.mrBusy;
      if (!data.mrBusy && (verChanged || curChanged || pdirChanged || busyDone)) fetchMrDir();
    }

    const ymBadge = $('ymAccBadge');
    const ymMsg = $('ymStatusMsg');
    if (!data.ymHasToken) {
      ymBadge.textContent = 'Нет токена';
      ymMsg.className = 'err-box';
      ymMsg.textContent = 'Вставьте OAuth-токен выше и нажмите «Сохранить»';
    } else if (data.ymBusy) {
      ymBadge.textContent = 'Загрузка...';
      ymMsg.className = 'card-desc';
      ymMsg.textContent = 'Запрос к api.music.yandex.net...';
    } else if (data.ymError) {
      ymBadge.textContent = 'Ошибка';
      ymMsg.className = 'err-box';
      ymMsg.textContent = data.ymError;
    } else if (data.ymAccountOk) {
      ymBadge.textContent = data.ymLogin || 'OK';
      ymMsg.className = 'ok-box';
      ymMsg.textContent = 'Подключено: ' + (data.ymLogin || 'аккаунт Яндекс') + (data.ymPlus ? ' (Плюс)' : '');
    } else {
      ymBadge.textContent = 'Ожидание';
      ymMsg.className = 'card-desc';
      ymMsg.textContent = 'Токен сохранён, ожидание проверки...';
    }

    if (vYandex) {
      const ymSig = JSON.stringify([data.standby, activeMode === 'yandex', data.ymSourceIdx, data.ymTrackIdx, data.ymSources, data.ymQueue]);
      if (ymSig !== lastYmSig) {
        lastYmSig = ymSig;
        const srcEl = $('ymSourceList');
        srcEl.innerHTML = (data.ymSources || []).map((s, idx) => {
          const active = (activeMode === 'yandex' && !data.standby && idx === data.ymSourceIdx) ? '<span class="active-badge">●</span>' : '';
          const cnt = s.count > 0 ? ` (${s.count})` : '';
          const star = s.isFav ? '<span style="color:#facc15;margin-right:4px;">★</span>' : '';
          return `<div class="station-item">
            <div class="st-info"><div class="st-name">${star}${escapeHtml(s.title)}${cnt}${active}</div></div>
            <div class="st-actions"><button class="play" onclick="ymSelectSource(${idx})">▶</button></div>
          </div>`;
        }).join('');

        const q = data.ymQueue || [];
        $('ymQueueCount').textContent = q.length;
        const qEl = $('ymQueueList');
        if (q.length === 0) {
          qEl.innerHTML = '<div class="st-url">Очередь пока пуста</div>';
        } else {
          qEl.innerHTML = q.map((tr, idx) => {
            const name = (typeof tr === 'string') ? tr : (tr.name || '');
            const isFav = (typeof tr === 'object' && !!tr.fav);
            const active = (activeMode === 'yandex' && !data.standby && idx === data.ymTrackIdx) ? '<span class="active-badge">●</span>' : '';
            return `<div class="station-item">
              <div class="st-info"><div class="st-name">${idx + 1}. ${isFav ? '<span style="color:#facc15;margin-right:3px;">★</span>' : ''}${escapeHtml(name)}${active}</div></div>
              <div class="st-actions">
                <button class="fav ${isFav ? 'on' : ''}" title="${isFav ? 'Удалить из избранного' : 'В избранное'}" onclick="ymToggleFav(${idx}, ${isFav ? 0 : 1})">${isFav ? '★' : '☆'}</button>
                <button class="play" onclick="ymPlayIdx(${idx})">▶</button>
              </div>
            </div>`;
          }).join('');
        }
      }
    }

    if (vLocal) {
      const badge = $('sdStatusBadge');
      const msg = $('sdStatusMsg');
      const localOk = localIsUsb ? data.usbOk : data.sdOk;
      const localLabel = localIsUsb ? 'USB-флешка' : 'microSD карта';
      if (!localOk) {
        badge.textContent = localIsUsb ? 'Нет USB' : 'Нет SD';
        msg.className = 'err-box';
        msg.textContent = `${localLabel} не обнаружена`;
      } else if (data.mp3Count > 0) {
        badge.textContent = data.sdPlayIsMix ? (data.sdCurFolder || 'Микс') : (data.sdPlayFolder || (localIsUsb ? 'USB' : 'SD'));
        msg.className = 'ok-box';
        if (data.sdPlayIsMix) {
          msg.textContent = `${data.sdPlayFolder} (${data.mp3Count} тр.)` + (data.sdCurFolder ? ` · Папка: ${data.sdCurFolder}` : '');
        } else {
          msg.textContent = `Играет папка «${data.sdPlayFolder || (localIsUsb ? 'USB' : 'microSD')}» (${data.mp3Count} тр.)` + (data.sdShuffle ? ' · Случайно' : '');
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
        $('sdSearchInput').value = '';
      }
      sdLastCurrent = data.mp3Current;
      sdLastStandby = data.standby;
      sdLastPlayDir = data.sdPlayFolder || '';

      if (verChanged || curChanged || pdirChanged) fetchSdDir();
    }

    scheduleNextPoll((data.mrBusy || data.ymBusy || data.podBusy || data.podSearchBusy) ? 750 : 3000);
  } catch (e) {
    scheduleNextPoll(3000);
  } finally {
    if (abortTimer) clearTimeout(abortTimer);
    stateInFlight = false;
  }
}

function fmtDb(v) {
  const n = Number(v) || 0;
  return (n > 0 ? '+' + n : String(n)) + '\u00a0дБ';
}
function updateEqLabels() {
  const b = Number($('dropEqBass').value) || 0;
  const t = Number($('dropEqTreble').value) || 0;
  const l = Number($('dropEqLoud').value) || 0;
  const bal = Number($('dropEqBal')?.value) || 0;

  $('dropEqBassVal').textContent = fmtDb(b);
  $('dropEqTrebleVal').textContent = fmtDb(t);
  $('dropEqLoudVal').textContent = `${l} / 10`;
  if ($('dropEqBalVal')) $('dropEqBalVal').textContent = bal === 0 ? 'Центр' : (bal < 0 ? `L ${-bal}` : `R ${bal}`);

  const eqBtn = $('eqToggleBtn');
  if (eqBtn) eqBtn.classList.toggle('has-eq', (b !== 0 || t !== 0 || l !== 0 || bal !== 0 || !!$('dropEqNorm')?.checked));
}
function syncEqFrom(value, which) {
  if (which === 'bass') {
    $('dropEqBass').value = value;
  } else if (which === 'treble') {
    $('dropEqTreble').value = value;
  } else if (which === 'loud') {
    $('dropEqLoud').value = value;
  } else if (which === 'bal' && $('dropEqBal')) {
    $('dropEqBal').value = value;
  }
  updateEqLabels();
}
function updateDimControls() {
  const dimEnabled = $('dimEnabled').checked;
  const saverEnabled = $('saverEnabled').checked;
  $('dimSeconds').disabled = !dimEnabled;
  $('ssGlobal').disabled = !saverEnabled;
  $('saverSeconds').disabled = !saverEnabled;
  $('dimSettingsGroup').classList.toggle('disabled-controls', !dimEnabled);
  $('saverSettingsGroup').classList.toggle('disabled-controls', !saverEnabled);
}
function syncSourceTabsVisibility(data) {
  const map = [
    ['tabRadio',   'srcRadio'],
    ['tabYandex',  'srcYandex'],
    ['tabMailru',  'srcMailru'],
    ['tabMp3',     'srcSd'],
    ['tabPodcast', 'srcUsb'],
    ['tabBook',    'srcBook'],
    ['tabLbook',   'srcLbook'],
    ['tabStaroe',  'srcStaroe'],
    ['tabTorrent', 'srcTorrent'],
    ['tabMds',     'srcMds']
  ];
  map.forEach(([tabId, srcKey]) => {
    const t = $(tabId);
    if (!t) return;
    const on = data ? (data[srcKey] !== undefined ? !!data[srcKey] : true) : ($(srcKey) ? !!$(srcKey).checked : true);
    t.style.display = on ? '' : 'none';
  });
}
async function saveDeviceSettings() {
  const ids = ['srcRadio','srcYandex','srcMailru','srcSd','srcUsb','srcBook','srcLbook','srcStaroe','srcTorrent','srcMds'];
  if (!ids.some(id => $(id) && $(id).checked) && $(ids[0])) $(ids[0]).checked = true;
  syncSourceTabsVisibility(null);
  const body = new URLSearchParams();
  ids.forEach(id => { const el = $(id); if (el) body.set(id, el.checked ? '1' : '0'); });
  ['skinRadio','skinYandex','skinMailru','skinSd','skinUsb','skinBook','skinLbook','skinStaroe','skinTorrent','skinMds'].forEach(id => { const el = $(id); if (el) body.set(id, el.value); });
  if ($('menuStyle')) body.set('menuStyle', $('menuStyle').value);
  if ($('tftRotate180')) body.set('tftRotate180', $('tftRotate180').checked ? '1' : '0');
  if ($('tftInvert')) body.set('tftInvert', $('tftInvert').checked ? '1' : '0');
  if ($('ghCheckChk')) body.set('ghChk', $('ghCheckChk').checked ? '1' : '0');
  if ($('autoOtaChk')) body.set('autoOta', $('autoOtaChk').checked ? '1' : '0');
  if ($('prebufPct')) body.set('prebufPct', $('prebufPct').value);
  const globalSs = $('ssGlobal').value;
  ['ssRadio','ssYandex','ssMailru','ssSd','ssUsb','ssBook','ssLbook','ssStaroe','ssTorrent','ssMds'].forEach(key => body.set(key, globalSs));
  body.set('ssGlobal', globalSs);
  body.set('dimEnabled', $('dimEnabled').checked ? '1' : '0');
  body.set('dimSeconds', $('dimSeconds').value);
  body.set('saverEnabled', $('saverEnabled').checked ? '1' : '0');
  body.set('saverSeconds', $('saverSeconds').value);
  body.set('autoEnabled', $('autoEnabled').checked ? '1' : '0');
  body.set('autoMinutes', $('autoMinutes').value);
  if ($('brightPct')) body.set('brightPct', $('brightPct').value);
  if ($('tzInfo') && $('tzInfo').value.trim()) body.set('tzInfo', $('tzInfo').value.trim());
  body.set('advFolder', $('advFolder').checked ? '1' : '0');
  await fetch('/api/settings', { method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body: body.toString() });
  fetchState();
}
function onTzPresetChange() {
  const sel = $('tzPreset'), inp = $('tzInfo'), row = $('tzCustomRow');
  if (!sel || !inp) return;
  if (sel.value === '__custom__') {
    if (row) row.style.display = 'flex';
    inp.focus();
  } else {
    if (row) row.style.display = 'none';
    inp.value = sel.value;
    saveDeviceSettings();
  }
}
async function alarmCmd(cmd) {
  await fetch('/api/alarm/' + cmd, { method: 'POST' });
  fetchState();
}
function alarmDayToIso(dayNum) {
  const n = (dayNum && dayNum > 10000) ? dayNum : Math.floor(Date.UTC(new Date().getFullYear(), new Date().getMonth(), new Date().getDate()) / 86400000);
  const dt = new Date(n * 86400000);
  return dt.toISOString().slice(0, 10);
}
function alarmIsoToDay(iso) {
  const p = (iso || '').split('-');
  if (p.length !== 3) return Math.floor(Date.UTC(new Date().getFullYear(), new Date().getMonth(), new Date().getDate()) / 86400000);
  return Math.floor(Date.UTC(parseInt(p[0], 10), parseInt(p[1], 10) - 1, parseInt(p[2], 10)) / 86400000);
}
function alarmToggleSched(id) {
  const isShift = ($('al_sm_' + id)?.value === '1');
  if ($('al_week_box_' + id)) $('al_week_box_' + id).style.display = isShift ? 'none' : 'block';
  if ($('al_shift_box_' + id)) $('al_shift_box_' + id).style.display = isShift ? 'block' : 'none';
}
function alarmPresetShift(id, w1, o1, w2, o2) {
  if ($('al_sm_' + id)) $('al_sm_' + id).value = '1';
  alarmToggleSched(id);
  if ($('al_w1_' + id)) $('al_w1_' + id).value = String(w1);
  if ($('al_o1_' + id)) $('al_o1_' + id).value = String(o1);
  if ($('al_w2_' + id)) $('al_w2_' + id).value = String(w2);
  if ($('al_o2_' + id)) $('al_o2_' + id).value = String(o2);
  if ($('al_s2_wrap_' + id)) $('al_s2_wrap_' + id).style.display = w2 > 0 ? 'block' : 'none';
}
async function loadAlarms() {
  const box = $('alarmSlotsBox');
  if (!box) return;
  try {
    const r = await fetch('/api/alarms', { cache: 'no-store' });
    const d = await r.json();
    const dayNames = ['Пн','Вт','Ср','Чт','Пт','Сб','Вс'];
    box.innerHTML = (d.slots || []).map(a => {
      const hh = String(a.hour).padStart(2,'0'), mm = String(a.minute).padStart(2,'0');
      const hh2 = String(a.hour2 ?? 18).padStart(2,'0'), mm2 = String(a.minute2 ?? 0).padStart(2,'0');
      const isShift = (a.schedMode === 1);
      const startIso = alarmDayToIso(a.startDay);
      const daysHtml = dayNames.map((dn, idx) => {
        const on = !!(a.daysMask & (1 << idx));
        return `<label style="display:inline-flex;align-items:center;gap:3px;padding:3px 6px;border-radius:6px;background:${on?'#1d4ed8':'#0f1d33'};border:1px solid #2b446c;font-size:12px;cursor:pointer;"><input type="checkbox" class="al_day_${a.id}" data-bit="${idx}" ${on?'checked':''} onchange="this.parentElement.style.background=this.checked?'#1d4ed8':'#0f1d33'">${dn}</label>`;
      }).join(' ');
      return `<div class="setting-group" style="padding:10px;">
        <div class="setting-row"><b>Будильник ${a.id + 1}</b><label class="switch"><input id="al_en_${a.id}" type="checkbox" ${a.enabled?'checked':''}><span class="switch-track"></span></label></div>
        <div class="setting-row"><span>Время (Смена 1)</span><input id="al_tm_${a.id}" type="time" value="${hh}:${mm}" style="max-width:120px;"></div>
        <div class="setting-row"><span>График</span><select id="al_sm_${a.id}" class="source-screensaver-select" onchange="alarmToggleSched(${a.id})"><option value="0" ${!isShift?'selected':''}>По дням недели</option><option value="1" ${isShift?'selected':''}>Сменный (2/2, 4/4, день/ночь)</option></select></div>
        <div id="al_week_box_${a.id}" style="display:${isShift?'none':'block'};">
          <div style="display:flex;flex-wrap:wrap;gap:4px;margin:6px 0;">${daysHtml}</div>
          <p class="card-desc" style="margin:0 0 6px;">Если дни не выбраны — сработает 1 раз.</p>
        </div>
        <div id="al_shift_box_${a.id}" style="display:${isShift?'block':'none'}; padding:8px; margin:6px 0; border-radius:9px; background:#0b172a; border:1px solid #22385c;">
          <div style="display:flex; flex-wrap:wrap; gap:5px; margin-bottom:8px;">
            <button type="button" class="sec-btn" style="padding:4px 9px; min-height:30px; font-size:0.78rem;" onclick="alarmPresetShift(${a.id},2,2,0,0)">2 / 2</button>
            <button type="button" class="sec-btn" style="padding:4px 9px; min-height:30px; font-size:0.78rem;" onclick="alarmPresetShift(${a.id},4,4,0,0)">4 / 4</button>
            <button type="button" class="sec-btn" style="padding:4px 9px; min-height:30px; font-size:0.78rem;" onclick="alarmPresetShift(${a.id},1,3,0,0)">1 / 3</button>
            <button type="button" class="sec-btn" style="padding:4px 9px; min-height:30px; font-size:0.78rem;" onclick="alarmPresetShift(${a.id},2,2,2,2)">2 день / 2 вых / 2 ночь / 2 вых</button>
          </div>
          <div class="setting-row"><span>Начало цикла (День 1)</span><input id="al_sd_${a.id}" type="date" value="${startIso}" style="max-width:145px;"></div>
          <div class="setting-row"><span>Смена 1 (раб. / вых. дней)</span><div style="display:flex;gap:6px;"><input id="al_w1_${a.id}" type="number" min="1" max="14" value="${a.workDays||2}" style="max-width:64px;"><input id="al_o1_${a.id}" type="number" min="0" max="14" value="${a.offDays??2}" style="max-width:64px;"></div></div>
          <div class="setting-row"><span>Смена 2 (дней, 0 = выкл)</span><input id="al_w2_${a.id}" type="number" min="0" max="14" value="${a.shift2Days||0}" style="max-width:74px;" oninput="if($('al_s2_wrap_${a.id}'))$('al_s2_wrap_${a.id}').style.display=Number(this.value)>0?'block':'none'"></div>
          <div id="al_s2_wrap_${a.id}" style="display:${(a.shift2Days||0)>0?'block':'none'};">
            <div class="setting-row"><span>Время Смены 2</span><input id="al_tm2_${a.id}" type="time" value="${hh2}:${mm2}" style="max-width:120px;"></div>
            <div class="setting-row"><span>Выходных после Смены 2</span><input id="al_o2_${a.id}" type="number" min="0" max="14" value="${a.off2Days??2}" style="max-width:74px;"></div>
          </div>
        </div>
        <div class="setting-row"><span>Источник</span><select id="al_src_${a.id}" class="source-screensaver-select"><option value="0" ${a.source===0?'selected':''}>Последнее радио</option><option value="1" ${a.source===1?'selected':''}>Станция по №</option><option value="2" ${a.source===2?'selected':''}>SD / USB MP3</option></select></div>
        <div class="setting-row"><span>№ станции (с 1)</span><input id="al_st_${a.id}" type="number" min="1" max="500" value="${(a.stationIdx||0)+1}" style="max-width:90px;"></div>
        <div class="setting-row"><span>Громкость (1..21)</span><input id="al_vol_${a.id}" type="number" min="1" max="21" value="${a.volume||12}" style="max-width:90px;"></div>
        <div class="setting-row"><span>Fade-in (сек)</span><select id="al_fd_${a.id}" class="source-screensaver-select"><option value="0" ${a.fadeSec===0?'selected':''}>Сразу</option><option value="15" ${a.fadeSec===15?'selected':''}>15 сек</option><option value="20" ${a.fadeSec===20?'selected':''}>20 сек</option><option value="30" ${a.fadeSec===30?'selected':''}>30 сек</option></select></div>
        <div class="setting-row"><span>Snooze / Автостоп</span><div style="display:flex;gap:6px;"><select id="al_sn_${a.id}" class="source-screensaver-select"><option value="5" ${a.snoozeMin===5?'selected':''}>5 м</option><option value="10" ${a.snoozeMin===10?'selected':''}>10 м</option></select><select id="al_as_${a.id}" class="source-screensaver-select"><option value="30" ${a.autoStopMin===30?'selected':''}>30 м</option><option value="60" ${a.autoStopMin===60?'selected':''}>60 м</option></select></div></div>
        <button class="play" style="width:100%;margin-top:6px;" onclick="saveAlarmSlot(${a.id})">Сохранить будильник ${a.id + 1}</button>
      </div>`;
    }).join('');
  } catch (e) {
    box.innerHTML = '<p class="card-desc">Не удалось загрузить будильники.</p>';
  }
}
async function saveAlarmSlot(id) {
  const tm = ($('al_tm_' + id)?.value || '07:30').split(':');
  const tm2 = ($('al_tm2_' + id)?.value || '18:00').split(':');
  let mask = 0;
  document.querySelectorAll('.al_day_' + id).forEach(cb => { if (cb.checked) mask |= (1 << Number(cb.dataset.bit)); });
  const body = new URLSearchParams({
    id: String(id),
    enabled: $('al_en_' + id)?.checked ? '1' : '0',
    hour: String(parseInt(tm[0] || '7', 10) || 0),
    minute: String(parseInt(tm[1] || '30', 10) || 0),
    daysMask: String(mask),
    schedMode: $('al_sm_' + id)?.value || '0',
    workDays: $('al_w1_' + id)?.value || '2',
    offDays: $('al_o1_' + id)?.value || '2',
    shift2Days: $('al_w2_' + id)?.value || '0',
    off2Days: $('al_o2_' + id)?.value || '2',
    hour2: String(parseInt(tm2[0] || '18', 10) || 0),
    minute2: String(parseInt(tm2[1] || '0', 10) || 0),
    startDay: String(alarmIsoToDay($('al_sd_' + id)?.value || '')),
    source: $('al_src_' + id)?.value || '0',
    stationIdx: String(Math.max(0, (parseInt($('al_st_' + id)?.value || '1', 10) || 1) - 1)),
    volume: $('al_vol_' + id)?.value || '12',
    fadeSec: $('al_fd_' + id)?.value || '20',
    snoozeMin: $('al_sn_' + id)?.value || '5',
    autoStopMin: $('al_as_' + id)?.value || '30'
  });
  await fetch('/api/alarms', { method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body: body.toString() });
  fetchState();
}
async function saveEq() {
  updateEqLabels();
  const body = new URLSearchParams({
    bass: $('dropEqBass').value,
    treble: $('dropEqTreble').value,
    loud: $('dropEqLoud').value,
    bal: $('dropEqBal') ? $('dropEqBal').value : '0',
    norm: ($('dropEqNorm') && $('dropEqNorm').checked) ? '1' : '0'
  });
  await fetch('/api/eq', { method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body: body.toString() });
}
async function resetEq() {
  syncEqFrom(0, 'bass');
  syncEqFrom(0, 'treble');
  syncEqFrom(0, 'loud');
  syncEqFrom(0, 'bal');
  if ($('dropEqNorm')) $('dropEqNorm').checked = false;
  await saveEq();
}

async function rebootDevice() {
  if (!confirm('Перезагрузить Wi-Fi радио?')) return;
  const btn = $('rebootBtn');
  const msg = $('rebootStatusMsg');
  if (btn) btn.disabled = true;
  if (msg) msg.textContent = 'Перезагрузка... Страница обновится автоматически.';
  try { await fetch('/api/reboot', { method: 'POST' }); } catch (_) {}
  setTimeout(() => location.reload(), 6500);
}

function uploadOtaFirmware() {
  const inp = $('otaFileIn');
  const file = inp && inp.files && inp.files[0];
  if (!file) { $('otaStatusMsg').textContent = 'Сначала выберите файл .bin'; return; }
  if (!file.name.toLowerCase().endsWith('.bin')) { $('otaStatusMsg').textContent = 'Нужен файл с расширением .bin'; return; }
  if (!confirm(`Обновить прошивку файлом «${file.name}» (${(file.size / 1048576).toFixed(2)} МБ)? Не выключайте питание во время загрузки.`)) return;

  const btn = $('otaUploadBtn');
  const wrap = $('otaProgWrap');
  const fill = $('otaProgFill');
  const msg = $('otaStatusMsg');
  btn.disabled = true;
  wrap.style.display = 'block';
  fill.style.width = '0%';
  msg.textContent = 'Загрузка прошивки… 0%';

  const fd = new FormData();
  fd.append('update', file, file.name);
  const xhr = new XMLHttpRequest();
  xhr.open('POST', '/api/ota', true);
  xhr.upload.onprogress = e => {
    if (e.lengthComputable) {
      const pct = Math.min(100, Math.round((e.loaded * 100) / e.total));
      fill.style.width = pct + '%';
      msg.textContent = `Загрузка прошивки… ${pct}% (${Math.round(e.loaded / 1024)} КБ)`;
    }
  };
  xhr.onload = () => {
    btn.disabled = false;
    if (xhr.status === 200) {
      fill.style.width = '100%';
      msg.textContent = 'Готово! Устройство перезагружается… Страница обновится через 8 сек.';
      setTimeout(() => location.reload(), 8000);
    } else {
      msg.textContent = 'Ошибка OTA: ' + (xhr.responseText || xhr.status);
    }
  };
  xhr.onerror = () => {
    btn.disabled = false;
    msg.textContent = 'Сбой соединения при загрузке прошивки';
  };
  xhr.send(fd);
}

// Mail.ru actions
async function saveMrLink() {
  const link = $('mrLinkInput').value.trim();
  mrEdited = false;
  mrLastVer = -1;
  await fetch('/api/mr/link', {
    method: 'POST',
    headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
    body: 'link=' + encodeURIComponent(link)
  });
  setTimeout(fetchState, 450);
}
async function mrCd(q) {
  $('mrBrowserList').innerHTML = '<div class="st-url">Открытие папки...</div>';
  await fetch(`/api/mr/cd?${q}`, { method: 'POST' });
  setTimeout(fetchState, 400);
}
async function mrPlayDir(subIdx) {
  await ensureActiveMode('mailru');
  const q = (subIdx !== undefined) ? `?idx=${subIdx}` : '';
  await fetch(`/api/mr/playdir${q}`, { method: 'POST' });
  setTimeout(fetchState, 450);
}
async function mrPlayShuffle(subIdx) {
  await ensureActiveMode('mailru');
  const q = (subIdx !== undefined) ? `?idx=${subIdx}` : '';
  await fetch(`/api/mr/playshuffle${q}`, { method: 'POST' });
  setTimeout(fetchState, 400);
}
async function mrPlay(idx) {
  await ensureActiveMode('mailru');
  await fetch(`/api/mr/play?id=${idx}`, { method: 'POST' });
  setTimeout(fetchState, 400);
}
async function mrCmd(c) {
  await fetch(`/api/mr/cmd?c=${c}`, { method: 'POST' });
  setTimeout(fetchState, 400);
}
async function mrPlayFav(shuf) {
  await ensureActiveMode('mailru');
  await fetch(`/api/mr/playfav?shuf=${shuf ? 1 : 0}`, { method: 'POST' });
  setTimeout(fetchState, 400);
}
async function mrToggleFav(idx, val) {
  await fetch(`/api/mr/fav?id=${idx}&v=${val}`, { method: 'POST' });
  mrLastVer = -1;
  fetchState();
}

// SD / USB Winamp actions
async function sdSetMedia(m) {
  await ensureActiveMode('mp3');
  await fetch(`/api/mp3/media?m=${m}`, { method: 'POST' });
  sdLastVer = -1;
  sdPageOffset = 0;
  fetchState();
}
async function sdCd(q) {
  await ensureActiveMode('mp3');
  await fetch(`/api/mp3/cd?${q}`, { method: 'POST' });
  sdLastVer = -1;
  fetchState();
}
async function sdPlayDir(subIdx) {
  await ensureActiveMode('mp3');
  const q = (subIdx !== undefined) ? `?idx=${subIdx}` : '';
  await fetch(`/api/mp3/playdir${q}`, { method: 'POST' });
  sdLastVer = -1;
  fetchState();
}
async function sdPlayShuffle(subIdx) {
  await ensureActiveMode('mp3');
  const q = (subIdx !== undefined) ? `?idx=${subIdx}` : '';
  await fetch(`/api/mp3/playshuffle${q}`, { method: 'POST' });
  sdLastVer = -1;
  fetchState();
}
async function playMp3(idx) {
  await ensureActiveMode('mp3');
  await fetch(`/api/mp3/play?id=${idx}`, { method: 'POST' });
  fetchState();
}
async function mp3Cmd(cmd) {
  await fetch(`/api/mp3/cmd?c=${cmd}`, { method: 'POST' });
  sdLastVer = -1;
  fetchState();
}
async function sdPlayFav(shuf) {
  await ensureActiveMode('mp3');
  await fetch(`/api/mp3/playfav?shuf=${shuf ? 1 : 0}`, { method: 'POST' });
  sdLastVer = -1;
  fetchState();
}
async function sdToggleFav(idx, val) {
  await fetch(`/api/mp3/fav?id=${idx}&v=${val}`, { method: 'POST' });
  sdLastVer = -1;
  fetchState();
}

// Yandex actions
async function saveYmToken() {
  const tok = $('ymTokenInput').value.trim();
  if (!tok) return alert('Вставьте OAuth-токен');
  await fetch('/api/ym/token', { method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body: 'token=' + encodeURIComponent(tok) });
  $('ymTokenInput').value = '';
  lastYmSig = '';
  setTimeout(fetchState, 500);
}
async function clearYmToken() {
  if (!confirm('Удалить сохранённый токен Яндекс Музыки?')) return;
  await fetch('/api/ym/token', { method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body: 'token=' });
  lastYmSig = '';
  fetchState();
}
async function ymSelectSource(idx) {
  await ensureActiveMode('yandex');
  await fetch(`/api/ym/source?id=${idx}`, { method: 'POST' });
  lastYmSig = '';
  setTimeout(fetchState, 450);
}
async function ymPlayIdx(idx) {
  await ensureActiveMode('yandex');
  await fetch(`/api/ym/play?id=${idx}`, { method: 'POST' });
  lastYmSig = '';
  setTimeout(fetchState, 450);
}
async function ymCmd(c) {
  await fetch(`/api/ym/cmd?c=${c}`, { method: 'POST' });
  lastYmSig = '';
  setTimeout(fetchState, 450);
}
async function ymToggleFav(idx, val) {
  await fetch(`/api/ym/fav?id=${idx}&v=${val}`, { method: 'POST' });
  lastYmSig = '';
  fetchState();
}

// General / Radio / Weather / Wi-Fi
function onWeatherProvChange() {
  const pv = parseInt($('weatherProv')?.value || '0', 10);
  if ($('weatherNarodRow')) $('weatherNarodRow').style.display = (pv === 1) ? 'flex' : 'none';
  if ($('weatherKeyRow'))   $('weatherKeyRow').style.display   = (pv === 1 || pv === 2) ? 'flex' : 'none';
  if ($('weatherMqttRow'))  $('weatherMqttRow').style.display  = (pv === 3) ? 'flex' : 'none';
}
async function searchWeatherCity() {
  const q = ($('cityInput')?.value || '').trim();
  if (q.length < 2) return alert('Введите минимум 2 буквы названия города');
  const box = $('citySearchResults');
  if (box) { box.style.display = 'block'; box.innerHTML = '<div class="card-desc" style="padding:6px;">Ищу город...</div>'; }
  try {
    const r = await fetch('https://geocoding-api.open-meteo.com/v1/search?name=' + encodeURIComponent(q) + '&count=5&language=ru&format=json');
    const d = await r.json();
    const res = Array.isArray(d.results) ? d.results : [];
    if (!res.length) {
      if (box) box.innerHTML = '<div class="card-desc" style="padding:6px;color:#fca5a5;">Город не найден</div>';
      return;
    }
    window._geoRes = res;
    if (box) {
      box.innerHTML = res.map((it, i) => {
        const sub = [it.admin1, it.country].filter(Boolean).join(', ');
        return `<div style="padding:6px 8px;cursor:pointer;border-bottom:1px solid #1e3354;font-size:0.84rem;" onclick="pickWeatherCity(${i})">
          <b>${escapeHtml(it.name)}</b>${sub ? ` <span style="color:#94a3b8;">(${escapeHtml(sub)})</span>` : ''}
          <div style="font-size:0.74rem;color:#7dd3fc;">${Number(it.latitude).toFixed(4)}, ${Number(it.longitude).toFixed(4)}</div>
        </div>`;
      }).join('');
    }
  } catch (_) {
    if (box) box.innerHTML = '<div class="card-desc" style="padding:6px;color:#fca5a5;">Нет доступа к geocoding-api</div>';
  }
}
function pickWeatherCity(idx) {
  const it = window._geoRes && window._geoRes[idx];
  if (!it) return;
  cityEdited = true;
  if ($('cityInput')) $('cityInput').value = it.name || '';
  if ($('weatherLatIn')) $('weatherLatIn').value = Number(it.latitude).toFixed(4);
  if ($('weatherLonIn')) $('weatherLonIn').value = Number(it.longitude).toFixed(4);
  if ($('citySearchResults')) $('citySearchResults').style.display = 'none';
}
function detectBrowserCoords() {
  if (!navigator.geolocation) return alert('Геолокация недоступна в этом браузере (на HTTP браузеры часто требуют ручной поиск города)');
  navigator.geolocation.getCurrentPosition(
    pos => {
      cityEdited = true;
      if ($('weatherLatIn')) $('weatherLatIn').value = pos.coords.latitude.toFixed(4);
      if ($('weatherLonIn')) $('weatherLonIn').value = pos.coords.longitude.toFixed(4);
    },
    () => alert('Браузер заблокировал геолокацию (для http:// используйте кнопку «🔍 Найти» рядом с городом)')
  );
}
async function saveWeatherPro() {
  const b = new URLSearchParams();
  const city = ($('cityInput')?.value || '').trim();
  const lat = ($('weatherLatIn')?.value || '').trim().replace(',', '.');
  const lon = ($('weatherLonIn')?.value || '').trim().replace(',', '.');
  const prov = $('weatherProv')?.value || '0';
  const sensor = ($('weatherSensorIn')?.value || '').trim();
  const key = ($('weatherKeyIn')?.value || '').trim();
  const mqttTopic = ($('weatherMqttIn')?.value || '').trim();
  if (city) b.set('city', city);
  if (lat && lon && !isNaN(parseFloat(lat)) && !isNaN(parseFloat(lon))) { b.set('lat', lat); b.set('lon', lon); }
  b.set('prov', prov);
  b.set('sensor', sensor || '0');
  if (key) b.set('key', key);
  b.set('mqttTopic', mqttTopic);
  cityEdited = false;
  if ($('weatherKeyIn')) $('weatherKeyIn').value = '';
  if ($('weatherLiveInfo')) $('weatherLiveInfo').textContent = '🌤 Обновляю погоду...';
  await fetch('/api/weather', { method: 'POST', body: b });
  setTimeout(fetchState, 1200);
}
async function saveCity() {
  return saveWeatherPro();
}
async function addStation(suffix) {
  const sfx = suffix || '';
  const nameEl = $('newName' + sfx);
  const urlEl = $('newUrl' + sfx);
  const genreEl = $('newGenre' + sfx);
  const name = nameEl.value.trim();
  const url = urlEl.value.trim();
  const genre = genreEl ? genreEl.value.trim() : '';
  if (!name || !url) return alert('Заполните название и ссылку');
  await fetch(`/api/add?name=${encodeURIComponent(name)}&url=${encodeURIComponent(url)}&genre=${encodeURIComponent(genre)}`, { method: 'POST' });
  nameEl.value = '';
  urlEl.value = '';
  if (genreEl) genreEl.value = '';
  lastStationsVer = -1;
  lastRadioSig = '';
  fetchState();
}
let rbItems = [];
function searchRadioBrowserTag(tag) {
  const qEl = $('rbQuery');
  if (qEl) qEl.value = '';
  searchRadioBrowser(tag);
}
async function searchRadioBrowser(forcedTag) {
  const q = ($('rbQuery') ? $('rbQuery').value.trim() : '');
  const cc = ($('rbCountry') ? $('rbCountry').value : '');
  const tag = forcedTag || '';
  const stEl = $('rbStatus');
  const resEl = $('rbResults');
  if (stEl) stEl.textContent = 'Ищу в Radio Browser...';
  if (resEl) resEl.innerHTML = '';

  const params = new URLSearchParams({
    limit: '30',
    hidebroken: 'true',
    order: 'clickcount',
    reverse: 'true'
  });
  if (cc) params.set('countrycode', cc);
  if (tag) params.set('tag', tag);
  else if (q) params.set('name', q);

  const mirrors = [
    'https://de1.api.radio-browser.info',
    'https://fi1.api.radio-browser.info',
    'https://at1.api.radio-browser.info'
  ];
  let list = null;
  for (const host of mirrors) {
    try {
      const r = await fetch(`${host}/json/stations/search?${params.toString()}`);
      if (r.ok) { list = await r.json(); break; }
    } catch (_) {}
  }
  if (!Array.isArray(list)) {
    if (stEl) stEl.textContent = 'Не удалось подключиться к Radio Browser (проверьте интернет).';
    return;
  }
  rbItems = list.filter(s => {
    const u = (s.url_resolved || s.url || '').trim();
    return u.startsWith('http://') || u.startsWith('https://');
  }).map(s => ({
    name: String(s.name || 'Без названия').replace(/\s+/g, ' ').trim().slice(0, 48),
    url: (s.url_resolved || s.url || '').trim(),
    cc: s.countrycode || '',
    codec: s.codec || '',
    br: s.bitrate || 0,
    favicon: (s.favicon || '').trim()
  }));
  if (stEl) stEl.textContent = rbItems.length
    ? `Найдено: ${rbItems.length} (▶ — послушать сразу, ＋ — добавить в список с логотипом)`
    : 'Ничего не найдено. Попробуйте другой запрос или «Все страны».';
  if (resEl) {
    resEl.innerHTML = rbItems.map((it, i) => {
      const meta = [it.cc, it.codec, it.br ? (it.br + 'k') : ''].filter(Boolean).join(' · ');
      const favImg = it.favicon ? `<img src="${escapeHtml(it.favicon)}" alt="" style="width:30px;height:30px;border-radius:6px;object-fit:cover;flex-shrink:0;background:#0b1424;" onerror="this.style.display='none'">` : '';
      return `<div class="st-item" style="display:flex;align-items:center;justify-content:space-between;gap:6px;">
        ${favImg}
        <div style="min-width:0;flex:1;overflow:hidden;">
          <div style="font-weight:600;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;">${escapeHtml(it.name)}</div>
          <div class="st-url" style="font-size:0.75rem;">${escapeHtml(meta || it.url)}</div>
        </div>
        <div style="display:flex;gap:5px;flex-shrink:0;">
          <button class="sec-btn" style="padding:5px 9px;" title="Послушать сейчас" onclick="previewRadioBrowser(${i})">▶</button>
          <button style="padding:5px 9px;" title="Добавить в список" onclick="addRadioBrowser(${i}, this)">＋</button>
        </div>
      </div>`;
    }).join('');
  }
}
async function previewRadioBrowser(i) {
  const it = rbItems[i];
  if (!it) return;
  const stEl = $('rbStatus');
  if (stEl) stEl.textContent = `Включаю предпрослушку: ${it.name}...`;
  await fetch(`/api/radio/preview?name=${encodeURIComponent(it.name)}&url=${encodeURIComponent(it.url)}`, { method: 'POST' });
  setTimeout(fetchState, 600);
}
async function addRadioBrowser(i, btn) {
  const it = rbItems[i];
  if (!it) return;
  await fetch(`/api/add?name=${encodeURIComponent(it.name)}&url=${encodeURIComponent(it.url)}`, { method: 'POST' });
  if (it.favicon) {
    uploadLogoFromUrlToEsp(it.favicon, 'url=' + encodeURIComponent(it.url)).catch(() => {});
  }
  if (btn) { btn.textContent = '✓'; btn.disabled = true; }
  logoCacheBust = Date.now();
  lastRadioSig = '';
  fetchState();
}

let logoCacheBust = 1;
let logoPickStationIdx = -1;
function resizeImageToJpegBlob(imgOrFile) {
  return new Promise((resolve, reject) => {
    const draw = (img) => {
      try {
        const c = document.createElement('canvas');
        c.width = 128; c.height = 128;
        const ctx = c.getContext('2d');
        ctx.fillStyle = '#0d0d0f';
        ctx.fillRect(0, 0, 128, 128);
        const scale = Math.min(128 / img.width, 128 / img.height);
        const w = img.width * scale, h = img.height * scale;
        ctx.drawImage(img, (128 - w) / 2, (128 - h) / 2, w, h);
        c.toBlob((blob) => blob ? resolve(blob) : reject(new Error('toBlob failed')), 'image/jpeg', 0.82);
      } catch (e) { reject(e); }
    };
    const img = new Image();
    img.crossOrigin = 'anonymous';
    img.onload = () => draw(img);
    img.onerror = () => reject(new Error('Image load failed'));
    if (typeof imgOrFile === 'string') img.src = imgOrFile;
    else img.src = URL.createObjectURL(imgOrFile);
  });
}
async function uploadLogoBlobToEsp(blob, queryStr) {
  if (!blob || blob.size > 32768) throw new Error('Too big');
  const fd = new FormData();
  fd.append('file', blob, 'logo.jpg');
  const r = await fetch('/api/station/logo?' + queryStr, { method: 'POST', body: fd });
  return r.ok;
}
async function uploadLogoFromUrlToEsp(imgUrl, queryStr) {
  let blob = null;
  try {
    blob = await resizeImageToJpegBlob('/api/logo/proxy?url=' + encodeURIComponent(imgUrl));
  } catch (_) {
    blob = await resizeImageToJpegBlob(imgUrl);
  }
  return await uploadLogoBlobToEsp(blob, queryStr);
}
function pickStationLogoFile(idx) {
  logoPickStationIdx = idx;
  $('stationLogoFileIn').click();
}
async function searchStationLogoBtn(idx) {
  radioLogoMsg = 'Ищу логотип в Radio Browser...';
  renderRadioList(true);
  const ok = await findAndUploadLogoForStation(idx);
  radioLogoMsg = ok ? '✅ Логотип найден и сохранён!' : '❌ Не найден в Radio Browser — загрузите через «📂 Файл».';
  renderRadioList(true);
}
async function deleteStationLogoBtn(idx) {
  await fetch('/api/station/logo/del?id=' + idx, { method: 'POST' });
  logoCacheBust = Date.now();
  radioLogoMsg = 'Логотип удалён.';
  lastStationsVer = -1;
  lastRadioSig = '';
  fetchState();
}
async function onStationLogoFilePicked(inp) {
  const f = inp && inp.files && inp.files[0];
  inp.value = '';
  if (!f || logoPickStationIdx < 0) return;
  radioLogoMsg = 'Сжимаю и сохраняю логотип...';
  renderRadioList(true);
  try {
    const blob = await resizeImageToJpegBlob(f);
    const ok = await uploadLogoBlobToEsp(blob, 'id=' + logoPickStationIdx);
    radioLogoMsg = ok ? '✅ Логотип сохранён!' : '❌ Ошибка сохранения логотипа на ESP32';
    if (ok) { logoCacheBust = Date.now(); lastStationsVer = -1; lastRadioSig = ''; fetchState(); }
    else renderRadioList(true);
  } catch (e) {
    radioLogoMsg = '❌ Не удалось обработать картинку';
    renderRadioList(true);
  }
}
const RU_LOGO_CDN_BASES = [
  'https://cdn.jsdelivr.net/gh/greenmine2002-svg/radio_logos@main',
  'https://raw.githubusercontent.com/greenmine2002-svg/radio_logos/main'
];
let ruLogoIndexCache = null;
let ruLogoBaseActive = RU_LOGO_CDN_BASES[0];

function normRuLogoName(s) {
  return String(s || '')
    .toLowerCase()
    .replace(/ё/g, 'е')
    .replace(/\([^)]*\)/g, ' ')
    .replace(/\b\d{2,3}[.,]\d\s*(fm|фм|мгц|mhz)?\b/gi, ' ')
    .replace(/[^\p{L}\p{N}\s]/gu, ' ')
    .replace(/\s+/g, ' ')
    .trim();
}
async function loadRuLogoIndex() {
  if (ruLogoIndexCache) return ruLogoIndexCache;
  for (const base of RU_LOGO_CDN_BASES) {
    try {
      const r = await fetch(base + '/index.json', { cache: 'force-cache' });
      if (r.ok) {
        const j = await r.json();
        if (j && j.n) {
          ruLogoIndexCache = j;
          ruLogoBaseActive = base;
          return ruLogoIndexCache;
        }
      }
    } catch (_) {}
  }
  return null;
}
function matchRuLogoId(idxData, name, url) {
  if (!idxData || !idxData.n) return null;
  const nMap = idxData.n;
  const hMap = idxData.h || {};
  // 1. По хосту / пути потока
  if (url) {
    try {
      const u = new URL(url);
      const host = (u.hostname || '').toLowerCase();
      const seg = (u.pathname || '').replace(/^\/+/, '').split('/')[0].toLowerCase();
      if (host && seg && hMap[host + '/' + seg]) return hMap[host + '/' + seg];
      if (host && hMap[host]) return hMap[host];
    } catch (_) {}
  }
  // 2. По нормализованному названию (точное, без «радио », по первым словам)
  const nn = normRuLogoName(name);
  if (!nn) return null;
  if (nMap[nn]) return nMap[nn];
  const noRadio = nn.replace(/^радио\s+/, '').trim();
  if (noRadio && nMap[noRadio]) return nMap[noRadio];
  const words = noRadio.split(' ').filter(Boolean);
  if (words.length >= 2) {
    const w2 = words.slice(0, 2).join(' ');
    if (nMap[w2]) return nMap[w2];
  }
  // 3. Поиск по вхождению (только для названий длиной >= 4)
  if (noRadio.length >= 4) {
    for (const k of Object.keys(nMap)) {
      if (k === noRadio || (k.length >= 4 && (noRadio.includes(k) || k.includes(noRadio)))) {
        return nMap[k];
      }
    }
  }
  return null;
}
async function findAndUploadLogoForStation(idx, batchSilent = false) {
  const st = radioCache[idx];
  if (!st) return false;
  // Приоритет 1: Облачная база российских логотипов (GitHub + jsDelivr CDN, 128x128 JPEG)
  try {
    const ruIdx = await loadRuLogoIndex();
    const logoId = matchRuLogoId(ruIdx, st.name, st.url);
    if (logoId) {
      for (const base of [ruLogoBaseActive, ...RU_LOGO_CDN_BASES.filter(b => b !== ruLogoBaseActive)]) {
        try {
          const r = await fetch(`${base}/logos/${encodeURIComponent(logoId)}.jpg`, { cache: 'force-cache' });
          if (r.ok) {
            const blob = await r.blob();
            if (blob && blob.size > 200 && await uploadLogoBlobToEsp(blob, 'id=' + idx)) {
              if (!batchSilent) {
                logoCacheBust = Date.now();
                lastStationsVer = -1;
                lastRadioSig = '';
                fetchState();
              }
              return true;
            }
          }
        } catch (_) {}
      }
    }
  } catch (_) {}
  // Приоритет 2: Radio Browser
  const mirrors = [
    'https://de1.api.radio-browser.info',
    'https://fi1.api.radio-browser.info',
    'https://at1.api.radio-browser.info'
  ];
  const clean = (st.name || '').replace(/\([^)]*\)/g, ' ').replace(/[^\p{L}\p{N}\s]/gu, ' ').replace(/\s+/g, ' ').trim();
  const words = clean.split(' ').filter(Boolean);
  const queries = [clean];
  if (words.length > 2) queries.push(words.slice(0, 2).join(' '));
  if (words.length > 1) queries.push(words[0]);

  for (const qText of queries) {
    if (!qText) continue;
    let arr = null;
    for (const host of mirrors) {
      try {
        const r = await fetch(`${host}/json/stations/search?name=${encodeURIComponent(qText)}&limit=8&hidebroken=true&order=clickcount&reverse=true`);
        if (r.ok) { arr = await r.json(); break; }
      } catch (_) {}
    }
    if (!Array.isArray(arr) || !arr.length) continue;
    for (const it of arr) {
      if (it.favicon && it.favicon.startsWith('http')) {
        try {
          if (await uploadLogoFromUrlToEsp(it.favicon, 'id=' + idx)) {
            if (!batchSilent) {
              logoCacheBust = Date.now();
              lastStationsVer = -1;
              lastRadioSig = '';
              fetchState();
            }
            return true;
          }
        } catch (_) {}
      }
    }
  }
  return false;
}
let logoBatchBusy = false;
async function autoMatchAllLogos(btn) {
  if (!radioCache.length || logoBatchBusy) return;
  const missing = radioCache.filter(s => !s.logo).length;
  const onlyMissing = (missing > 0 && missing < radioCache.length);
  const msg = onlyMissing
    ? `Подобрать недостающие логотипы (${missing} из ${radioCache.length} шт.)?`
    : `Подобрать логотипы для всех станций (${radioCache.length} шт.)?`;
  if (!confirm(msg)) return;
  logoBatchBusy = true;
  const orig = btn ? btn.textContent : '';
  let okCnt = 0;
  try {
    await loadRuLogoIndex();
    for (let i = 0; i < radioCache.length; i++) {
      if (onlyMissing && radioCache[i].logo) continue;
      if (btn) btn.textContent = `✨ ${i + 1}/${radioCache.length}`;
      if (await findAndUploadLogoForStation(i, true)) {
        okCnt++;
        // Бережная пауза между записями в LittleFS, чтобы не перегружать ESP32 и звук
        await new Promise(r => setTimeout(r, 140));
      }
    }
  } finally {
    logoBatchBusy = false;
    if (btn) btn.textContent = orig;
    logoCacheBust = Date.now();
    lastStationsVer = -1;
    lastRadioSig = '';
    fetchState();
  }
  alert(`Готово! Загружено логотипов: ${okCnt} из ${onlyMissing ? missing : radioCache.length}`);
}
async function setStationGenre(idx, g) {
  const st = radioCache[idx];
  if (!st) return;
  st.genre = g;
  populateRadioGenres();
  renderRadioList(true);
  await fetch(`/api/station/genre?id=${idx}&genre=${encodeURIComponent(g)}`, { method: 'POST' });
  lastStationsVer = -1;
  fetchState();
}
function closeGenrePicker() {
  const old = $('genrePickerPop');
  if (old) old.remove();
}
function openGenrePicker(ev, idx) {
  ev.stopPropagation();
  closeGenrePicker();
  const st = radioCache[idx];
  if (!st) return;
  const pop = document.createElement('div');
  pop.id = 'genrePickerPop';
  pop.style.cssText = 'position:fixed;z-index:9999;background:#0f1d33;border:1px solid #38bdf8;border-radius:10px;padding:6px;box-shadow:0 8px 24px rgba(0,0,0,0.65);max-height:260px;overflow-y:auto;min-width:165px;';
  const opts = getAllGenreOptions();
  const cur = (st.genre || '').toLowerCase();
  const mkBtn = (label, val, accent) => {
    const b = document.createElement('button');
    b.type = 'button';
    b.textContent = label;
    const isCur = (val !== '__CUSTOM__' && val.toLowerCase() === cur);
    b.style.cssText = `display:block;width:100%;text-align:left;padding:7px 10px;margin:2px 0;border:none;border-radius:7px;font-size:0.84rem;cursor:pointer;background:${isCur ? '#0284c7' : 'transparent'};color:${accent || (isCur ? '#fff' : '#e2e8f0')};`;
    b.onclick = () => {
      closeGenrePicker();
      if (val === '__CUSTOM__') {
        const custom = prompt(`Свой жанр для «${st.name}»:`, st.genre || '');
        if (custom !== null) setStationGenre(idx, custom.trim());
      } else {
        setStationGenre(idx, val);
      }
    };
    return b;
  };
  pop.appendChild(mkBtn('— Без жанра —', '', '#94a3b8'));
  opts.forEach(g => pop.appendChild(mkBtn(g, g)));
  pop.appendChild(mkBtn('✎ Свой жанр…', '__CUSTOM__', '#7dd3fc'));
  document.body.appendChild(pop);
  const r = ev.target.getBoundingClientRect();
  const left = Math.min(window.innerWidth - 180, Math.max(8, r.left));
  const top = (r.bottom + 260 > window.innerHeight) ? Math.max(8, r.top - 264) : (r.bottom + 4);
  pop.style.left = left + 'px';
  pop.style.top = top + 'px';
  setTimeout(() => document.addEventListener('click', closeGenrePicker, { once: true }), 0);
}
async function moveStation(idx, dir) {
  const dst = idx + dir;
  if (dst < 0 || dst >= radioCache.length) return;
  const tmp = radioCache[idx];
  radioCache[idx] = radioCache[dst];
  radioCache[dst] = tmp;
  if (radioCurrent === idx) radioCurrent = dst;
  else if (radioCurrent === dst) radioCurrent = idx;
  renderRadioList(true);
  await fetch(`/api/station/move?id=${idx}&dir=${dir}`, { method: 'POST' });
  fetchState();
}
async function delStation(idx) {
  await fetch(`/api/del?id=${idx}`, { method: 'POST' });
  lastRadioSig = '';
  fetchState();
}
async function resetDefaultStations() {
  if (!confirm('Заменить текущий список радиостанций на заводской (53 проверенные станции)?')) return;
  const stEl = $('radioImportStatus');
  if (stEl) stEl.textContent = 'Загружаю заводской список...';
  const r = await fetch('/api/stations/reset', { method: 'POST' });
  lastStationsVer = -1;
  lastRadioSig = '';
  if (stEl) stEl.textContent = r.ok ? 'Заводской список станций восстановлен!' : 'Ошибка сброса списка.';
  fetchState();
}
async function clearAllStations() {
  if (!confirm('Удалить ВСЕ радиостанции из списка?')) return;
  const stEl = $('radioImportStatus');
  if (stEl) stEl.textContent = 'Очищаю список...';
  await fetch('/api/stations/clear', { method: 'POST' });
  lastRadioSig = '';
  if (stEl) stEl.textContent = 'Список радиостанций очищен.';
  fetchState();
}
function exportRadioPlaylist() {
  if (!radioCache || !radioCache.length) return alert('Список станций пуст');
  const lines = ['#EXTM3U'];
  radioCache.forEach(s => {
    const grp = s.genre ? ` group-title="${s.genre.replace(/"/g, '')}"` : '';
    lines.push(`#EXTINF:-1${grp},${s.name || 'Radio'}`);
    lines.push(s.url || '');
  });
  const blob = new Blob([lines.join('\r\n') + '\r\n'], { type: 'audio/x-mpegurl;charset=utf-8' });
  const a = document.createElement('a');
  a.href = URL.createObjectURL(blob);
  a.download = 'wifi_radio_stations.m3u';
  a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 1500);
}
async function importRadioPlaylist(input) {
  const file = input && input.files && input.files[0];
  if (!file) return;
  const stEl = $('radioImportStatus');
  if (stEl) stEl.textContent = `Читаю ${file.name}...`;
  try {
    const buf = await file.arrayBuffer();
    let text = '';
    try {
      text = new TextDecoder('utf-8', { fatal: true }).decode(buf);
    } catch (_) {
      text = new TextDecoder('windows-1251').decode(buf);
    }
    text = text.replace(/^\uFEFF/, '');
    const rawLines = text.replace(/\r\n/g, '\n').replace(/\r/g, '\n').split('\n');
    const parsed = [];
    const lowName = (file.name || '').toLowerCase();
    const trimmedText = text.trim();
    if (lowName.endsWith('.json') || trimmedText.startsWith('{') || trimmedText.startsWith('[')) {
      try {
        const obj = JSON.parse(trimmedText);
        if (obj && typeof obj.stationsTxt === 'string') {
          obj.stationsTxt.replace(/\r\n/g, '\n').split('\n').forEach(l => {
            const p = l.trim().split('|');
            if (p.length >= 2 && /^https?:\/\//i.test(p[1].trim())) {
              parsed.push({ name: p[0].trim(), url: p[1].trim(), fav: (p[2] || '').trim() === '1', genre: (p[3] || '').trim() });
            }
          });
        }
        const arr = Array.isArray(obj) ? obj : (obj && Array.isArray(obj.stations) ? obj.stations : null);
        if (arr) {
          arr.forEach(it => {
            if (it && typeof it.url === 'string' && /^https?:\/\//i.test(it.url.trim())) {
              parsed.push({ name: String(it.name || it.title || it.url).trim(), url: it.url.trim(), fav: !!(it.fav || it.favorite), genre: String(it.genre || '').trim() });
            }
          });
        }
      } catch (_) {}
    } else if (lowName.endsWith('.pls') || /^\[playlist\]/i.test(trimmedText)) {
      const files = {}, titles = {};
      rawLines.forEach(l => {
        const mf = l.match(/^\s*File(\d+)\s*=\s*(.+)$/i);
        if (mf) files[mf[1]] = mf[2].trim();
        const mt = l.match(/^\s*Title(\d+)\s*=\s*(.+)$/i);
        if (mt) titles[mt[1]] = mt[2].trim();
      });
      Object.keys(files).sort((a, b) => Number(a) - Number(b)).forEach(k => {
        const u = files[k];
        if (/^https?:\/\//i.test(u)) parsed.push({ name: titles[k] || ('Station ' + k), url: u });
      });
    } else {
      let pendingName = '', pendingGenre = '';
      for (const raw of rawLines) {
        const line = raw.trim();
        if (!line) continue;
        if (line.startsWith('#EXTINF')) {
          const gm = line.match(/group-title="([^"]+)"/i);
          pendingGenre = gm ? gm[1].trim() : '';
          const comma = line.indexOf(',');
          pendingName = (comma >= 0) ? line.slice(comma + 1).trim() : '';
          continue;
        }
        if (line.startsWith('#')) continue;
        if (!/https?:\/\//i.test(line)) continue;

        let name = '', url = '', genre = '', fav = false;
        // 10-колоночный формат radionet_stations_all.csv:
        // id,title,country_id,country_name,city,style_id,style_name,frequency,url,logo_id
        if (!line.includes('\t') && line.includes(',')) {
          const cp = line.split(',');
          if (cp.length >= 9 && /^\d+$/.test(cp[0].trim()) && /https?:\/\//i.test(cp[8])) {
            name = cp[1].trim().replace(/^["']|["']$/g, '');
            const gRaw = (cp[6] || '').trim().replace(/^["']|["']$/g, '');
            if (gRaw && !/^style_\d+$/i.test(gRaw) && gRaw !== 'General/Talk') genre = gRaw;
            const rawUrls = cp[8].trim().replace(/^["']|["']$/g, '');
            const candidates = rawUrls.split('&').map(part => {
              const p = part.trim();
              const hashIdx = p.indexOf('#');
              if (hashIdx > 0 && /^\d+$/.test(p.slice(0, hashIdx))) {
                return { br: parseInt(p.slice(0, hashIdx), 10) || 0, u: p.slice(hashIdx + 1).trim() };
              }
              return { br: 128, u: p };
            }).filter(x => /^https?:\/\//i.test(x.u));
            if (candidates.length) {
              // Выбираем оптимальный битрейт 128..192 (или ближайший <= 256)
              const pref = candidates.filter(x => x.br >= 96 && x.br <= 256).sort((a, b) => Math.abs(a.br - 160) - Math.abs(b.br - 160));
              url = (pref[0] || candidates[0]).u;
            }
          }
        }
        // 5-колоночный формат ёRadio: Name \t URL \t ovol \t genre \t fav
        if (!url && line.includes('\t')) {
          const tp = line.split('\t').map(p => p.trim());
          if (tp.length >= 4 && /^https?:\/\//i.test(tp[1])) {
            name = tp[0];
            url = tp[1];
            genre = tp[3] || '';
            fav = (tp.length >= 5 && (tp[4] === '1' || tp[4].toLowerCase() === 'true'));
          }
        }
        if (!url) {
          for (const sep of ['\t', '|', ';', ',']) {
            if (!line.includes(sep)) continue;
            const parts = line.split(sep).map(p => p.trim().replace(/^["']|["']$/g, ''));
            const uIdx = parts.findIndex(p => /^https?:\/\//i.test(p));
            if (uIdx >= 0) {
              url = parts[uIdx];
              const textParts = parts.filter((p, i) => i !== uIdx && p.length > 0 && !/^-?\d+$/.test(p));
              name = textParts[0] || parts.find((p, i) => i !== uIdx && p.length > 0) || '';
              if (textParts.length >= 2) genre = textParts[1];
              break;
            }
          }
        }
        if (!url) {
          const m = line.match(/(https?:\/\/[^\s"'<>]+)/i);
          if (m) {
            url = m[1].replace(/[;,]+$/, '');
            const rest = (line.slice(0, m.index) + ' ' + line.slice(m.index + m[0].length))
              .replace(/^[\s\-–—=:,;|"']+|[\s\-–—=:,;|"']+$/g, '')
              .trim();
            name = rest;
          }
        }
        if (url && /^https?:\/\//i.test(url)) {
          if (!name) name = pendingName;
          if (!genre) genre = pendingGenre;
          if (!name) {
            try { name = new URL(url).hostname.replace(/^www\./, ''); } catch (_) { name = 'Radio'; }
          }
          parsed.push({ name, url, fav, genre });
          pendingName = '';
          pendingGenre = '';
        }
      }
    }
    if (!parsed.length) {
      if (stEl) stEl.textContent = 'В файле не найдено ни одной ссылки http:// или https://';
      input.value = '';
      return;
    }
    const replace = $('radioImportReplace') && $('radioImportReplace').checked ? '1' : '0';
    const payload = parsed.slice(0, 500).map(s => {
      const n = (s.name || 'Radio').replace(/[\r\n|]+/g, ' ').trim();
      const g = (s.genre || '').replace(/[\r\n|]+/g, ' ').trim();
      return `${n}|${s.url}|${s.fav ? '1' : '0'}${g ? ('|' + g) : ''}`;
    }).join('\n');
    if (stEl) stEl.textContent = `Загружаю ${Math.min(parsed.length, 500)} станций на ESP32...`;
    const r = await fetch(`/api/stations/import?replace=${replace}`, {
      method: 'POST',
      headers: { 'Content-Type': 'text/plain; charset=utf-8' },
      body: payload
    });
    if (r.ok) {
      const res = await r.json();
      if (stEl) stEl.textContent = `Готово! Добавлено: ${res.added}, всего станций: ${res.total}.`;
      lastStationsVer = -1;
      lastRadioSig = '';
      fetchState();
    } else {
      if (stEl) stEl.textContent = 'Ошибка загрузки плейлиста на устройство.';
    }
  } catch (e) {
    if (stEl) stEl.textContent = 'Ошибка чтения файла: ' + e.message;
  }
  input.value = '';
}
async function playStation(idx) {
  await ensureActiveMode('radio');
  await fetch(`/api/play?id=${idx}`, { method: 'POST' });
  lastRadioSig = '';
  fetchState();
}
async function toggleFavStation(idx, val) {
  await fetch(`/api/fav?id=${idx}&v=${val}`, { method: 'POST' });
  lastRadioSig = '';
  fetchState();
}
function onVolInput(v) {
  volDragging = true;
  $('volVal').textContent = Math.round(v * 100 / 21);
  if (volTimer) clearTimeout(volTimer);
  volTimer = setTimeout(() => {
    fetch(`/api/vol?v=${v}`, { method: 'POST' }).catch(() => {});
  }, 120);
}
async function setVol(v) {
  if (volTimer) { clearTimeout(volTimer); volTimer = null; }
  $('volVal').textContent = Math.round(v * 100 / 21);
  try {
    await fetch(`/api/vol?v=${v}`, { method: 'POST' });
  } finally {
    volDragging = false;
  }
}
async function toggleStandby() { await fetch('/api/standby', { method: 'POST' }); fetchState(); }
async function toggleCurrentFav() {
  await fetch('/api/fav/current', { method: 'POST' });
  lastRadioSig = '';
  lastYmSig = '';
  mrLastVer = -1;
  sdLastVer = -1;
  fetchState();
}
async function toggleAmp() { await fetch('/api/amp/toggle', { method: 'POST' }); fetchState(); }

async function loadWifiList() {
  const el = $('wifiSavedList');
  try {
    const res = await fetch('/api/wifi/list');
    const nets = await res.json();
    if (!nets || nets.length === 0) { el.innerHTML = '<div class="st-url">Нет сохранённых сетей</div>'; return; }
    el.innerHTML = nets.map((n, idx) => `
      <div class="station-item">
        <div class="st-info"><div class="st-name">${idx + 1}. ${escapeHtml(n.ssid)}</div></div>
        <div class="st-actions"><button class="del" onclick="delWifiNet(${idx})">✕</button></div>
      </div>`).join('');
  } catch (e) {}
}
async function addWifiNet(doConn) {
  const ssid = $('wifiSsidIn').value.trim();
  const pass = $('wifiPassIn').value;
  if (!ssid) return alert('Введите имя сети (SSID)');
  await fetch('/api/wifi/save', {
    method: 'POST',
    headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
    body: 'ssid=' + encodeURIComponent(ssid) + '&pass=' + encodeURIComponent(pass) + '&connect=' + (doConn ? '1' : '0')
  });
  $('wifiSsidIn').value = '';
  $('wifiPassIn').value = '';
  $('wifiSaveMsg').textContent = doConn ? ('Переподключение к ' + ssid + '...') : ('Сеть ' + ssid + ' сохранена');
  loadWifiList();
}
async function delWifiNet(idx) { await fetch('/api/wifi/del?id=' + idx, { method: 'POST' }); loadWifiList(); }

/* Книга в ухе */
let bookOpenShelfUrl = '';    // URL раскрытой карточки книги на полке
let bookShelfData = [];       // кэш полки
let bookOpenChapters = [];    // главы раскрытой книги
let bookChaptersBusy = false; // идёт фоновая подгрузка глав
let bookChaptersPoll = null;  // таймер опроса глав
let bookShelfSig = '';        // сигнатура для избежания лишних перерисовок
let bookActiveUrl = '';       // URL текущей играющей книги (из /api/state)
let bookLastBusy = false;     // предыдущее состояние bookBusy
let bookNowCoverUrl = '';     // кэш URL обложки в блоке «Сейчас слушаете»

function fmtBookSec(sec) {
  sec = Math.max(0, Math.floor(Number(sec) || 0));
  const h = Math.floor(sec / 3600);
  const m = Math.floor((sec % 3600) / 60);
  const s = sec % 60;
  const pad = n => (n < 10 ? '0' + n : '' + n);
  return h > 0 ? `${h}:${pad(m)}:${pad(s)}` : `${m}:${pad(s)}`;
}

function setBookStatus(text, cls) {
  const el = $('bookStatusMsg');
  if (!el) return;
  el.textContent = text;
  el.className = 'book-status-line' + (cls ? (' ' + cls) : '');
}

function updateBookNowUi(data) {
  const isBook = (data.mode === 'book');
  const busy = !!data.bookBusy;
  const hasBook = !!(data.bookTitle || data.bookUrl);
  bookActiveUrl = data.bookUrl || '';

  const playBtn = $('bookPlayBtn');
  if (playBtn) playBtn.innerHTML = data.paused ? SVG_PLAY : SVG_PAUSE;

  const openBtn = $('bookOpenBtn');
  if (openBtn) openBtn.disabled = busy;

  const box = $('bookNowBox');
  if (box) {
    if (hasBook || busy) {
      box.style.display = 'flex';
      $('bookNowTitle').textContent = data.bookTitle || (busy ? 'Загрузка книги…' : '—');
      $('bookNowAuthor').textContent = data.bookAuthor || '';
      const ch = Number(data.bookChapter) || 0;
      const tot = Number(data.bookChapterCount) || 0;
      $('bookNowChCount').textContent = tot > 0 ? `Глава ${ch} из ${tot}` : '';
      $('bookNowCh').textContent = data.bookChapterTitle || (busy ? (data.bookStatus || 'Загрузка…') : '');

      const badge = $('bookNowBadge');
      if (busy) {
        badge.textContent = 'Загрузка…';
        badge.className = 'book-now-badge busy';
      } else if (!isBook || data.standby) {
        badge.textContent = 'На паузе';
        badge.className = 'book-now-badge paused';
      } else if (data.paused) {
        badge.textContent = 'Пауза';
        badge.className = 'book-now-badge paused';
      } else {
        badge.textContent = 'Читаю';
        badge.className = 'book-now-badge';
      }

      const elap = Number(data.bookElapsed) || 0;
      const dur = Number(data.bookDuration) || 0;
      const pct = dur > 0 ? Math.min(100, Math.round((elap * 100) / dur)) : 0;
      $('bookProgFill').style.width = pct + '%';
      $('bookTimeElapsed').textContent = fmtBookSec(elap);
      $('bookTimeTotal').textContent = dur > 0 ? fmtBookSec(dur) : '--:--';

      const covUrl = data.bookCover || '';
      if (covUrl !== bookNowCoverUrl) {
        bookNowCoverUrl = covUrl;
        const covEl = $('bookNowCover');
        if (covUrl) {
          covEl.innerHTML = `<img src="${escapeHtml(covUrl)}" alt="" onerror="this.parentNode.textContent='📖'">`;
        } else {
          covEl.textContent = '📖';
        }
      }
    } else {
      box.style.display = 'none';
    }
  }

  if (busy && data.bookStatus) {
    setBookStatus(data.bookStatus, 'busy');
  } else if (bookLastBusy && !busy) {
    if (data.bookStatus && data.bookStatus.toLowerCase().includes('ошиб')) {
      setBookStatus(data.bookStatus, 'err');
    } else if (data.bookTitle) {
      setBookStatus('Открыто: ' + data.bookTitle, 'ok');
    }
    loadBookChapters(true);
  }
  bookLastBusy = busy;
  if (bookShelfData.length && viewMode === 'book') renderBookShelf(bookShelfData);
}

let bookSearchPollTimer = null;
function closeBookSearch() {
  if (bookSearchPollTimer) { clearTimeout(bookSearchPollTimer); bookSearchPollTimer = null; }
  if ($('bookSearchWrap')) $('bookSearchWrap').style.display = 'none';
}
function bookSmartSubmit() {
  const input = $('bookUrlInput');
  const val = (input ? input.value : '').trim();
  if (!val) return setBookStatus('Введите название книги, автора или ссылку knigavuhe.org/book/...', 'err');
  if (/^https?:\/\//i.test(val) || /knigavuhe\.org\/book\//i.test(val)) {
    closeBookSearch();
    bookOpenUrl(val);
  } else {
    searchKnigaVUhe(val);
  }
}
async function searchKnigaVUhe(query, pollCount = 0) {
  const q = (query || '').trim();
  if (q.length < 2) return setBookStatus('Введите минимум 2 символа для поиска', 'err');
  if (pollCount === 0) {
    if (bookSearchPollTimer) { clearTimeout(bookSearchPollTimer); bookSearchPollTimer = null; }
    setBookStatus('Ищу на knigavuhe.org: «' + q + '»…', 'busy');
    if ($('bookSearchWrap')) $('bookSearchWrap').style.display = 'block';
    if ($('bookSearchHead')) $('bookSearchHead').textContent = '🔍 Поиск: «' + q + '»…';
    if ($('bookSearchResults')) $('bookSearchResults').innerHTML = '<div class="card-desc" style="padding:10px;">Загрузка результатов с knigavuhe.org…</div>';
  }
  try {
    const r = await fetch('/api/book/search?q=' + encodeURIComponent(q), { cache: 'no-store' });
    const d = await r.json();
    if (d.busy) {
      if (pollCount < 22) {
        bookSearchPollTimer = setTimeout(() => searchKnigaVUhe(q, pollCount + 1), 650);
      } else {
        setBookStatus('Поиск занял слишком много времени — попробуйте ещё раз', 'err');
      }
      return;
    }
    if (!d.ok) {
      const err = d.err || 'Ошибка поиска на knigavuhe.org';
      setBookStatus(err, 'err');
      if ($('bookSearchResults')) $('bookSearchResults').innerHTML = `<div class="card-desc" style="padding:10px;color:#fca5a5;">${escapeHtml(err)}</div>`;
      return;
    }
    const items = Array.isArray(d.items) ? d.items : [];
    if ($('bookSearchHead')) $('bookSearchHead').textContent = `Найдено книг: ${items.length}`;
    if (!items.length) {
      setBookStatus('По запросу «' + q + '» ничего не найдено', 'err');
      if ($('bookSearchResults')) $('bookSearchResults').innerHTML = '<div class="card-desc" style="padding:10px;">Ничего не найдено. Попробуйте другое название или автора.</div>';
      return;
    }
    setBookStatus(`Найдено ${items.length} книг — нажмите «▶ Слушать»`, 'ok');
    window._bookSearchItems = items;
    $('bookSearchResults').innerHTML = items.map((it, i) => {
      const cov = it.cover
        ? `<img src="${escapeHtml(it.cover)}" loading="lazy" style="width:44px;height:62px;object-fit:cover;border-radius:6px;flex:0 0 44px;border:1px solid #4a3b28;" onerror="this.style.display='none'">`
        : `<div style="width:44px;height:62px;border-radius:6px;flex:0 0 44px;background:#2a2117;display:flex;align-items:center;justify-content:center;font-size:20px;">📖</div>`;
      const meta = [it.author, it.reader ? ('🎙 ' + it.reader) : '', it.dur ? ('⏱ ' + it.dur) : ''].filter(Boolean).join(' · ');
      return `<div class="book-card-row" style="display:flex;align-items:center;gap:10px;padding:7px 6px;border-bottom:1px solid #2b2218;">
        ${cov}
        <div style="flex:1;min-width:0;">
          <div style="font-weight:600;color:#f3dfc1;font-size:0.88rem;line-height:1.25;overflow:hidden;text-overflow:ellipsis;display:-webkit-box;-webkit-line-clamp:2;-webkit-box-orient:vertical;">${escapeHtml(it.title)}</div>
          ${meta ? `<div style="font-size:0.75rem;color:#b5a389;margin-top:3px;line-height:1.3;">${escapeHtml(meta)}</div>` : ''}
        </div>
        <button class="ok" style="flex:0 0 auto;padding:6px 10px;min-height:34px;font-size:0.8rem;" onclick="pickBookSearchItem(${i})">▶</button>
      </div>`;
    }).join('');
  } catch (e) {
    setBookStatus('Ошибка связи при поиске', 'err');
  }
}
function pickBookSearchItem(idx) {
  const it = window._bookSearchItems && window._bookSearchItems[idx];
  if (!it || !it.url) return;
  bookOpenUrl(it.url);
}
async function bookOpenUrl(url) {
  const input = $('bookUrlInput');
  const u = (url || (input ? input.value.trim() : '')).trim();
  if (!u) return setBookStatus('Введите ссылку на книгу с knigavuhe.org', 'err');
  setBookStatus('Загружаю книгу с knigavuhe.org…', 'busy');
  try {
    const r = await fetch('/api/book/open?url=' + encodeURIComponent(u), { method: 'POST' });
    const d = await r.json();
    if (!r.ok || d.ok === false) {
      setBookStatus(d.err || 'Не удалось открыть ссылку', 'err');
      return;
    }
    if (!url && input) input.value = '';
    setBookStatus(d.busy ? 'Загружаю список глав…' : 'Запуск воспроизведения…', 'busy');
    bookLastBusy = true;
    setTimeout(fetchState, 350);
  } catch (e) {
    setBookStatus('Ошибка связи с устройством', 'err');
  }
}

async function bookCmd(c) {
  try {
    await fetch('/api/book/cmd?c=' + encodeURIComponent(c), { method: 'POST' });
    setTimeout(fetchState, c === 'pause' ? 150 : 400);
  } catch (e) {}
}

async function bookDelShelfIdx(idx) {
  const b = bookShelfData[idx];
  if (!b) return;
  if (!confirm(`Удалить «${b.title}» с полки?`)) return;
  try {
    await fetch('/api/book/del?url=' + encodeURIComponent(b.url), { method: 'POST' });
    if (bookOpenShelfUrl === b.url) {
      bookOpenShelfUrl = '';
      bookOpenChapters = [];
      bookChaptersBusy = false;
      if (bookChaptersPoll) { clearTimeout(bookChaptersPoll); bookChaptersPoll = null; }
    }
    await loadBookChapters(true);
  } catch (e) {}
}

async function bookPlayChapter(url, chIdx) {
  setBookStatus('Запуск главы ' + (chIdx + 1) + '…', 'busy');
  try {
    const r = await fetch('/api/book/play?url=' + encodeURIComponent(url) + '&idx=' + chIdx, { method: 'POST' });
    const d = await r.json();
    if (!r.ok || d.ok === false) {
      setBookStatus(d.err || 'Не удалось запустить главу', 'err');
      return;
    }
    bookLastBusy = !!d.busy;
    setTimeout(fetchState, 350);
  } catch (e) {
    setBookStatus('Ошибка запуска главы', 'err');
  }
}

function bookPlayShelfIdx(ev, idx) {
  if (ev) ev.stopPropagation();
  const b = bookShelfData[idx];
  if (!b) return;
  const chIdx = Math.max(0, (Number(b.ch) || 1) - 1);
  bookPlayChapter(b.url, chIdx);
}

async function loadBookChapters(force) {
  const now = Date.now();
  if (!force && now - bookShelfLastMs < 2000) return;
  bookShelfLastMs = now;
  try {
    const r = await fetch('/api/book/shelf');
    const d = await r.json();
    bookShelfData = d.books || [];
    const cnt = $('bookShelfCount');
    if (cnt) cnt.textContent = String(bookShelfData.length);
    renderBookShelf(bookShelfData);
  } catch (e) {}
}

async function fetchShelfChapters(url, attempt) {
  if (bookOpenShelfUrl !== url) return;
  try {
    const r = await fetch('/api/book/chapters?url=' + encodeURIComponent(url));
    const d = await r.json();
    if (bookOpenShelfUrl !== url) return;
    if (d.busy && (!d.chapters || !d.chapters.length)) {
      bookChaptersBusy = true;
      renderBookShelf(bookShelfData);
      if (attempt < 20) {
        bookChaptersPoll = setTimeout(() => fetchShelfChapters(url, attempt + 1), 700);
      } else {
        bookChaptersBusy = false;
        renderBookShelf(bookShelfData);
      }
      return;
    }
    bookChaptersBusy = false;
    bookOpenChapters = d.chapters || [];
    renderBookShelf(bookShelfData);
  } catch (e) {
    bookChaptersBusy = false;
    bookOpenChapters = [];
    renderBookShelf(bookShelfData);
  }
}

// Нажатие на карточку книги: раскрыть/свернуть список глав + кнопку удалить
function bookToggleShelfIdx(idx) {
  const b = bookShelfData[idx];
  if (!b) return;
  if (bookChaptersPoll) { clearTimeout(bookChaptersPoll); bookChaptersPoll = null; }
  if (bookOpenShelfUrl === b.url) {
    bookOpenShelfUrl = '';
    bookOpenChapters = [];
    bookChaptersBusy = false;
    renderBookShelf(bookShelfData);
    return;
  }
  bookOpenShelfUrl = b.url;
  bookOpenChapters = [];
  bookChaptersBusy = true;
  renderBookShelf(bookShelfData);
  fetchShelfChapters(b.url, 0);
}

function renderBookShelf(books) {
  const sig = JSON.stringify([books, bookOpenShelfUrl, bookActiveUrl, bookChaptersBusy, bookOpenChapters.length]);
  if (sig === bookShelfSig) return;
  bookShelfSig = sig;
  if (!books.length) {
    $('bookShelf').innerHTML = `<div class="card-desc">Полка пуста — вставьте ссылку с knigavuhe.org выше.</div>`;
    return;
  }
  $('bookShelf').innerHTML = books.map((b, i) => {
    const opened = (bookOpenShelfUrl === b.url);
    const isAct = (bookActiveUrl && bookActiveUrl === b.url);
    const tot = Math.max(1, Number(b.total) || 1);
    const ch = Math.max(1, Number(b.ch) || 1);
    const pct = Math.min(100, Math.round((ch * 100) / tot));
    const covHtml = b.cover
      ? `<img src="${escapeHtml(b.cover)}" alt="" loading="lazy" onerror="this.parentNode.textContent='📖'">`
      : '📖';
    let html = `<div class="book-shelf-item${isAct ? ' active' : ''}">
      <div class="book-card-row" onclick="bookToggleShelfIdx(${i})">
        <div class="book-mini-cov">${covHtml}</div>
        <div class="book-card-info">
          <div class="book-card-title">${escapeHtml(b.title)}${isAct ? '<span class="active-badge">●</span>' : ''}</div>
          ${b.author ? `<div class="book-card-author">${escapeHtml(b.author)}</div>` : ''}
          <div class="book-card-progress">
            <span>${opened ? '▾' : '▸'} Глава ${ch} из ${tot}</span>
            <span class="book-card-bar"><i style="width:${pct}%"></i></span>
          </div>
        </div>
        <button class="book-card-play" onclick="bookPlayShelfIdx(event,${i})" title="Слушать с сохранённой главы">${SVG_PLAY}</button>
      </div>`;
    if (opened) {
      let chaptersHtml = '';
      if (bookOpenChapters.length) {
        chaptersHtml = bookOpenChapters.map(c => {
          const isCur = (ch - 1 === c.idx);
          const durStr = c.dur > 0 ? fmtBookSec(c.dur) : '';
          return `<button class="book-chapter-item${isCur ? ' current' : ''}" onclick="bookPlayChapter(bookShelfData[${i}].url,${c.idx})">
            <span class="book-chapter-name">${isCur ? '▶ ' : ''}${c.idx + 1}. ${escapeHtml(c.title)}</span>
            ${durStr ? `<span class="book-chapter-dur">${durStr}</span>` : ''}
          </button>`;
        }).join('');
      } else if (bookChaptersBusy) {
        chaptersHtml = `<div class="card-desc" style="padding:10px 6px; color:#7dd3fc;">Загружаю список глав…</div>`;
      } else {
        chaptersHtml = `<div class="card-desc" style="padding:10px 6px;">Не удалось загрузить список глав. Попробуйте нажать ▶.</div>`;
      }
      html += `<div class="book-chapters-wrap">
        <div class="book-chapters-list">${chaptersHtml}</div>
        <button class="book-del-btn" onclick="bookDelShelfIdx(${i})">✕ Удалить книгу с полки</button>
      </div>`;
    }
    html += `</div>`;
    return html;
  }).join('');
}

/* Аудиокниги (microSD / USB) */
let lbookMedia = 'sd';
let lbookBrowseCurPath = '/';
let lbookBrowseLoaded = false;
let lbookBrowseDirs = [];
let lbookShelfData = [];
let lbookShelfLastMs = 0;
let lbookShelfSig = '';
let lbookOpenKey = '';
let lbookOpenChapters = [];
let lbookActiveKey = '';

function setLbookStatus(text, cls) {
  const el = $('lbookStatusMsg');
  if (!el) return;
  el.textContent = text;
  el.className = 'book-status-line' + (cls ? (' ' + cls) : '');
}

function updateLbookNowUi(data) {
  const isLb = (data.mode === 'lbook');
  const hasBook = !!(data.lbookTitle && data.lbookPath);
  lbookActiveKey = hasBook ? ((data.lbookUsb ? 'usb:' : 'sd:') + data.lbookPath) : '';

  const playBtn = $('lbookPlayBtn');
  if (playBtn) playBtn.innerHTML = data.paused ? SVG_PLAY : SVG_PAUSE;

  const box = $('lbookNowBox');
  if (box) {
    if (hasBook) {
      box.style.display = 'flex';
      $('lbookNowTitle').textContent = data.lbookTitle || '—';
      $('lbookNowMedia').textContent = (data.lbookUsb ? 'USB-накопитель · ' : 'microSD · ') + (data.lbookPath || '');
      const ch = Number(data.lbookChapter) || 0;
      const tot = Number(data.lbookChapterCount) || 0;
      $('lbookNowChCount').textContent = tot > 0 ? `Глава ${ch} из ${tot}` : '';
      $('lbookNowCh').textContent = data.lbookChapterTitle || '';
      const badge = $('lbookNowBadge');
      if (!isLb || data.standby || data.paused) {
        badge.textContent = 'Пауза';
        badge.className = 'book-now-badge paused';
      } else {
        badge.textContent = 'Читаю';
        badge.className = 'book-now-badge';
      }
      const elap = Number(data.lbookElapsed) || 0;
      const dur = Number(data.lbookDuration) || 0;
      const pct = dur > 0 ? Math.min(100, Math.round((elap * 100) / dur)) : 0;
      $('lbookProgFill').style.width = pct + '%';
      $('lbookTimeElapsed').textContent = fmtBookSec(elap);
      $('lbookTimeTotal').textContent = dur > 0 ? fmtBookSec(dur) : '--:--';
    } else {
      box.style.display = 'none';
    }
  }
  const sdBtn = $('lbMediaSd'), usbBtn = $('lbMediaUsb');
  if (sdBtn) sdBtn.style.borderColor = (lbookMedia === 'sd') ? '#e6c07b' : '';
  if (usbBtn) usbBtn.style.borderColor = (lbookMedia === 'usb') ? '#e6c07b' : '';
  if (lbookShelfData.length && viewMode === 'lbook') renderLbookShelf(lbookShelfData);
}

function lbookSetMedia(m) {
  lbookMedia = (m === 'usb') ? 'usb' : 'sd';
  lbookBrowseCurPath = '/';
  lbookBrowse('/');
}

function lbookBrowseUp() {
  if (lbookBrowseCurPath === '/' || !lbookBrowseCurPath) return;
  let p = lbookBrowseCurPath.replace(/\/+$/, '');
  const sl = p.lastIndexOf('/');
  lbookBrowse(sl > 0 ? p.substring(0, sl) : '/');
}

async function lbookBrowse(path) {
  lbookBrowseLoaded = true;
  lbookBrowseCurPath = path || '/';
  const listEl = $('lbookBrowserList');
  if (listEl) listEl.innerHTML = '<div class="card-desc">Сканирование папок…</div>';
  try {
    const r = await fetch(`/api/lbook/browse?media=${lbookMedia}&path=${encodeURIComponent(lbookBrowseCurPath)}`);
    const d = await r.json();
    $('lbookBrowsePath').textContent = (lbookMedia === 'usb' ? 'USB:' : 'SD:') + (d.path || '/');
    $('lbUpBtn').disabled = (!d.path || d.path === '/');
    const openHere = $('lbOpenHereBtn');
    if (openHere) {
      openHere.style.display = (d.mounted && d.audioHere > 0) ? 'inline-block' : 'none';
      openHere.textContent = `📖 Слушать (${d.audioHere} гл.)`;
    }
    if (!d.mounted) {
      setLbookStatus(lbookMedia === 'usb' ? 'USB-флешка не подключена' : 'microSD карта не найдена', 'err');
      if (listEl) listEl.innerHTML = `<div class="card-desc">Вставьте ${lbookMedia === 'usb' ? 'USB-флешку' : 'карту microSD'} и нажмите кнопку носителя ещё раз.</div>`;
      return;
    }
    lbookBrowseDirs = d.dirs || [];
    if (!lbookBrowseDirs.length) {
      if (listEl) listEl.innerHTML = d.audioHere > 0
        ? `<div class="card-desc">В этой папке ${d.audioHere} аудиофайлов — нажмите «Слушать» выше.</div>`
        : `<div class="card-desc">Папка пуста</div>`;
      return;
    }
    listEl.innerHTML = lbookBrowseDirs.map((dir, i) => `
      <div class="station-item">
        <div class="st-info folder-row" onclick="lbookBrowse(lbookBrowseDirs[${i}].path)">
          <div class="folder-name">📁 ${escapeHtml(dir.name)}</div>
          ${dir.cnt > 0 ? `<div class="st-url" style="color:#e6c07b;">Аудиофайлов: ${dir.cnt}${dir.cnt >= 99 ? '+' : ''}</div>` : ''}
        </div>
        <div class="st-actions">
          <button class="sec-btn" onclick="lbookBrowse(lbookBrowseDirs[${i}].path)">Открыть</button>
          ${dir.cnt > 0 ? `<button class="play" title="Открыть папку как аудиокнигу" onclick="lbookOpenFolder(lbookBrowseDirs[${i}].path)">📖</button>` : ''}
        </div>
      </div>`).join('');
  } catch (e) {
    if (listEl) listEl.innerHTML = '<div class="card-desc">Ошибка чтения носителя</div>';
  }
}

async function lbookOpenFolder(path) {
  setLbookStatus('Открываю аудиокнигу…', 'busy');
  try {
    const r = await fetch(`/api/lbook/open?media=${lbookMedia}&path=${encodeURIComponent(path)}`, { method: 'POST' });
    const d = await r.json();
    if (!d.ok) {
      setLbookStatus(d.err || 'Не удалось открыть книгу', 'err');
      return;
    }
    setLbookStatus(`Открыто: ${d.title} (глав: ${d.chapters})`, 'ok');
    await loadLbookShelf(true);
    setTimeout(fetchState, 300);
  } catch (e) {
    setLbookStatus('Ошибка связи с устройством', 'err');
  }
}

async function lbookCmd(c) {
  try {
    await fetch('/api/lbook/cmd?c=' + encodeURIComponent(c), { method: 'POST' });
    setTimeout(fetchState, c === 'pause' ? 150 : 350);
  } catch (e) {}
}

async function lbookPlayChapter(media, path, chIdx) {
  try {
    await fetch(`/api/lbook/play?media=${encodeURIComponent(media)}&path=${encodeURIComponent(path)}&idx=${chIdx}`, { method: 'POST' });
    setTimeout(fetchState, 300);
  } catch (e) {}
}

function lbookPlayShelfIdx(ev, idx) {
  if (ev) ev.stopPropagation();
  const b = lbookShelfData[idx];
  if (!b) return;
  lbookMedia = b.media;
  lbookOpenFolder(b.path);
}

async function lbookDelShelfIdx(idx) {
  const b = lbookShelfData[idx];
  if (!b) return;
  if (!confirm(`Удалить «${b.title}» с полки? (Файлы на носителе не удаляются)`)) return;
  try {
    await fetch(`/api/lbook/del?media=${encodeURIComponent(b.media)}&path=${encodeURIComponent(b.path)}`, { method: 'POST' });
    if (lbookOpenKey === (b.media + ':' + b.path)) { lbookOpenKey = ''; lbookOpenChapters = []; }
    await loadLbookShelf(true);
  } catch (e) {}
}

async function loadLbookShelf(force) {
  const now = Date.now();
  if (!force && now - lbookShelfLastMs < 2000) return;
  lbookShelfLastMs = now;
  try {
    const r = await fetch('/api/lbook/shelf');
    const d = await r.json();
    lbookShelfData = d.books || [];
    const cnt = $('lbookShelfCount');
    if (cnt) cnt.textContent = String(lbookShelfData.length);
    renderLbookShelf(lbookShelfData);
  } catch (e) {}
}

async function lbookToggleShelfIdx(idx) {
  const b = lbookShelfData[idx];
  if (!b) return;
  const key = b.media + ':' + b.path;
  if (lbookOpenKey === key) {
    lbookOpenKey = '';
    lbookOpenChapters = [];
    renderLbookShelf(lbookShelfData);
    return;
  }
  lbookOpenKey = key;
  lbookOpenChapters = [];
  renderLbookShelf(lbookShelfData);
  try {
    const r = await fetch(`/api/lbook/chapters?media=${encodeURIComponent(b.media)}&path=${encodeURIComponent(b.path)}`);
    const d = await r.json();
    if (lbookOpenKey === key) {
      lbookOpenChapters = d.chapters || [];
      renderLbookShelf(lbookShelfData);
    }
  } catch (e) {}
}

function renderLbookShelf(books) {
  const sig = JSON.stringify([books, lbookOpenKey, lbookActiveKey, lbookOpenChapters.length]);
  if (sig === lbookShelfSig) return;
  lbookShelfSig = sig;
  if (!books.length) {
    $('lbookShelf').innerHTML = `<div class="card-desc">Полка пуста — выберите папку с аудиокнигой выше.</div>`;
    return;
  }
  $('lbookShelf').innerHTML = books.map((b, i) => {
    const key = b.media + ':' + b.path;
    const opened = (lbookOpenKey === key);
    const isAct = (lbookActiveKey && lbookActiveKey === key);
    const tot = Math.max(1, Number(b.total) || 1);
    const ch = Math.max(1, Number(b.ch) || 1);
    const pct = Math.min(100, Math.round((ch * 100) / tot));
    const tag = b.media === 'usb' ? 'USB' : 'SD';
    let html = `<div class="book-shelf-item${isAct ? ' active' : ''}">
      <div class="book-card-row" onclick="lbookToggleShelfIdx(${i})">
        <div class="book-mini-cov" style="font-size:0.78rem; font-weight:700;">${tag}</div>
        <div class="book-card-info">
          <div class="book-card-title">${escapeHtml(b.title)}${isAct ? '<span class="active-badge">●</span>' : ''}</div>
          <div class="book-card-author">${escapeHtml(b.path)}</div>
          <div class="book-card-progress">
            <span>${opened ? '▾' : '▸'} Глава ${ch} из ${tot}</span>
            <span class="book-card-bar"><i style="width:${pct}%"></i></span>
          </div>
        </div>
        <button class="book-card-play" onclick="lbookPlayShelfIdx(event,${i})" title="Слушать с сохранённого места">${SVG_PLAY}</button>
      </div>`;
    if (opened) {
      const chaptersHtml = lbookOpenChapters.length
        ? lbookOpenChapters.map(c => {
            const isCur = (ch - 1 === c.idx);
            return `<button class="book-chapter-item${isCur ? ' current' : ''}" onclick="lbookPlayChapter(lbookShelfData[${i}].media,lbookShelfData[${i}].path,${c.idx})">
              <span class="book-chapter-name">${isCur ? '▶ ' : ''}${c.idx + 1}. ${escapeHtml(c.title)}</span>
            </button>`;
          }).join('')
        : `<div class="card-desc" style="padding:10px 6px;">Нет доступных глав (проверьте носитель).</div>`;
      html += `<div class="book-chapters-wrap">
        <div class="book-chapters-list">${chaptersHtml}</div>
        <button class="book-del-btn" onclick="lbookDelShelfIdx(${i})">✕ Удалить с полки</button>
      </div>`;
    }
    html += `</div>`;
    return html;
  }).join('');
}

// --- Подкасты (RSS + iTunes Search) ---
let podSubsCache = [];
let podLastSig = '';
let podEpLastSig = '';

async function podSearch() {
  const q = ($('podSearchInput').value || '').trim();
  if (q.length < 2) { $('podSearchMsg').textContent = 'Введите минимум 2 символа'; return; }
  $('podSearchMsg').textContent = 'Поиск в iTunes...';
  try {
    await fetch(`/api/podcast/search?q=${encodeURIComponent(q)}`, { method: 'POST' });
    setTimeout(fetchState, 600);
  } catch (_) {}
}
async function podOpenRssInput() {
  const u = ($('podRssInput').value || '').trim();
  if (!u.startsWith('http')) { $('podSearchMsg').textContent = 'Нужна ссылка http:// или https://'; return; }
  $('podRssInput').value = '';
  await podOpenFeed(u);
}
async function podOpenFeed(url) {
  $('podSearchMsg').textContent = 'Загрузка RSS...';
  try {
    await fetch(`/api/podcast/open?url=${encodeURIComponent(url)}`, { method: 'POST' });
    podLastSig = ''; podEpLastSig = '';
    setTimeout(fetchState, 700);
  } catch (_) {}
}
async function podPlayEp(idx) {
  try {
    await fetch(`/api/podcast/play?idx=${idx}`, { method: 'POST' });
    podEpLastSig = '';
    setTimeout(fetchState, 500);
  } catch (_) {}
}
async function podCmd(c) {
  try {
    await fetch(`/api/podcast/cmd?c=${c}`, { method: 'POST' });
    setTimeout(fetchState, 350);
  } catch (_) {}
}
function updatePodNowUi(data) {
  const box = $('podProgBox');
  if (!box) return;
  const hasPod = !!(data.podTitle && Number(data.podTotal) > 0);
  if (hasPod) {
    box.style.display = 'block';
    const elap = Number(data.podElapsed) || 0;
    const dur = Number(data.podDuration) || 0;
    const pct = dur > 0 ? Math.min(100, Math.round((elap * 100) / dur)) : 0;
    if ($('podProgFill')) $('podProgFill').style.width = pct + '%';
    if ($('podTimeElapsed')) $('podTimeElapsed').textContent = fmtBookSec(elap);
    if ($('podTimeTotal')) $('podTimeTotal').textContent = dur > 0 ? fmtBookSec(dur) : '--:--';
  } else {
    box.style.display = 'none';
  }
}
async function seekByBar(ev, trackEl, fillId) {
  const rect = trackEl.getBoundingClientRect();
  if (!rect.width) return;
  const x = (ev.clientX !== undefined ? ev.clientX : (ev.touches && ev.touches[0] ? ev.touches[0].clientX : rect.left));
  const frac = Math.max(0, Math.min(0.995, (x - rect.left) / rect.width));
  const pct = Math.round(frac * 1000);
  const fill = $(fillId);
  if (fill) fill.style.width = Math.round(frac * 100) + '%';
  try {
    await fetch(`/api/seekto?pct=${pct}`, { method: 'POST' });
    setTimeout(fetchState, 400);
  } catch (_) {}
}
async function podDel(e, url) {
  if (e) e.stopPropagation();
  if (!confirm('Удалить подписку?')) return;
  try {
    await fetch(`/api/podcast/del?url=${encodeURIComponent(url)}`, { method: 'POST' });
    podLastSig = '';
    fetchState();
  } catch (_) {}
}
async function loadPodData(stateData) {
  try {
    const r = await fetch('/api/podcast/shelf');
    const d = await r.json();
    const sig = JSON.stringify([d.busy, d.searchBusy, d.searchErr, d.activeUrl, d.activeIdx, d.subs, d.search]);
    if (sig !== podLastSig) {
      podLastSig = sig;
      podSubsCache = d.subs || [];
      $('podSubCount').textContent = String(podSubsCache.length);
      if (d.searchBusy) {
        $('podSearchMsg').textContent = 'Поиск в iTunes...';
      } else if (d.busy) {
        $('podSearchMsg').textContent = 'Загрузка RSS-ленты...';
      } else if (d.searchErr) {
        $('podSearchMsg').textContent = d.searchErr;
      } else if ((d.search || []).length > 0) {
        $('podSearchMsg').textContent = `Найдено: ${d.search.length}`;
      }
      const sList = $('podSearchList');
      if ((d.search || []).length > 0) {
        sList.style.display = 'block';
        sList.innerHTML = d.search.map(s => `
          <div class="book-shelf-item">
            <div class="book-card-row" onclick="podOpenFeed('${escapeHtml(s.url)}')">
              <div class="book-mini-cov">${s.cover ? `<img src="${escapeHtml(s.cover)}" style="width:100%;height:100%;object-fit:cover;border-radius:6px;">` : '🎙'}</div>
              <div class="book-card-info">
                <div class="book-card-title">${escapeHtml(s.title)}</div>
                <div class="book-card-author">${escapeHtml(s.author || '')}</div>
              </div>
              <button class="book-card-play" title="Подписаться и слушать">${SVG_PLAY}</button>
            </div>
          </div>`).join('');
      } else {
        sList.style.display = 'none';
      }
      $('podSubsList').innerHTML = podSubsCache.length
        ? podSubsCache.map(s => {
            const isAct = (d.activeUrl && d.activeUrl === s.url);
            return `<div class="book-shelf-item${isAct ? ' active' : ''}">
              <div class="book-card-row" onclick="podOpenFeed('${escapeHtml(s.url)}')">
                <div class="book-mini-cov">${s.cover ? `<img src="${escapeHtml(s.cover)}" style="width:100%;height:100%;object-fit:cover;border-radius:6px;">` : '🎙'}</div>
                <div class="book-card-info">
                  <div class="book-card-title">${escapeHtml(s.title)}${isAct ? '<span class="active-badge">●</span>' : ''}</div>
                  <div class="book-card-author">${escapeHtml(s.ep || s.author || '')}</div>
                </div>
                <button class="sec-btn" style="padding:4px 8px;" onclick="podDel(event,'${escapeHtml(s.url)}')" title="Удалить">✕</button>
              </div>
            </div>`;
          }).join('')
        : `<div class="card-desc">Подписок пока нет — найдите подкаст выше или вставьте RSS-ссылку.</div>`;
    }
    const er = await fetch('/api/podcast/episodes');
    const ed = await er.json();
    const esig = JSON.stringify([ed.url, ed.cur, (ed.episodes || []).length]);
    if (esig !== podEpLastSig) {
      podEpLastSig = esig;
      const eps = ed.episodes || [];
      $('podEpHeader').textContent = ed.title ? `Выпуски: ${ed.title}` : 'Выпуски';
      $('podEpCount').textContent = eps.length ? String(eps.length) : '';
      $('podEpList').innerHTML = eps.length
        ? eps.map(ep => {
            const isCur = (ep.i === ed.cur);
            const dur = ep.d ? ` (${Math.floor(ep.d/60)}:${String(ep.d%60).padStart(2,'0')})` : '';
            return `<button class="book-chapter-item${isCur ? ' current' : ''}" onclick="podPlayEp(${ep.i})">
              <span class="book-chapter-name">${isCur ? '▶ ' : ''}${ep.i + 1}. ${escapeHtml(ep.t)}${dur}</span>
            </button>`;
          }).join('')
        : `<div class="card-desc">Откройте подкаст, чтобы увидеть выпуски.</div>`;
    }
  } catch (_) {}
}

// --- Торрент (TorrServer) ---
let torrInitLoaded = false;
let torrTracksCache = [];
let torrActiveTrackIdx = -1;
let torrPollTimer = null;

function torrRenderData(d) {
  const listEl = $('torrListEl');
  const trWrap = $('torrTracksWrap');
  const trEl = $('torrTracksEl');
  if (listEl) {
    const arr = d.torrents || [];
    if (!arr.length) {
      listEl.innerHTML = '<div class="st-url">Раздач пока нет — вставьте magnet-ссылку выше или добавьте в TorrServe на телефоне.</div>';
    } else {
      listEl.innerHTML = arr.map(it => {
        const act = (d.activeHash && d.activeHash === it.hash);
        return `<div class="station-item" style="${act ? 'border-color:#38bdf8;' : ''}">
          <div class="st-info" style="cursor:pointer;" onclick="torrOpen('${escapeHtml(it.hash)}', -1)">
            <div class="st-name">${escapeHtml(it.title)}</div>
            <div class="st-url">${escapeHtml(it.hash.slice(0, 12))}...</div>
          </div>
          <div class="st-actions">
            <button class="play" title="Открыть и слушать" onclick="torrOpen('${escapeHtml(it.hash)}', 0)">▶</button>
            <button class="del" title="Удалить с сервера" onclick="torrDel('${escapeHtml(it.hash)}')">✕</button>
          </div>
        </div>`;
      }).join('');
    }
  }
  torrTracksCache = d.tracks || [];
  torrActiveTrackIdx = d.activeTrackIdx ?? -1;
  if (trWrap && trEl) {
    if (torrTracksCache.length) {
      trWrap.style.display = 'block';
      if ($('torrTracksTitle')) $('torrTracksTitle').textContent = (d.activeTitle || 'Треки раздачи') + ' (' + torrTracksCache.length + ')';
      trEl.innerHTML = torrTracksCache.map(tr => {
        const isCur = (tr.idx === torrActiveTrackIdx);
        return `<div class="station-item" style="${isCur ? 'border-color:#22c55e;' : ''}">
          <div class="st-info">
            <div class="st-name">${tr.idx + 1}. ${escapeHtml(tr.name)}</div>
            <div class="st-url">${tr.sizeMB} МБ</div>
          </div>
          <div class="st-actions">
            <button class="play" onclick="torrPlay(${tr.idx})">▶</button>
          </div>
        </div>`;
      }).join('');
    } else {
      trWrap.style.display = 'none';
    }
  }
}

function torrPollResult(onDone) {
  if (torrPollTimer) { clearTimeout(torrPollTimer); torrPollTimer = null; }
  let tries = 0;
  const tick = async () => {
    tries++;
    try {
      const r = await fetch('/api/torr/res', { cache: 'no-store' });
      if (r.ok) {
        const d = await r.json();
        if (d.done && !d.busy) {
          torrRenderData(d);
          if (onDone) onDone(d);
          fetchState();
          return;
        }
      }
    } catch (_) {}
    if (tries < 60) torrPollTimer = setTimeout(tick, 400);
  };
  torrPollTimer = setTimeout(tick, 350);
}

async function torrSaveConfig() {
  const url = ($('torrUrlIn')?.value || '').trim();
  const user = ($('torrUserIn')?.value || '').trim();
  const pass = ($('torrPassIn')?.value || '').trim();
  const r = await fetch('/api/torr/config', { method: 'POST', body: new URLSearchParams({ url, user, pass }) });
  if (r.ok) {
    if ($('torrMsg')) $('torrMsg').textContent = 'Адрес сохранён! Проверяю связь...';
    torrPing();
  }
}
async function torrPing() {
  if ($('torrMsg')) $('torrMsg').textContent = 'Подключаюсь к TorrServer...';
  const r = await fetch('/api/torr/ping');
  if (!r.ok) { const d = await r.json().catch(()=>({})); if ($('torrMsg')) $('torrMsg').textContent = d.err || 'Ошибка'; return; }
  torrPollResult((d) => {
    if ($('torrMsg')) {
      $('torrMsg').textContent = d.res && d.res.ok
        ? ('✅ TorrServer подключён (' + (d.res.ver || 'OK') + ')')
        : ('❌ ' + (d.err || 'Нет связи с TorrServer'));
    }
    if (d.res && d.res.ok) {
      if ($('torrCfgBox')) $('torrCfgBox').open = false;
      torrRefreshList();
    }
  });
}
async function torrRefreshList() {
  if ($('torrMsg')) $('torrMsg').textContent = 'Загружаю список раздач...';
  const r = await fetch('/api/torr/list');
  if (!r.ok) { const d = await r.json().catch(()=>({})); if ($('torrMsg')) $('torrMsg').textContent = d.err || 'Укажите адрес TorrServer'; return; }
  torrPollResult((d) => {
    if ($('torrMsg')) $('torrMsg').textContent = d.err ? ('❌ ' + d.err) : ('Раздач на сервере: ' + (d.torrents ? d.torrents.length : 0));
  });
}
async function torrAddMagnet() {
  const inp = $('torrMagnetIn');
  const link = (inp?.value || '').trim();
  if (!link) return;
  if ($('torrMsg')) $('torrMsg').textContent = 'Добавляю раздачу в TorrServer...';
  const r = await fetch('/api/torr/add', { method: 'POST', body: new URLSearchParams({ link, play: '1' }) });
  if (!r.ok) { const d = await r.json().catch(()=>({})); if ($('torrMsg')) $('torrMsg').textContent = d.err || 'Ошибка добавления'; return; }
  if (inp) inp.value = '';
  torrPollResult((d) => {
    if ($('torrMsg')) $('torrMsg').textContent = d.err ? ('❌ ' + d.err) : '✅ Раздача добавлена!';
  });
}
async function torrUploadFile(inp) {
  const f = inp && inp.files && inp.files[0];
  if (!f) return;
  if (f.size > 262144) {
    if ($('torrMsg')) $('torrMsg').textContent = '❌ Файл .torrent слишком большой (>256 КБ)';
    inp.value = '';
    return;
  }
  if ($('torrMsg')) $('torrMsg').textContent = 'Отправляю ' + f.name + ' в TorrServer...';
  const fd = new FormData();
  fd.append('file', f, f.name);
  try {
    const r = await fetch('/api/torr/upload', { method: 'POST', body: fd });
    const d = await r.json().catch(() => ({}));
    if (!r.ok) {
      if ($('torrMsg')) $('torrMsg').textContent = '❌ ' + (d.err || 'Ошибка загрузки .torrent');
    } else {
      torrPollResult((res) => {
        if ($('torrMsg')) $('torrMsg').textContent = res.err ? ('❌ ' + res.err) : '✅ .torrent загружен и открыт!';
      });
    }
  } catch (_) {
    if ($('torrMsg')) $('torrMsg').textContent = '❌ Сетевая ошибка при отправке .torrent';
  }
  inp.value = '';
}
async function torrOpen(hash, playIdx) {
  if ($('torrMsg')) $('torrMsg').textContent = 'Получаю список треков раздачи...';
  const r = await fetch('/api/torr/open', { method: 'POST', body: new URLSearchParams({ hash, playIdx: String(playIdx) }) });
  if (!r.ok) return;
  torrPollResult((d) => {
    if ($('torrMsg')) $('torrMsg').textContent = d.err ? ('❌ ' + d.err) : ('Загружено треков: ' + (d.tracks ? d.tracks.length : 0));
  });
}
async function torrPlay(idx) {
  await fetch('/api/torr/play', { method: 'POST', body: new URLSearchParams({ idx: String(idx) }) });
  torrActiveTrackIdx = idx;
  fetchState();
}
async function torrStepTrack(dir) {
  if (!torrTracksCache.length) return;
  const next = ((torrActiveTrackIdx < 0 ? 0 : torrActiveTrackIdx) + dir + torrTracksCache.length) % torrTracksCache.length;
  await torrPlay(next);
}
async function torrDel(hash) {
  if (!confirm('Удалить эту раздачу из TorrServer?')) return;
  const r = await fetch('/api/torr/del', { method: 'POST', body: new URLSearchParams({ hash }) });
  if (!r.ok) return;
  torrPollResult((d) => {
    if ($('torrMsg')) $('torrMsg').textContent = d.err ? ('❌ ' + d.err) : 'Раздача удалена.';
  });
}
async function torrDownloadToSd() {
  if (!confirm('Скачать все аудиофайлы этой раздачи на microSD в /Torrents/? Воспроизведение будет поставлено на паузу.')) return;
  const r = await fetch('/api/torr/dl', { method: 'POST' });
  const d = await r.json().catch(()=>({}));
  if (!r.ok) { if ($('torrMsg')) $('torrMsg').textContent = '❌ ' + (d.err || 'Ошибка'); return; }
  if ($('torrMsg')) $('torrMsg').textContent = '⬇ Скачивание на microSD запущено...';
  fetchState();
}
async function torrCancelDl() {
  await fetch('/api/torr/dl/cancel', { method: 'POST' });
  if ($('torrMsg')) $('torrMsg').textContent = 'Останавливаю загрузку...';
}

function cmpFwVer(a, b) {
  const pa = String(a || '').replace(/^v/i, '').split('.').map(x => parseInt(x, 10) || 0);
  const pb = String(b || '').replace(/^v/i, '').split('.').map(x => parseInt(x, 10) || 0);
  for (let i = 0; i < Math.max(pa.length, pb.length); i++) {
    const da = pa[i] || 0, db = pb[i] || 0;
    if (da !== db) return da - db;
  }
  return 0;
}
async function checkCloudOta() {
  if ($('ghOtaStatus')) $('ghOtaStatus').textContent = 'Проверяю GitHub Releases...';
  try {
    const r = await fetch('https://api.github.com/repos/greenmine2002-svg/wifi_radio_esp32s3/releases/latest', {
      headers: { 'Accept': 'application/vnd.github+json' },
      cache: 'no-store'
    });
    if (!r.ok) throw new Error('HTTP ' + r.status);
    const rel = await r.json();
    const tag = String(rel.tag_name || '').trim();
    const assets = Array.isArray(rel.assets) ? rel.assets : [];
    const otaAsset = assets.find(a => /_(ota|app)\.bin$/i.test(a.name || ''))
                  || assets.find(a => /\.bin$/i.test(a.name || '') && !/factory/i.test(a.name || ''));
    const curVer = (window.lastState && window.lastState.fw) ? window.lastState.fw : '';
    const avail = !!(tag && otaAsset && otaAsset.browser_download_url && (!curVer || cmpFwVer(tag, curVer) > 0));
    const b = new URLSearchParams();
    b.set('ver', tag);
    b.set('url', otaAsset ? (otaAsset.browser_download_url || '') : '');
    b.set('avail', avail ? '1' : '0');
    await fetch('/api/ota/check', { method: 'POST', body: b });
    if ($('ghOtaStatus')) {
      $('ghOtaStatus').textContent = avail
        ? ('Доступна новая версия: ' + tag)
        : ('Установлена актуальная версия (' + (curVer || tag) + ')');
    }
    fetchState();
    return;
  } catch (e) {
    // Фоллбек на проверку самой ESP32, если у браузера нет выхода в GitHub
    await fetch('/api/ota/check', { method: 'POST' });
    setTimeout(fetchState, 2500);
  }
}
async function startCloudOta() {
  if (!confirm('Скачать и установить новую прошивку с GitHub? Радио перезагрузится автоматически.')) return;
  if ($('ghOtaStatus')) $('ghOtaStatus').textContent = 'Запускаю обновление по Wi-Fi...';
  const r = await fetch('/api/ota/cloud', { method: 'POST' });
  if (!r.ok) {
    if ($('ghOtaStatus')) $('ghOtaStatus').textContent = await r.text();
    return;
  }
  fetchState();
}

let pwaDeferredPrompt = null;
window.addEventListener('beforeinstallprompt', (e) => {
  e.preventDefault();
  pwaDeferredPrompt = e;
});
(function initPwaCard() {
  const isStandalone = window.matchMedia('(display-mode: standalone)').matches || window.navigator.standalone === true;
  if (isStandalone && $('pwaInstallCard')) $('pwaInstallCard').style.display = 'none';
})();
async function triggerPwaInstall() {
  if (pwaDeferredPrompt) {
    pwaDeferredPrompt.prompt();
    try { await pwaDeferredPrompt.userChoice; } catch (_) {}
    pwaDeferredPrompt = null;
    return;
  }
  const hint = $('pwaInstallHint');
  if (!hint) return;
  const ua = navigator.userAgent || '';
  const isIOS = /iPad|iPhone|iPod/.test(ua) || (navigator.platform === 'MacIntel' && navigator.maxTouchPoints > 1);
  const isAndroid = /Android/i.test(ua);
  if (isIOS) {
    hint.innerHTML = '<b>iPhone / iPad (Safari):</b> нажмите кнопку <b>«Поделиться»</b> (квадрат со стрелкой вверх) → <b>«На экран „Домой“»</b> → <b>«Добавить»</b>.';
  } else if (isAndroid) {
    hint.innerHTML = '<b>Android (Chrome):</b> нажмите меню <b>«⋮»</b> → <b>«Добавить на главный экран»</b> → выберите <b>«Создать ярлык»</b> (пункт «Установить» Chrome блокирует на локальном HTTP).';
  } else {
    hint.innerHTML = '<b>ПК (Chrome / Edge):</b> нажмите меню <b>«⋮»</b> → <b>«Сохранить и поделиться»</b> → <b>«Установить страницу как приложение»</b> (или «Создать ярлык» с галочкой «Открывать в отдельном окне»).';
  }
  hint.style.display = (hint.style.display === 'block') ? 'none' : 'block';
}

let mqttFormLoaded = false;
async function loadMqttForm() {
  try {
    const r = await fetch('/api/mqtt', { cache: 'no-store' });
    if (!r.ok) return;
    const d = await r.json();
    if ($('mqttEnabled')) $('mqttEnabled').checked = !!d.enabled;
    if ($('mqttHaDisc')) $('mqttHaDisc').checked = (d.haDiscovery !== false);
    if ($('mqttHost')) $('mqttHost').value = d.host || '';
    if ($('mqttPort')) $('mqttPort').value = String(d.port || 1883);
    if ($('mqttUser')) $('mqttUser').value = d.user || '';
    if ($('mqttPass')) {
      $('mqttPass').value = '';
      $('mqttPass').placeholder = d.hasPass ? '•••••••• (оставьте пустым чтобы не менять)' : 'Пароль (если есть)';
    }
    if ($('mqttTopic')) $('mqttTopic').value = d.topic || 'winegret';
    if ($('mqttFormMsg')) $('mqttFormMsg').textContent = 'Статус: ' + (d.status || (d.connected ? 'Подключён' : 'Отключён'));
    mqttFormLoaded = true;
  } catch (_) {}
}
async function saveMqttForm() {
  const b = new URLSearchParams();
  b.set('enabled', ($('mqttEnabled') && $('mqttEnabled').checked) ? '1' : '0');
  b.set('haDiscovery', ($('mqttHaDisc') && $('mqttHaDisc').checked) ? '1' : '0');
  b.set('host', ($('mqttHost')?.value || '').trim());
  b.set('port', ($('mqttPort')?.value || '1883').trim());
  b.set('user', ($('mqttUser')?.value || '').trim());
  const p = $('mqttPass')?.value || '';
  b.set('pass', p.length ? p : '__keep__');
  b.set('topic', ($('mqttTopic')?.value || 'winegret').trim() || 'winegret');
  if ($('mqttFormMsg')) $('mqttFormMsg').textContent = 'Сохранение...';
  try {
    const r = await fetch('/api/mqtt', { method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body: b.toString() });
    if (r.ok) {
      if ($('mqttFormMsg')) $('mqttFormMsg').textContent = 'Сохранено! Обновляю статус подключения...';
      setTimeout(() => { loadMqttForm(); fetchState(); }, 1200);
    }
  } catch (_) {
    if ($('mqttFormMsg')) $('mqttFormMsg').textContent = 'Ошибка сохранения MQTT';
  }
}

let dlnaCurSrv = -1;
let dlnaPollT = null;
async function loadDlnaCfg() {
  try {
    const r = await fetch('/api/dlna/cfg', { cache: 'no-store' });
    if (!r.ok) return;
    const d = await r.json();
    if ($('dlnaDmrEn')) $('dlnaDmrEn').checked = !!d.dmrEnabled;
    if ($('dlnaStatusBadge')) $('dlnaStatusBadge').textContent = d.dmrEnabled ? 'DMR вкл ▼' : '▼';
  } catch (_) {}
}
async function saveDlnaCfg() {
  const en = $('dlnaDmrEn') && $('dlnaDmrEn').checked ? '1' : '0';
  await fetch('/api/dlna/cfg', { method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body: 'dmrEnabled=' + en });
  if ($('dlnaStatusBadge')) $('dlnaStatusBadge').textContent = en === '1' ? 'DMR вкл ▼' : '▼';
  if ($('dlnaMsg')) $('dlnaMsg').textContent = en === '1' ? 'DLNA-рендерер включён! Ищите «Радио Wинегрет» в BubbleUPnP / Hi-Fi Cast.' : 'DLNA-рендерер выключен.';
}
function dlnaPoll(onDone) {
  if (dlnaPollT) clearTimeout(dlnaPollT);
  let tries = 0;
  const tick = async () => {
    tries++;
    try {
      const r = await fetch('/api/dlna/res', { cache: 'no-store' });
      if (r.ok) {
        const d = await r.json();
        if (d.done && !d.busy) { onDone(d); return; }
      }
    } catch (_) {}
    if (tries < 30) dlnaPollT = setTimeout(tick, 400);
  };
  dlnaPollT = setTimeout(tick, 400);
}
async function dlnaDiscover() {
  if ($('dlnaMsg')) $('dlnaMsg').textContent = 'Ищу DLNA-серверы в локальной сети (2–3 сек)...';
  await fetch('/api/dlna/discover', { method: 'POST' });
  dlnaPoll((d) => {
    const arr = d.servers || [];
    if ($('dlnaMsg')) $('dlnaMsg').textContent = arr.length ? `Найдено серверов: ${arr.length}` : (d.err || 'DLNA-серверы не найдены');
    const sb = $('dlnaServersBox');
    if (sb) {
      sb.style.display = arr.length ? 'block' : 'none';
      sb.innerHTML = arr.map(s => `<div class="station-item"><div class="st-info"><div class="st-name">🖥 ${escapeHtml(s.name)}</div></div><button class="play" onclick="dlnaBrowse(${s.idx},'0')">Открыть</button></div>`).join('');
    }
  });
}
async function dlnaBrowse(srvIdx, objId) {
  dlnaCurSrv = srvIdx;
  if ($('dlnaMsg')) $('dlnaMsg').textContent = 'Загружаю папку DLNA...';
  await fetch('/api/dlna/browse', { method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body: `srv=${srvIdx}&id=${encodeURIComponent(objId)}` });
  dlnaPoll((d) => {
    const arr = d.entries || [];
    if ($('dlnaMsg')) $('dlnaMsg').textContent = d.err ? ('❌ ' + d.err) : `Элементов: ${arr.length}`;
    const eb = $('dlnaEntriesBox');
    if (eb) {
      eb.style.display = 'block';
      let html = objId !== '0' ? `<div class="station-item"><div class="st-info"><div class="st-name">⬆ В корень сервера</div></div><button class="sec-btn" onclick="dlnaBrowse(${srvIdx},'0')">Корень</button></div>` : '';
      html += arr.map(e => e.folder
        ? `<div class="station-item"><div class="st-info"><div class="st-name">📁 ${escapeHtml(e.title)}</div></div><button class="sec-btn" onclick="dlnaBrowse(${srvIdx},'${escapeHtml(e.id)}')">Открыть</button></div>`
        : `<div class="station-item"><div class="st-info"><div class="st-name">🎵 ${escapeHtml(e.title)}</div></div><button class="play" onclick="dlnaPlay('${escapeHtml(e.url)}','${escapeHtml(e.title)}','${escapeHtml(e.cover || '')}')">▶</button></div>`
      ).join('');
      eb.innerHTML = html || '<div class="card-desc">Папка пуста</div>';
    }
  });
}
async function dlnaPlay(url, title, cover) {
  const b = new URLSearchParams({ url, title, cover });
  await fetch('/api/dlna/play', { method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body: b.toString() });
  setTimeout(fetchState, 400);
}

async function startTouchCal() {
  const r = await fetch('/api/touch/cal', { method: 'POST' });
  alert(r.ok ? 'Калибровка запущена на экране радио! Нажмите на 4 крестика по очереди.' : 'Тачскрин XPT2046 не активен (сначала выберите XPT2046 и сохраните пины).');
}

function fmtSec(sec) {
  const s = Math.max(0, Math.floor(Number(sec) || 0));
  const h = Math.floor(s / 3600);
  const m = Math.floor((s % 3600) / 60);
  const sc = s % 60;
  return h > 0
    ? `${h}:${String(m).padStart(2, '0')}:${String(sc).padStart(2, '0')}`
    : `${String(m).padStart(2, '0')}:${String(sc).padStart(2, '0')}`;
}
async function toggleRadioRec() {
  try {
    const r = await fetch('/api/rec/toggle', { method: 'POST' });
    const d = await r.json().catch(() => ({}));
    if (!r.ok && d.err) alert(d.err);
    fetchState();
  } catch (_) {}
}

let mdsInitLoaded = false;
let mdsCurPath = '';
async function mdsLoadState() {
  try {
    const r = await fetch('/api/mds/state');
    if (!r.ok) return;
    const d = await r.json();
    const box = $('mdsShelfList');
    if (!box) return;
    const arr = d.shelf || [];
    if (!arr.length) {
      box.innerHTML = '<div class="hint" style="padding:8px;">Полка пуста — выберите рассказ в каталоге или через поиск выше.</div>';
      return;
    }
    box.innerHTML = arr.map(it => {
      const act = d.playingArchive && d.activeKey === it.key;
      const dur = it.durSec ? (' · ' + fmtTime(it.durSec)) : '';
      const encT = encodeURIComponent(it.title);
      return `<div class="list-item ${act ? 'active' : ''}" style="display:flex;align-items:center;justify-content:space-between;gap:6px;padding:10px 12px;min-height:46px;">` +
        `<div style="flex:1;min-width:0;cursor:pointer;" onclick="mdsPlayKey('${it.key}', decodeURIComponent('${encT}'), 'shelf')">` +
        `<div style="font-size:14px;font-weight:600;line-height:1.25;">${act ? '▶ ' : '🎧 '}${escapeHtml(it.title)}</div>` +
        `<div style="font-size:11px;color:#94a3b8;margin-top:2px;">${it.bytePos > 0 ? 'Продолжить' : 'С начала'}${dur}</div></div>` +
        `<button class="sec-btn" style="padding:5px 9px;min-height:34px;font-size:13px;" title="Сохранить на флешку" onclick="mdsDownloadFile('${it.key}', decodeURIComponent('${encT}'))">💾</button>` +
        `<button class="sec-btn" style="padding:5px 9px;min-height:34px;font-size:13px;" title="Удалить файл с флешки" onclick="mdsDelDisk(decodeURIComponent('${encT}'))">🗑</button>` +
        `<button class="del" style="padding:5px 9px;min-height:34px;font-size:13px;" title="Убрать с полки" onclick="mdsDelKey('${it.key}')">✕</button></div>`;
    }).join('');
  } catch (_) {}
}
async function mdsPlayLive() {
  await fetch('/api/mds/live', { method: 'POST' });
  setTimeout(() => { fetchState(); mdsLoadState(); }, 400);
}
async function mdsPlayRandom() {
  await fetch('/api/mds/random', { method: 'POST' });
  setTimeout(() => { fetchState(); mdsLoadState(); }, 1200);
}
async function mdsPlayKey(key, title, fromSrc = '') {
  const body = new URLSearchParams();
  body.set('key', key);
  if (title) body.set('title', title);
  if (fromSrc) body.set('from', fromSrc);
  await fetch('/api/mds/play', { method: 'POST', body });
  setTimeout(() => { fetchState(); mdsLoadState(); }, 800);
}
async function mdsStepTrack(dir) {
  const body = new URLSearchParams();
  body.set('dir', String(dir));
  await fetch('/api/mds/step', { method: 'POST', body });
  setTimeout(() => { fetchState(); mdsLoadState(); }, 900);
}
async function mdsSeekDelta(sec) {
  const body = new URLSearchParams();
  body.set('delta', String(sec));
  await fetch('/api/mds/seek', { method: 'POST', body });
  setTimeout(fetchState, 350);
}
async function mdsDelKey(key) {
  const body = new URLSearchParams();
  body.set('key', key);
  await fetch('/api/mds/del', { method: 'POST', body });
  mdsLoadState();
}
function mdsGetStorage() {
  return ($('mdsSaveStorage') && $('mdsSaveStorage').value === 'usb') ? 'usb' : 'sd';
}
async function mdsAddShelf(key, title) {
  const body = new URLSearchParams();
  body.set('key', key);
  if (title) body.set('title', title);
  await fetch('/api/mds/add_shelf', { method: 'POST', body });
  mdsLoadState();
}
async function mdsDownloadFile(key, title) {
  const st = mdsGetStorage();
  const body = new URLSearchParams();
  body.set('key', key);
  if (title) body.set('title', title);
  body.set('storage', st);
  const r = await fetch('/api/mds/dl', { method: 'POST', body });
  if (!r.ok) { alert('❌ ' + await r.text()); return; }
  fetchState();
}
async function mdsDownloadFolder(path) {
  const st = mdsGetStorage();
  if (!confirm('Сохранить все рассказы из этой папки на ' + (st === 'usb' ? 'USB-флешку' : 'microSD') + '?')) return;
  const body = new URLSearchParams();
  body.set('path', path);
  body.set('storage', st);
  const r = await fetch('/api/mds/dl_folder', { method: 'POST', body });
  if (!r.ok) { alert('❌ ' + await r.text()); return; }
  fetchState();
}
async function mdsCancelDl() {
  await fetch('/api/mds/dl_cancel', { method: 'POST' });
}
async function mdsDelDisk(title) {
  if (!confirm('Удалить сохранённый файл «' + title + '» с microSD / USB?')) return;
  const body = new URLSearchParams();
  body.set('title', title);
  body.set('storage', 'both');
  const r = await fetch('/api/mds/del_disk', { method: 'POST', body });
  if (r.ok) {
    const d = await r.json();
    alert(d.ok ? '✅ Файл удалён с флешки' : 'Файл на флешке не найден');
  }
}
async function mdsSeekBar(ev, el) {
  const rect = el.getBoundingClientRect();
  const pct = Math.min(100, Math.max(0, ((ev.clientX - rect.left) / rect.width) * 100));
  const body = new URLSearchParams();
  body.set('pct', pct.toFixed(1));
  await fetch('/api/mds/seek', { method: 'POST', body });
}
function mdsBrowseUp() {
  if (!mdsCurPath) return;
  let p = mdsCurPath.replace(/\/+$/, '');
  const idx = p.lastIndexOf('/');
  mdsBrowse(idx >= 0 ? p.substring(0, idx + 1) : '');
}
async function mdsBrowse(path) {
  const st = $('mdsCatalogStatus');
  const box = $('mdsCatalogList');
  if (st) { st.style.display = 'block'; st.textContent = '⏳ Загрузка каталога МДС...'; }
  await fetch('/api/mds/browse?path=' + encodeURIComponent(path || ''));
  for (let i = 0; i < 25; ++i) {
    await new Promise(r => setTimeout(r, 400));
    const res = await fetch('/api/mds/browse/res');
    if (!res.ok) continue;
    const d = await res.json();
    if (!d.done) continue;
    mdsCurPath = d.path || '';
    if ($('mdsPathLbl')) $('mdsPathLbl').textContent = mdsCurPath ? mdsCurPath.replace(/_/g, ' ').replace(/\/$/, '') : 'корень';
    if (d.err) {
      if (st) st.textContent = '❌ ' + d.err;
      return;
    }
    if (st) st.style.display = 'none';
    const items = d.items || [];
    if (!items.length) {
      if (box) box.innerHTML = '<div class="hint" style="padding:8px;">Папка пуста</div>';
      return;
    }
    if (box) {
      box.innerHTML = items.map(it => {
        const encP = encodeURIComponent(it.p);
        const encT = encodeURIComponent(it.t);
        if (it.isDir) {
          return `<div class="list-item" style="display:flex;align-items:center;justify-content:space-between;gap:8px;padding:11px 12px;min-height:46px;">` +
            `<div style="flex:1;min-width:0;cursor:pointer;font-size:14px;font-weight:600;" onclick="mdsBrowse(decodeURIComponent('${encP}'))">📁 ${escapeHtml(it.t)}</div>` +
            `<button class="sec-btn" style="padding:5px 10px;min-height:34px;font-size:13px;" title="Сохранить всю папку на флешку" onclick="mdsDownloadFolder(decodeURIComponent('${encP}'))">💾</button></div>`;
        }
        return `<div class="list-item" style="display:flex;align-items:center;justify-content:space-between;gap:6px;padding:11px 12px;min-height:46px;">` +
          `<div style="flex:1;min-width:0;cursor:pointer;font-size:14px;line-height:1.25;" onclick="mdsPlayKey('${it.p}', decodeURIComponent('${encT}'), 'catalog')">🎧 ${escapeHtml(it.t)}${it.s ? ' <span style="color:#94a3b8;font-size:12px;">(' + escapeHtml(it.s) + ')</span>' : ''}</div>` +
          `<button class="sec-btn" style="padding:5px 9px;min-height:34px;font-size:13px;" title="На полку" onclick="mdsAddShelf('${it.p}', decodeURIComponent('${encT}'))">⭐</button>` +
          `<button class="sec-btn" style="padding:5px 9px;min-height:34px;font-size:13px;" title="Сохранить на флешку" onclick="mdsDownloadFile('${it.p}', decodeURIComponent('${encT}'))">💾</button></div>`;
      }).join('');
    }
    return;
  }
  if (st) st.textContent = '⚠ Таймаут загрузки каталога';
}
async function mdsSearch() {
  const q = ($('mdsSearchIn') ? $('mdsSearchIn').value : '').trim();
  if (q.length < 2) { alert('Введите минимум 2 символа'); return; }
  const st = $('mdsSearchStatus');
  const box = $('mdsSearchList');
  if (st) { st.style.display = 'block'; st.textContent = '🔍 Поиск в архиве МДС...'; }
  if (box) { box.style.display = 'none'; box.innerHTML = ''; }
  const r0 = await fetch('/api/mds/search?q=' + encodeURIComponent(q));
  if (!r0.ok) { if (st) st.textContent = '❌ Ошибка запуска поиска'; return; }
  for (let i = 0; i < 25; ++i) {
    await new Promise(r => setTimeout(r, 400));
    const r = await fetch('/api/mds/search/res');
    if (!r.ok) continue;
    const d = await r.json();
    if (!d.done) continue;
    if (d.err) { if (st) st.textContent = '❌ ' + d.err; return; }
    const arr = d.items || [];
    if (st) st.textContent = 'Найдено: ' + arr.length;
    if (box) {
      box.style.display = 'block';
      box.innerHTML = arr.length
        ? arr.map(it => {
            const encT = encodeURIComponent(it.t);
            return `<div class="list-item" style="display:flex;align-items:center;justify-content:space-between;gap:6px;padding:11px 12px;min-height:46px;">` +
              `<div style="flex:1;min-width:0;cursor:pointer;font-size:14px;line-height:1.25;" onclick="mdsPlayKey('${it.p}', decodeURIComponent('${encT}'), 'catalog')">🎧 ${escapeHtml(it.t)}${it.s ? ' <span style="color:#94a3b8;font-size:12px;">(' + escapeHtml(it.s) + ')</span>' : ''}</div>` +
              `<button class="sec-btn" style="padding:5px 9px;min-height:34px;font-size:13px;" title="На полку" onclick="mdsAddShelf('${it.p}', decodeURIComponent('${encT}'))">⭐</button>` +
              `<button class="sec-btn" style="padding:5px 9px;min-height:34px;font-size:13px;" title="Сохранить на флешку" onclick="mdsDownloadFile('${it.p}', decodeURIComponent('${encT}'))">💾</button></div>`;
          }).join('')
        : '<div class="hint" style="padding:8px;">Ничего не найдено</div>';
    }
    return;
  }
  if (st) st.textContent = '⚠ Таймаут поиска';
}
function mdsClearSearch() {
  if ($('mdsSearchIn')) $('mdsSearchIn').value = '';
  if ($('mdsSearchStatus')) $('mdsSearchStatus').style.display = 'none';
  if ($('mdsSearchList')) { $('mdsSearchList').style.display = 'none'; $('mdsSearchList').innerHTML = ''; }
}

let _irPollTimer = null;
function stopIrLearnPoll() {
  if (_irPollTimer) { clearInterval(_irPollTimer); _irPollTimer = null; }
}
async function loadIrLearn() {
  const list = $('irLearnList');
  const badge = $('irLearnBadge');
  const banner = $('irLearnBanner');
  const btxt = $('irLearnBannerText');
  if (!list) return;
  try {
    const r = await fetch('/api/ir/state');
    if (!r.ok) return;
    const d = await r.json();
    const learned = (d.keys || []).filter(k => k.valid).length;
    if (badge) badge.textContent = d.enabled ? (learned + '/' + (d.keys ? d.keys.length : 0) + ' ▼') : 'Выкл ▼';
    if ($('irLastSeen')) $('irLastSeen').textContent = 'Последний сигнал: ' + (d.lastSeen || '— (нажмите любую кнопку на пульте)');
    if (!d.enabled) {
      list.innerHTML = '<div class="hint" style="color:#fca5a5;">ИК-приёмник отключён. Включите его во вкладке «Пины и дисплей (GPIO)».</div>';
      stopIrLearnPoll();
      return;
    }
    if (d.learning) {
      const nm = (d.keys && d.keys[d.learnIdx]) ? d.keys[d.learnIdx].name : ('#' + d.learnIdx);
      const sec = Math.max(1, Math.ceil((d.remainMs || 0) / 1000));
      if (banner) banner.style.display = 'flex';
      if (btxt) btxt.textContent = '🎯 Нажмите кнопку пульта для «' + nm + '» (' + sec + ' с)...';
      if (!_irPollTimer) _irPollTimer = setInterval(loadIrLearn, 500);
    } else {
      if (banner) banner.style.display = 'none';
      stopIrLearnPoll();
    }
    list.innerHTML = (d.keys || []).map(k => {
      const active = d.learning && d.learnIdx === k.idx;
      const codeStr = k.valid
        ? ((k.protoName || ('P' + k.proto)) + ' · 0x' + String(k.code || '').toUpperCase())
        : 'не задана';
      return `<div style="display:flex;align-items:center;justify-content:space-between;gap:6px;padding:5px 8px;border-radius:7px;background:${active ? '#2b2208' : '#0b172a'};border:1px solid ${active ? '#eab308' : '#1e3354'};">` +
        `<div style="min-width:0;flex:1;"><div style="font-size:12px;font-weight:600;color:#e2e8f0;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;">${escapeHtml(k.name)}</div>` +
        `<div style="font-size:10px;color:${k.valid ? '#86efac' : '#64748b'};font-family:monospace;">${codeStr}</div></div>` +
        `<button class="sec-btn" style="padding:3px 8px;min-height:26px;font-size:11px;" onclick="startIrLearn(${k.idx})">${active ? '⏳ Жду...' : '🎯 Обучить'}</button>` +
        (k.valid ? `<button class="del" style="padding:3px 7px;min-height:26px;font-size:11px;" onclick="clearIrKey(${k.idx})" title="Очистить">✕</button>` : '') +
        `</div>`;
    }).join('');
  } catch (_) {}
}
async function startIrLearn(idx) {
  await fetch('/api/ir/learn?idx=' + idx, { method: 'POST' });
  loadIrLearn();
}
async function cancelIrLearn() {
  await fetch('/api/ir/cancel', { method: 'POST' });
  stopIrLearnPoll();
  loadIrLearn();
}
async function clearIrKey(idx) {
  if (idx === -1 && !confirm('Сбросить все обученные кнопки ИК-пульта?')) return;
  await fetch('/api/ir/clear?idx=' + idx, { method: 'POST' });
  loadIrLearn();
}

async function showOtaChangelog(targetId = 'ghBannerChangelog') {
  const box = $(targetId);
  if (!box) return;
  if (box.style.display === 'block' && box.dataset.loaded === '1') {
    box.style.display = 'none';
    return;
  }
  box.style.display = 'block';
  box.textContent = '⏳ Загрузка списка изменений с GitHub...';
  try {
    const r = await fetch('https://api.github.com/repos/greenmine2002-svg/wifi_radio_esp32s3/releases/latest');
    if (!r.ok) throw new Error('HTTP ' + r.status);
    const rel = await r.json();
    box.textContent = (rel.tag_name || '') + ' — ' + (rel.name || '') + '\n\n' + (rel.body || 'Описание релиза не указано.');
    box.dataset.loaded = '1';
  } catch (e) {
    box.textContent = '❌ Не удалось загрузить с GitHub: ' + e.message;
  }
}

async function loadCustomSkins() {
  try {
    const r = await fetch('/api/skins/list');
    if (!r.ok) return;
    const arr = await r.json();
    const selIds = ['skinRadio','skinYandex','skinMailru','skinSd','skinUsb','skinBook','skinLbook','skinStaroe','skinTorrent','skinMds'];
    selIds.forEach(id => {
      const sel = $(id);
      if (!sel) return;
      const prevVal = sel.value;
      Array.from(sel.querySelectorAll('option[data-custom="1"]')).forEach(o => o.remove());
      arr.forEach(s => {
        if (!s.exists) return;
        const opt = document.createElement('option');
        opt.value = String(s.id);
        opt.dataset.custom = '1';
        opt.textContent = '🎨 ' + (s.name || ('Скин #' + (s.slot + 1)));
        sel.appendChild(opt);
      });
      if (prevVal) sel.value = prevVal;
    });
    const listEl = $('customSkinsList');
    if (listEl) {
      const filled = arr.filter(s => s.exists);
      if (!filled.length) {
        listEl.innerHTML = 'Загруженных .wskin пока нет. Создайте скин в <code>tools/skin_editor.html</code> и загрузите сюда.';
      } else {
        listEl.innerHTML = filled.map(s =>
          `<div style="display:flex;align-items:center;justify-content:space-between;padding:4px 6px;margin-top:4px;background:#0b172a;border:1px solid #22385c;border-radius:7px;">` +
          `<span>Слот #${s.slot + 1}: <b>${escapeHtml(s.name || 'Скин')}</b>${s.hasBg ? ' 🖼' : ''}</span>` +
          `<button class="del" style="padding:2px 8px;min-height:26px;" onclick="deleteCustomSkin(${s.slot})">🗑</button></div>`
        ).join('');
      }
    }
  } catch (_) {}
}

async function uploadWskinFile() {
  const inp = $('wskinFile');
  const slot = $('wskinSlot') ? $('wskinSlot').value : '0';
  if (!inp || !inp.files || !inp.files[0]) { alert('Выберите файл .wskin'); return; }
  try {
    const txt = await inp.files[0].text();
    const obj = JSON.parse(txt);
    if (!Array.isArray(obj.widgets)) throw new Error('Неверный формат .wskin');
    const bgData = obj.bgJpg || null;
    delete obj.bgJpg;
    obj.hasBg = !!bgData;
    const fd = new FormData();
    fd.append('slot', slot);
    fd.append('json', new Blob([JSON.stringify(obj)], { type: 'application/json' }), 'skin.json');
    if (bgData && bgData.indexOf(',') > 0) {
      const bin = atob(bgData.split(',')[1]);
      const arr = new Uint8Array(bin.length);
      for (let i = 0; i < bin.length; i++) arr[i] = bin.charCodeAt(i);
      fd.append('bg', new Blob([arr], { type: 'image/jpeg' }), 'bg.jpg');
    }
    const r = await fetch('/api/skins/upload?slot=' + slot, { method: 'POST', body: fd });
    if (!r.ok) throw new Error(await r.text());
    inp.value = '';
    await loadCustomSkins();
    alert('Скин загружен в Слот #' + (parseInt(slot, 10) + 1) + '! Теперь выберите его в списке выше.');
  } catch (e) {
    alert('Ошибка загрузки скина: ' + e.message);
  }
}

async function deleteCustomSkin(slot) {
  if (!confirm('Удалить скин из Слота #' + (slot + 1) + '?')) return;
  await fetch('/api/skins/del?slot=' + slot, { method: 'POST' });
  loadCustomSkins();
}

async function loadTvList() {
  try {
    const r = await fetch('/api/tv/list', { cache: 'no-store' });
    if (!r.ok) return;
    const d = await r.json();
    window._tvActive = !!d.active;
    const isTvNow = d.active && !d.localMode;
    const isVidNow = d.active && d.localMode;
    if ($('tvStopBtn')) $('tvStopBtn').style.display = isTvNow ? 'inline-flex' : 'none';
    if ($('videoStopBtn')) $('videoStopBtn').style.display = isVidNow ? 'inline-flex' : 'none';
    if ($('tvStatusLine')) {
      $('tvStatusLine').textContent = isTvNow
        ? ('▶ В эфире: ' + (d.channels[d.cur] ? d.channels[d.cur].name : '') +
           (d.w ? ` (${d.w}×${d.h}, ${d.fps} fps` : ' (') +
           ` · звук: ${d.srvReady ? 'OK' : 'подкл.'} · дек ${d.decMs || 0}мс)` +
           (d.w ? '' : ' — ' + (d.status || 'загрузка...')))
        : 'Нажмите на любой канал — видео H.264 пойдёт на экран ESP32, звук на I²S ЦАП.';
    }
    if ($('videoStatusLine')) {
      $('videoStatusLine').textContent = isVidNow
        ? ('▶ Идёт: ' + (d.localName || '') +
           (d.w ? ` (${d.w}×${d.h}, ${d.fps} fps` : ' (') +
           ` · звук: ${d.srvReady ? 'OK' : 'подкл.'} · дек ${d.decMs || 0}мс)` +
           (d.w ? '' : ' — ' + (d.status || 'открытие...')))
        : 'Выберите любой .ts файл на microSD / USB для просмотра на экране ESP32.';
    }
    const box = $('tvChannelsBox');
    if (box && Array.isArray(d.channels)) {
      box.innerHTML = d.channels.map((c, i) => {
        const on = d.active && !d.localMode && d.cur === i;
        return `<div class="station-item" style="${on ? 'border-left:3px solid #38bdf8;background:rgba(56,189,248,0.1);border-radius:8px;padding:7px 8px;' : 'padding:7px 4px;'}">` +
          `<div onclick="tvPlay(${i})" style="flex:1;cursor:pointer;min-width:0;"><div class="st-name">${i + 1}. ${escapeHtml(c.name)}${on ? ' <span class="active-badge">●</span>' : ''}</div></div>` +
          `<button class="play" style="min-height:32px;padding:0 10px;" onclick="tvPlay(${i})">▶</button>` +
          `<button class="del" style="min-height:32px;padding:0 8px;margin-left:4px;" onclick="tvDel(${i})" title="Удалить">✕</button></div>`;
      }).join('') || '<div class="card-desc">Список каналов пуст</div>';
    }
    if (!window._tvVideosLoaded) { window._tvVideosLoaded = true; loadTvVideos(false); }
  } catch (_) {}
}
async function loadTvVideos(rescan) {
  const box = $('tvVideosBox');
  if (box && rescan) box.innerHTML = '<div class="card-desc">Сканирование SD / USB...</div>';
  try {
    const r = await fetch('/api/tv/videos' + (rescan ? '?rescan=1' : ''), { cache: 'no-store' });
    if (!r.ok) return;
    const d = await r.json();
    if (!box) return;
    if (!Array.isArray(d.files) || !d.files.length) {
      box.innerHTML = '<div class="card-desc">Файлы .ts на microSD / USB не найдены.</div>';
      return;
    }
    box.innerHTML = d.files.map((f) => {
      const on = d.playing && d.cur === f.idx;
      const tag = f.isUsb ? '<span style="color:#38bdf8;font-weight:700;">[USB]</span> ' : '<span style="color:#4ade80;font-weight:700;">[SD]</span> ';
      const mb = f.mb ? ` <span class="st-url">(${f.mb} МБ)</span>` : '';
      return `<div class="station-item" style="${on ? 'border-left:3px solid #fde047;background:rgba(253,224,71,0.1);border-radius:8px;padding:6px 8px;' : 'padding:6px 4px;'}">` +
        `<div onclick="tvPlayFile(${f.idx})" style="flex:1;cursor:pointer;min-width:0;"><div class="st-name">${tag}${escapeHtml(f.name)}${mb}${on ? ' <span class="active-badge">●</span>' : ''}</div></div>` +
        `<button class="play" style="min-height:30px;padding:0 10px;" onclick="tvPlayFile(${f.idx})">▶</button></div>`;
    }).join('');
  } catch (_) {}
}
async function tvPlayFile(idx) {
  window._tvActive = true;
  await fetch('/api/tv/playfile?idx=' + idx, { method: 'POST' });
  setTimeout(() => { loadTvList(); loadTvVideos(false); }, 900);
}
async function tvPlay(idx) {
  window._tvActive = true;
  await fetch('/api/tv/play?idx=' + idx, { method: 'POST' });
  setTimeout(loadTvList, 900);
}
async function tvStop() {
  window._tvActive = false;
  await fetch('/api/tv/stop', { method: 'POST' });
  setTimeout(() => { loadTvList(); fetchState(); }, 400);
}
async function tvAddChannel() {
  const name = ($('tvAddName') ? $('tvAddName').value.trim() : '');
  const url  = ($('tvAddUrl') ? $('tvAddUrl').value.trim() : '');
  if (!name || !url) { alert('Введите название и ссылку .m3u8'); return; }
  const b = new URLSearchParams({ name, url });
  const r = await fetch('/api/tv/add', { method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body: b.toString() });
  if (!r.ok) { alert('Ошибка добавления'); return; }
  if ($('tvAddName')) $('tvAddName').value = '';
  if ($('tvAddUrl')) $('tvAddUrl').value = '';
  loadTvList();
}
async function tvDel(idx) {
  if (!confirm('Удалить канал?')) return;
  await fetch('/api/tv/del?idx=' + idx, { method: 'POST' });
  loadTvList();
}
async function tvResetDefaults() {
  if (!confirm('Сбросить список на 22 федеральных канала РФ?')) return;
  await fetch('/api/tv/reset', { method: 'POST' });
  loadTvList();
}
async function tvExportM3u() {
  try {
    const r = await fetch('/api/tv/list', { cache: 'no-store' });
    if (!r.ok) return;
    const d = await r.json();
    const ch = Array.isArray(d.channels) ? d.channels : [];
    if (!ch.length) { alert('Список ТВ-каналов пуст'); return; }
    let txt = '#EXTM3U\n';
    ch.forEach(c => { txt += `#EXTINF:-1,${c.name}\n${c.url}\n`; });
    const blob = new Blob([txt], { type: 'audio/x-mpegurl;charset=utf-8' });
    const a = document.createElement('a');
    a.href = URL.createObjectURL(blob);
    a.download = `tv_channels_${new Date().toISOString().slice(0,10)}.m3u`;
    a.click();
    setTimeout(() => URL.revokeObjectURL(a.href), 2000);
  } catch (_) {}
}
function tvImportPlaylist(inp) {
  const f = inp && inp.files && inp.files[0];
  if (!f) return;
  const rd = new FileReader();
  rd.onload = async () => {
    const raw = String(rd.result || '');
    const items = [];
    const low = f.name.toLowerCase();
    if (low.endsWith('.json')) {
      try {
        const j = JSON.parse(raw);
        const arr = Array.isArray(j) ? j : (Array.isArray(j.tvChannels) ? j.tvChannels : []);
        arr.forEach(c => { if (c && c.name && c.url) items.push(`${String(c.name).trim()}|${String(c.url).trim()}`); });
      } catch (_) {}
    } else {
      let pendingName = '';
      raw.split(/\r?\n/).forEach(l => {
        const s = l.trim();
        if (!s) return;
        if (s.startsWith('#EXTINF:')) {
          const comma = s.lastIndexOf(',');
          pendingName = (comma >= 0) ? s.slice(comma + 1).trim() : '';
        } else if (!s.startsWith('#')) {
          if (s.includes('|')) {
            items.push(s);
          } else if (s.startsWith('http://') || s.startsWith('https://')) {
            items.push(`${pendingName || ('Канал ' + (items.length + 1))}|${s}`);
          }
          pendingName = '';
        }
      });
    }
    inp.value = '';
    if (!items.length) { alert('Не найдено ни одного ТВ-канала в файле'); return; }
    const replace = confirm(`Найдено каналов: ${items.length}.\nОК — заменить текущий список, Отмена — добавить к текущему.`);
    await fetch('/api/tv/import', {
      method: 'POST',
      headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
      body: `replace=${replace ? 1 : 0}&data=` + encodeURIComponent(items.join('\n'))
    });
    loadTvList();
  };
  rd.readAsText(f);
}

fetchState();
loadCustomSkins();
</script>
</body>
</html>
)rawliteral";