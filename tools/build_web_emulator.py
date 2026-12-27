#!/usr/bin/env python3
"""
Генератор автономного эмулятора веб-интерфейса Радио Wiнегрет.
Извлекает INDEX_HTML напрямую из src/web_ui.h и добавляет mock API + панель превью.
Запуск: python tools/build_web_emulator.py
Результат: tools/web_ui_emulator.html (можно открывать прямо двойным кликом в браузере).
"""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
WEB_UI_H = ROOT / "src" / "web_ui.h"
OUT_HTML = ROOT / "tools" / "web_ui_emulator.html"

MOCK_SNIPPET = r"""
<style id="emu-style">
  body.emu-phone-360 .container { max-width: 340px !important; }
  body.emu-phone-412 .container { max-width: 392px !important; }
  body.emu-desktop .container { max-width: 580px !important; }
  body { padding-bottom: 66px !important; }
  #emuBar {
    position: fixed;
    left: 50%;
    bottom: 8px;
    transform: translateX(-50%);
    z-index: 9999;
    display: flex;
    align-items: center;
    gap: 5px;
    flex-wrap: wrap;
    justify-content: center;
    background: rgba(8, 15, 28, 0.94);
    border: 1px solid #38bdf8;
    border-radius: 12px;
    padding: 5px 8px;
    box-shadow: 0 6px 20px rgba(0,0,0,0.6);
    font-size: 12px;
    color: #e2e8f0;
    max-width: calc(100vw - 16px);
  }
  #emuBar .emu-tag {
    color: #38bdf8;
    font-weight: 700;
    margin-right: 2px;
    white-space: nowrap;
  }
  #emuBar button {
    background: #1e3252;
    color: #e2e8f0;
    border: 1px solid #335282;
    border-radius: 7px;
    padding: 4px 8px;
    min-height: 26px;
    font-size: 11px;
    font-weight: 600;
    cursor: pointer;
  }
  #emuBar button.on {
    background: #38bdf8;
    color: #061322;
    border-color: #7dd3fc;
  }
</style>
<script id="emu-mock">
(function() {
  const COVER_SVG = "data:image/svg+xml," + encodeURIComponent(
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 232 232">' +
    '<rect width="232" height="232" rx="18" fill="#0d0d0f"/>' +
    '<path d="M126 52a36 36 0 0 1 50 0M112 38a56 56 0 0 1 78 0M140 66a18 18 0 0 1 22 0" fill="none" stroke="#f59e24" stroke-width="8" stroke-linecap="round"/>' +
    '<text x="72" y="158" text-anchor="middle" font-family="sans-serif" font-weight="900" font-size="96" fill="#f8f5ec">W</text>' +
    '<path d="M138 86v32c0 11 7 18 14 21v40h14v-40c7-3 14-10 14-21V86h-7v28h-5.5V86h-7v28h-5.5V86h-7v28h-5.5V86z" fill="#f8f5ec"/>' +
    '</svg>'
  );

  const st = {
    fwVersion: "v39.19-emu",
    ghLatestVer: "v39.19",
    ghUpdateAvail: false,
    ghAutoUpdate: false,
    ghOtaRunning: false,
    ghOtaPct: 0,
    ghCheckMsg: "Установлена актуальная версия",
    chipTemp: 41.2,
    cpu0: 28,
    cpu1: 19,
    freeDram: 118400,
    totalDram: 327680,
    freePsram: 5840000,
    totalPsram: 8388608,
    uptimeSec: 3725,
    rssi: -58,
    audioBufFill: 14336,
    audioBufFree: 2048,
    mode: "radio",
    localMedia: "sd",
    sdMounted: true,
    sdOk: true,
    usbOk: true,
    standby: false,
    paused: false,
    curFav: false,
    ampEnabled: true,
    ampOn: true,
    current: 0,
    mp3Current: 0,
    mp3Count: 3,
    sdBrowseVer: 1,
    sdPlayFolder: "Rock Classics",
    sdPlayIsMix: false,
    sdCurFolder: "Rock Classics",
    sdShuffle: false,
    advFolder: true,
    volume: 12,
    eqBass: 2,
    eqTreble: 1,
    eqLoud: 3,
    eqBal: 0,
    eqNorm: true,
    srcRadio: true, srcYandex: true, srcMailru: true, srcSd: true,
    srcUsb: true, srcBook: true, srcLbook: true, srcStaroe: true, srcTorrent: true,
    skinRadio: 21, skinYandex: 0, skinMailru: 0, skinSd: 11, skinUsb: 30,
    skinBook: 0, skinLbook: 0, skinStaroe: 23, skinTorrent: 0,
    menuStyle: 2,
    brightPct: 85,
    saverEnabled: true, ssGlobal: 11, saverSeconds: 60,
    dimEnabled: false, dimSeconds: 120,
    autoEnabled: false, autoMinutes: 30,
    tftRotate180: false, tftInvert: false,
    weatherCity: "Липецк",
    weatherTemp: "+18°C",
    weatherText: "+18°C",
    tzInfo: "MSK-3",
    station: "Европа Плюс",
    track: "Daft Punk — Instant Crush (feat. Julian Casablancas)",
    meta: "MP3 · 128 kbps · 44.1 kHz",
    cover: COVER_SVG,
    ymAuth: true, ymAccount: "demo@yandex.ru", ymBusy: false, ymStatus: "Готово", ymError: "",
    ymSourceIdx: 0, ymTrackIdx: 0, ymTrackCount: 3,
    mrLink: "https://cloud.mail.ru/public/demo/music", mrBusy: false, mrStatus: "OK", mrError: "",
    mrBrowseVer: 1, mrTrackIdx: 0, mrPlayCount: 2, mrShuffle: false,
    podBusy: false, podSearchBusy: false, podTitle: "Радио-Т", podEpisode: "Выпуск 940 — ESP32 и звук",
    podIdx: 0, podTotal: 2, podElapsed: 412, podDuration: 3600,
    bookTitle: "Мастер и Маргарита", bookAuthor: "М. Булгаков", bookChapter: "Глава 1. Никогда не разговаривайте с неизвестными",
    bookIdx: 0, bookTotal: 32, bookElapsed: 125, bookDuration: 1420, bookBusy: false, bookStatus: "",
    lbookTitle: "Пикник на обочине", lbookChapter: "01_Глава_1.mp3", lbookIdx: 0, lbookTotal: 14, lbookElapsed: 90, lbookDuration: 1800,
    staroeIsArch: false, staroeLiveIdx: 0, staroeArchId: 0, staroeElapsed: 0, staroeDuration: 0,
    torrUrl: "http://192.168.1.100:8090", torrUser: "", torrTitle: "Pink Floyd — Wish You Were Here (FLAC)",
    torrHash: "demo1234", torrTrackIdx: 0, torrTrackCount: 5, torrBusy: false, torrDlActive: false, torrDlPct: 0, torrDlMsg: "",
    alarmRinging: false,
    nextAlarm: "07:30",
    mqttEnabled: false,
    mqttConnected: false,
    mqttStatus: "Выключен",
    recActive: false,
    recSec: 0,
    recKB: 0,
    recFile: ""
  };

  const mqttCfg = { enabled: false, host: "192.168.1.50", port: 1883, user: "", hasPass: false, topic: "winegret", haDiscovery: true };

  const stations = [
    { name: "Европа Плюс", url: "https://ep128.hostingradio.ru:8030/ep128", fav: true },
    { name: "Ретро FM", url: "https://retroserver.streamr.ru:8043/retro128", fav: false },
    { name: "Наше Радио", url: "https://nashe1.hostingradio.ru/nashe-128.mp3", fav: true },
    { name: "Радио Рекорд", url: "https://radiorecord.hostingradio.ru/rr_main96.aacp", fav: false },
    { name: "Радио Эрмитаж", url: "https://hermitage.hostingradio.ru/hermitage128.mp3", fav: false }
  ];

  const torrList = [
    { hash: "a1b2c3d4e5f60718293a", title: "Pink Floyd — Wish You Were Here (FLAC)" },
    { hash: "99887766554433221100", title: "Dire Straits — Brothers in Arms (Hi-Res)" }
  ];
  const torrTracksMap = {
    "a1b2c3d4e5f60718293a": [
      { idx: 0, name: "01. Shine On You Crazy Diamond (Parts I–V).flac", sizeMB: "89.4" },
      { idx: 1, name: "02. Welcome to the Machine.flac", sizeMB: "46.2" },
      { idx: 2, name: "03. Have a Cigar.flac", sizeMB: "34.8" },
      { idx: 3, name: "04. Wish You Were Here.flac", sizeMB: "35.1" },
      { idx: 4, name: "05. Shine On You Crazy Diamond (Parts VI–IX).flac", sizeMB: "78.6" }
    ],
    "99887766554433221100": [
      { idx: 0, name: "01. So Far Away.flac", sizeMB: "38.0" },
      { idx: 1, name: "02. Money for Nothing.flac", sizeMB: "61.5" },
      { idx: 2, name: "03. Walk of Life.flac", sizeMB: "29.4" }
    ]
  };
  st.torrHash = torrList[0].hash;
  st.torrTitle = torrList[0].title;
  st.torrTrackIdx = 0;
  st.torrTrackCount = torrTracksMap[st.torrHash].length;

  function updateNowMeta() {
    if (st.mode === "radio") {
      const s = stations[st.current] || stations[0];
      st.station = s.name;
      st.track = "Daft Punk — Instant Crush (feat. Julian Casablancas)";
      st.meta = "MP3 · 128 kbps · 44.1 kHz";
      st.curFav = !!s.fav;
    } else if (st.mode === "yandex") {
      st.station = "Мне нравится (1/3)";
      st.track = "Кино — Группа крови";
      st.meta = "MP3 · 320 kbps · Яндекс Музыка";
    } else if (st.mode === "mailru") {
      st.station = "Облако / Rock (1/2)";
      st.track = "Queen — Bohemian Rhapsody";
      st.meta = "MP3 · 320 kbps · Облако Mail.ru";
    } else if (st.mode === "mp3") {
      st.station = (st.localMedia === "usb" ? "USB" : "SD") + " / Rock Classics (1/3)";
      st.track = "01. Dire Straits — Sultans of Swing.mp3";
      st.meta = "MP3 · 320 kbps · Локальный файл";
    } else if (st.mode === "podcast") {
      st.station = "Радио-Т (1/2)";
      st.track = st.podEpisode;
      st.meta = "Подкаст RSS · 128 kbps";
    } else if (st.mode === "book") {
      st.station = st.bookTitle + " (1/32)";
      st.track = st.bookChapter;
      st.meta = "Книга в ухе · MP3";
    } else if (st.mode === "lbook") {
      st.station = st.lbookTitle + " (1/14)";
      st.track = st.lbookChapter;
      st.meta = "Аудиокниги (SD/USB) · MP3";
    } else if (st.mode === "staroe") {
      st.station = "Старое Радио — Основной эфир";
      st.track = "А. Чехов — Вишнёвый сад (радиоспектакль, 1958)";
      st.meta = "Старое Радио · 128 kbps";
    } else if (st.mode === "torrent") {
      st.station = st.torrTitle + " (1/5)";
      st.track = "01. Shine On You Crazy Diamond.flac";
      st.meta = "FLAC · TorrServer LAN";
    }
  }

  function okJson(obj) {
    return Promise.resolve(new Response(JSON.stringify(obj), {
      status: 200,
      headers: { "Content-Type": "application/json; charset=utf-8" }
    }));
  }

  const realFetch = window.fetch ? window.fetch.bind(window) : null;
  window.fetch = function(input, init) {
    const raw = typeof input === "string" ? input : (input && input.url ? input.url : "");
    if (!raw.startsWith("/api/")) {
      return realFetch ? realFetch(input, init) : okJson({ ok: true });
    }
    const u = new URL(raw, "http://radio.local");
    const p = u.pathname;
    const bodyText = (init && typeof init.body === "string") ? init.body : "";
    const form = new URLSearchParams(bodyText);

    if (p === "/api/state") {
      updateNowMeta();
      return okJson(Object.assign({}, st, { stations }));
    }
    if (p === "/api/stations") return okJson({ current: st.current, stations });
    if (p === "/api/mode") {
      const m = u.searchParams.get("m") || "radio";
      st.mode = m;
      st.standby = false;
      updateNowMeta();
      return okJson({ ok: true });
    }
    if (p === "/api/vol") {
      const v = parseInt(u.searchParams.get("v") || "12", 10);
      if (!isNaN(v)) st.volume = Math.max(0, Math.min(21, v));
      return okJson({ ok: true, volume: st.volume });
    }
    if (p === "/api/standby") {
      st.standby = !st.standby;
      return okJson({ ok: true, standby: st.standby });
    }
    if (p === "/api/amp") {
      st.ampOn = !st.ampOn;
      return okJson({ ok: true, ampOn: st.ampOn });
    }
    if (p === "/api/pause") {
      st.paused = !st.paused;
      return okJson({ ok: true, paused: st.paused });
    }
    if (p === "/api/play") {
      const id = parseInt(u.searchParams.get("id") || "0", 10);
      st.current = Math.max(0, Math.min(stations.length - 1, id));
      st.mode = "radio";
      return okJson({ ok: true });
    }
    if (p === "/api/move") {
      const id = parseInt(u.searchParams.get("id") || "-1", 10);
      const dir = parseInt(u.searchParams.get("dir") || "0", 10);
      const to = id + dir;
      if (id >= 0 && to >= 0 && id < stations.length && to < stations.length) {
        const tmp = stations[id]; stations[id] = stations[to]; stations[to] = tmp;
        if (st.current === id) st.current = to;
        else if (st.current === to) st.current = id;
      }
      return okJson({ ok: true });
    }
    if (p === "/api/del") {
      const id = parseInt(u.searchParams.get("id") || "-1", 10);
      if (id >= 0 && id < stations.length) {
        stations.splice(id, 1);
        if (st.current >= stations.length) st.current = Math.max(0, stations.length - 1);
      }
      return okJson({ ok: true });
    }
    if (p === "/api/fav") {
      const id = parseInt(u.searchParams.get("id") || String(st.current), 10);
      if (stations[id]) stations[id].fav = !stations[id].fav;
      st.curFav = !st.curFav;
      return okJson({ ok: true });
    }
    if (p === "/api/eq") {
      if (form.has("bass")) st.eqBass = parseInt(form.get("bass"), 10) || 0;
      if (form.has("treble")) st.eqTreble = parseInt(form.get("treble"), 10) || 0;
      if (form.has("loud")) st.eqLoud = parseInt(form.get("loud"), 10) || 0;
      if (form.has("bal")) st.eqBal = parseInt(form.get("bal"), 10) || 0;
      if (form.has("norm")) st.eqNorm = form.get("norm") === "1";
      return okJson({ ok: true });
    }
    if (p === "/api/settings") {
      ["srcRadio","srcYandex","srcMailru","srcSd","srcUsb","srcBook","srcLbook","srcStaroe","srcTorrent","saverEnabled","dimEnabled","autoEnabled","advFolder","tftRotate180","tftInvert"].forEach(k => {
        if (form.has(k)) st[k] = form.get(k) === "1";
      });
      if (form.has("brightPct")) st.brightPct = parseInt(form.get("brightPct"), 10) || 85;
      return okJson({ ok: true });
    }
    if (p === "/api/mp3/media") {
      st.localMedia = u.searchParams.get("m") === "usb" ? "usb" : "sd";
      return okJson({ ok: true });
    }
    if (p === "/api/mp3/cmd" || p === "/api/mr/cmd" || p === "/api/ym/cmd" || p === "/api/podcast/cmd" || p === "/api/book/cmd" || p === "/api/lbook/cmd") {
      const c = u.searchParams.get("c");
      if (c === "pause") st.paused = !st.paused;
      if (c === "shuffle") { st.sdShuffle = !st.sdShuffle; st.mrShuffle = !st.mrShuffle; }
      return okJson({ ok: true });
    }
    if (p === "/api/ym/list") {
      return okJson({
        sources: [{ title: "Мне нравится", count: 42 }, { title: "Моя волна", count: 20 }],
        sourceIdx: 0, trackIdx: 0,
        tracks: [
          { title: "Группа крови", artist: "Кино" },
          { title: "Звезда по имени Солнце", artist: "Кино" },
          { title: "Кукушка", artist: "Кино" }
        ]
      });
    }
    if (p === "/api/mr/browse") {
      return okJson({
        path: "/", title: "Облако",
        folders: [{ name: "Rock", path: "/Rock" }, { name: "Jazz", path: "/Jazz" }],
        tracks: [{ name: "Queen — Bohemian Rhapsody.mp3", fav: true }, { name: "Pink Floyd — Time.mp3", fav: false }]
      });
    }
    if (p === "/api/mp3/browse") {
      return okJson({
        media: st.localMedia, path: "/", title: st.localMedia === "usb" ? "USB" : "SD",
        folders: [{ name: "Rock Classics", path: "/Rock Classics" }, { name: "Synthwave", path: "/Synthwave" }],
        tracks: [
          { name: "01. Dire Straits — Sultans of Swing.mp3", fav: true },
          { name: "02. Eagles — Hotel California.mp3", fav: false },
          { name: "03. Fleetwood Mac — Dreams.mp3", fav: false }
        ]
      });
    }
    if (p === "/api/podcast/list") {
      return okJson({ feeds: [{ title: "Радио-Т", url: "https://feeds.rucast.net/radio-t" }], episodes: [{ title: st.podEpisode, dur: 3600 }], idx: 0 });
    }
    if (p === "/api/book/list") {
      return okJson({ books: [{ title: st.bookTitle, author: st.bookAuthor, cover: COVER_SVG, chIdx: 0, chTotal: 32, active: true }], chapters: [{ title: st.bookChapter, dur: 1420 }] });
    }
    if (p === "/api/lbook/list") {
      return okJson({ books: [{ title: st.lbookTitle, path: "/Audiobooks/Piknik", chIdx: 0, chTotal: 14, active: true }], chapters: [{ title: st.lbookChapter }] });
    }
    if (p === "/api/staroe/list") {
      return okJson({ live: ["Основной эфир", "Детское радио", "Музыка"], items: [] });
    }
    if (p === "/api/torr/config") {
      if (form.has("url")) st.torrUrl = form.get("url");
      if (form.has("user")) st.torrUser = form.get("user");
      return okJson({ ok: true });
    }
    if (p === "/api/torr/ping" || p === "/api/torr/list") {
      return okJson({ ok: true });
    }
    if (p === "/api/torr/add") {
      const link = form.get("link") || "magnet:?xt=urn:btih:demo";
      const h = "new" + String(Date.now()).slice(-10);
      torrList.unshift({ hash: h, title: "Новая раздача (" + link.slice(0, 28) + ")" });
      torrTracksMap[h] = [{ idx: 0, name: "01. Demo Track.flac", sizeMB: "42.0" }];
      st.torrHash = h;
      st.torrTitle = torrList[0].title;
      st.torrTrackIdx = 0;
      st.torrTrackCount = 1;
      return okJson({ ok: true });
    }
    if (p === "/api/torr/open") {
      const h = form.get("hash") || st.torrHash;
      const playIdx = parseInt(form.get("playIdx") || "-1", 10);
      const found = torrList.find(x => x.hash === h);
      if (found) {
        st.torrHash = found.hash;
        st.torrTitle = found.title;
        st.torrTrackCount = (torrTracksMap[h] || []).length;
        if (playIdx >= 0) { st.torrTrackIdx = playIdx; st.mode = "torrent"; }
      }
      return okJson({ ok: true });
    }
    if (p === "/api/torr/play") {
      st.torrTrackIdx = parseInt(form.get("idx") || "0", 10) || 0;
      st.mode = "torrent";
      return okJson({ ok: true });
    }
    if (p === "/api/torr/del") {
      const h = form.get("hash");
      const i = torrList.findIndex(x => x.hash === h);
      if (i >= 0) torrList.splice(i, 1);
      return okJson({ ok: true });
    }
    if (p === "/api/torr/dl") {
      st.torrDlActive = true; st.torrDlPct = 45; st.torrDlMsg = "Эмуляция скачивания на microSD...";
      return okJson({ ok: true });
    }
    if (p === "/api/torr/dl/cancel") {
      st.torrDlActive = false; st.torrDlPct = 0; st.torrDlMsg = "";
      return okJson({ ok: true });
    }
    if (p === "/api/torr/res") {
      return okJson({
        done: true, busy: false, err: "",
        res: { ok: true, ver: "MatriX.136 (emu)" },
        activeHash: st.torrHash,
        activeTitle: st.torrTitle,
        activeTrackIdx: st.torrTrackIdx,
        torrents: torrList,
        tracks: torrTracksMap[st.torrHash] || []
      });
    }
    if (p === "/api/alarms") {
      return okJson({ alarms: [
        { enabled: true, hour: 7, min: 30, days: 31, mode: 0, station: 0, vol: 12, fade: 30, autoStop: 60 },
        { enabled: false, hour: 9, min: 0, days: 96, mode: 0, station: 1, vol: 10, fade: 30, autoStop: 60 }
      ]});
    }
    if (p === "/api/mqtt") {
      if (init && init.method === "POST") {
        mqttCfg.enabled = form.get("enabled") === "1";
        mqttCfg.haDiscovery = form.get("haDiscovery") !== "0";
        mqttCfg.host = form.get("host") || "";
        mqttCfg.port = parseInt(form.get("port") || "1883", 10) || 1883;
        mqttCfg.user = form.get("user") || "";
        mqttCfg.topic = form.get("topic") || "winegret";
        st.mqttEnabled = mqttCfg.enabled;
        st.mqttConnected = mqttCfg.enabled && !!mqttCfg.host;
        st.mqttStatus = !mqttCfg.enabled ? "Выключен" : (st.mqttConnected ? ("Подключён к " + mqttCfg.host + ":" + mqttCfg.port + " (emu)") : "Не указан адрес брокера");
        return okJson({ ok: true });
      }
      return okJson(Object.assign({}, mqttCfg, { connected: st.mqttConnected, status: st.mqttStatus }));
    }
    if (p === "/api/torr/upload") {
      const h = "up" + String(Date.now()).slice(-10);
      torrList.unshift({ hash: h, title: "Загруженный .torrent (эмуляция)" });
      torrTracksMap[h] = [{ idx: 0, name: "01. Uploaded Track.flac", sizeMB: "36.5" }];
      st.torrHash = h; st.torrTitle = torrList[0].title; st.torrTrackIdx = 0; st.torrTrackCount = 1;
      return okJson({ status: "pending" });
    }
    if (p === "/api/dlna/cfg") {
      if (init && init.method === "POST") st.dlnaDmr = form.get("dmrEnabled") === "1";
      return okJson({ dmrEnabled: !!st.dlnaDmr, ip: "192.168.1.42" });
    }
    if (p === "/api/dlna/discover" || p === "/api/dlna/browse" || p === "/api/dlna/play") {
      return okJson({ ok: true, status: "pending" });
    }
    if (p === "/api/dlna/res") {
      return okJson({
        done: true, busy: false, err: "",
        servers: [{ idx: 0, name: "Keenetic MiniDLNA (emu)" }, { idx: 1, name: "Synology NAS (emu)" }],
        entries: [
          { folder: true, id: "1", title: "Music / FLAC", url: "", cover: "" },
          { folder: false, id: "2", title: "01. Pink Floyd — Time.flac", url: "http://192.168.1.1:8200/MediaItems/1.flac", cover: "" }
        ]
      });
    }
    if (p === "/api/rec/toggle") {
      st.recActive = !st.recActive;
      st.recSec = st.recActive ? 15 : 0;
      st.recKB = st.recActive ? 240 : 0;
      st.recFile = st.recActive ? "EuropaPlus_2026-12-27_02-20-00.mp3" : "";
      return okJson({ ok: true, active: st.recActive, file: st.recFile });
    }
    if (p === "/api/touch/cal") {
      return okJson({ ok: true });
    }
    if (p === "/api/station/logo") {
      if (init && init.method === "POST") {
        const id = parseInt(u.searchParams.get("id") || "-1", 10);
        if (id >= 0 && stations[id]) stations[id].logo = "emu" + id;
        return okJson({ ok: true });
      }
      return Promise.resolve(new Response("", { status: 404 }));
    }
    if (p === "/api/station/logo/del") {
      const id = parseInt(u.searchParams.get("id") || "-1", 10);
      if (id >= 0 && stations[id]) stations[id].logo = "";
      return okJson({ ok: true });
    }
    if (p === "/api/pins") {
      return okJson({ tftType: 0, tftCs: 10, tftDc: 13, tftRst: 14, tftSclk: 12, tftMosi: 11, tftBlk: 9, i2sBclk: 18, i2sLrc: 17, i2sDout: 16, ampEn: true, ampPin: 21, touchType: 0, touchCs: -1, touchMiso: -1, touchIrq: -1, touchSda: -1, touchScl: -1, touchRst: -1 });
    }
    return okJson({ ok: true });
  };

  window.addEventListener("DOMContentLoaded", function() {
    document.body.classList.add("emu-phone-360");
    const bar = document.createElement("div");
    bar.id = "emuBar";
    bar.innerHTML =
      '<span class="emu-tag">Эмулятор UI:</span>' +
      '<button id="emuW360" class="on" onclick="window.__emuWidth(\'emu-phone-360\',this)">📱 360px</button>' +
      '<button id="emuW412" onclick="window.__emuWidth(\'emu-phone-412\',this)">📱 412px</button>' +
      '<button id="emuW580" onclick="window.__emuWidth(\'emu-desktop\',this)">🖥 580px</button>' +
      '<button id="emuAmp" class="on" onclick="window.__emuToggleAmp(this)">⚡ Усил: ВКЛ</button>' +
      '<button id="emuCtrl" onclick="window.__emuToggleCtrl(this)">🎛 Дека</button>';
    document.body.appendChild(bar);

    window.__emuWidth = function(cls, btn) {
      document.body.classList.remove("emu-phone-360", "emu-phone-412", "emu-desktop");
      document.body.classList.add(cls);
      ["emuW360", "emuW412", "emuW580"].forEach(id => {
        const el = document.getElementById(id);
        if (el) el.classList.toggle("on", el === btn);
      });
    };
    window.__emuToggleAmp = function(btn) {
      st.ampEnabled = !st.ampEnabled;
      btn.classList.toggle("on", st.ampEnabled);
      btn.textContent = st.ampEnabled ? "⚡ Усил: ВКЛ" : "⚡ Усил: ВЫКЛ";
      if (typeof fetchState === "function") fetchState();
    };
    window.__emuToggleCtrl = function(btn) {
      st.mode = (st.mode === "radio") ? "mp3" : "radio";
      btn.classList.toggle("on", st.mode === "mp3");
      if (typeof fetchState === "function") fetchState();
    };
  });
})();
</script>
"""


def main():
    src = WEB_UI_H.read_text(encoding="utf-8")
    m = re.search(
        r'const\s+char\s+INDEX_HTML\[\]\s+PROGMEM\s*=\s*R"rawliteral\((.*?)\)rawliteral";',
        src,
        re.S,
    )
    if not m:
        raise RuntimeError("Не удалось найти INDEX_HTML в src/web_ui.h")
    html = m.group(1).strip()
    if "</head>" not in html:
        raise RuntimeError("В INDEX_HTML отсутствует тег </head>")
    html = html.replace("</head>", MOCK_SNIPPET + "\n</head>", 1)
    OUT_HTML.write_text(html, encoding="utf-8")
    print(f"OK: {OUT_HTML} ({len(html)} bytes)")


if __name__ == "__main__":
    main()
