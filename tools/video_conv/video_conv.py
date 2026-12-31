#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Веб-GUI конвертер видео в MPEG-TS (.ts) для Wi-Fi Радио на ESP32-S3
(LibAvcS3 H.264 Baseline + AAC). Работает на любом Python 3.10+ без tkinter.
"""
import glob
import json
import os
import re
import shutil
import subprocess
import sys
import threading
import time
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

APP_DIR = Path(__file__).resolve().parent
DEFAULT_OUT_DIR = APP_DIR / "output"
HOST = "127.0.0.1"
PORT = 8766

PRESETS = [
    {"id": "180_12", "label": "320×180 (16:9, 12 fps) — рекомендуемый", "w": 320, "h": 180, "fps": 12, "bv": "280k", "max": "360k", "buf": "500k", "ba": "64k"},
    {"id": "144_15", "label": "256×144 (16:9, 15 fps) — супер-плавный", "w": 256, "h": 144, "fps": 15, "bv": "220k", "max": "300k", "buf": "420k", "ba": "64k"},
    {"id": "240_10", "label": "320×240 (4:3, 10 fps) — кино / мультфильмы 4:3", "w": 320, "h": 240, "fps": 10, "bv": "300k", "max": "400k", "buf": "550k", "ba": "64k"},
    {"id": "180_15", "label": "320×180 (16:9, 15 fps) — для лёгких сцен", "w": 320, "h": 180, "fps": 15, "bv": "340k", "max": "440k", "buf": "600k", "ba": "64k"},
]
PRESET_MAP = {p["id"]: p for p in PRESETS}


def find_ffmpeg() -> str | None:
    local = APP_DIR / ("ffmpeg.exe" if os.name == "nt" else "ffmpeg")
    if local.is_file():
        return str(local)
    in_path = shutil.which("ffmpeg")
    if in_path:
        return in_path
    try:
        import imageio_ffmpeg  # type: ignore
        p = imageio_ffmpeg.get_ffmpeg_exe()
        if p and os.path.isfile(p):
            return p
    except Exception:
        pass
    patterns = [
        str(APP_DIR.parent / "book_tts" / ".venv" / "Lib" / "site-packages" / "imageio_ffmpeg" / "binaries" / "ffmpeg*.exe"),
        str(APP_DIR.parent / "book_tts" / "python" / "Lib" / "site-packages" / "imageio_ffmpeg" / "binaries" / "ffmpeg*.exe"),
    ]
    for pat in patterns:
        hits = glob.glob(pat)
        if hits:
            return hits[0]
    return None


def parse_hms(s: str) -> float:
    parts = s.strip().split(":")
    if len(parts) != 3:
        return 0.0
    try:
        return int(parts[0]) * 3600 + int(parts[1]) * 60 + float(parts[2])
    except ValueError:
        return 0.0


def pick_files_dialog() -> list[str]:
    if os.name != "nt":
        return []
    ps = (
        "[Console]::OutputEncoding = [System.Text.Encoding]::UTF8; "
        "Add-Type -AssemblyName System.Windows.Forms; "
        "$f = New-Object System.Windows.Forms.Form; $f.TopMost = $true; $f.StartPosition = 'CenterScreen'; "
        "$d = New-Object System.Windows.Forms.OpenFileDialog; "
        "$d.Title = 'Выберите видеофайлы'; "
        "$d.Filter = 'Видео (*.mp4;*.mkv;*.avi;*.mov;*.webm;*.flv;*.wmv;*.m4v;*.ts)|*.mp4;*.mkv;*.avi;*.mov;*.webm;*.flv;*.wmv;*.m4v;*.ts|Все файлы (*.*)|*.*'; "
        "$d.Multiselect = $true; "
        "if ($d.ShowDialog($f) -eq 'OK') { $d.FileNames -join \"`n\" }; $f.Dispose()"
    )
    r = subprocess.run(["powershell", "-NoProfile", "-STA", "-Command", ps], capture_output=True, text=True, encoding="utf-8", errors="replace")
    return [line.strip() for line in r.stdout.splitlines() if line.strip()]


def pick_folder_dialog(initial: str) -> str:
    if os.name != "nt":
        return ""
    safe_init = initial.replace("'", "''")
    ps = (
        "[Console]::OutputEncoding = [System.Text.Encoding]::UTF8; "
        "Add-Type -AssemblyName System.Windows.Forms; "
        "$f = New-Object System.Windows.Forms.Form; $f.TopMost = $true; $f.StartPosition = 'CenterScreen'; "
        "$d = New-Object System.Windows.Forms.FolderBrowserDialog; "
        "$d.Description = 'Выберите папку вывода (.ts) — можно сразу на microSD или USB'; "
        f"if (Test-Path '{safe_init}') {{ $d.SelectedPath = '{safe_init}'; }} "
        "if ($d.ShowDialog($f) -eq 'OK') { $d.SelectedPath }; $f.Dispose()"
    )
    r = subprocess.run(["powershell", "-NoProfile", "-STA", "-Command", ps], capture_output=True, text=True, encoding="utf-8", errors="replace")
    return r.stdout.strip()


def disable_console_quick_edit():
    if os.name != "nt":
        return
    try:
        import ctypes
        k32 = ctypes.windll.kernel32
        h = k32.GetStdHandle(-10)  # STD_INPUT_HANDLE
        mode = ctypes.c_uint32()
        if k32.GetConsoleMode(h, ctypes.byref(mode)):
            # Убираем ENABLE_QUICK_EDIT_MODE (0x0040), чтобы клик по консоли не замораживал сервер
            k32.SetConsoleMode(h, (mode.value & ~0x0040) | 0x0080)
    except Exception:
        pass


class State:
    def __init__(self):
        self.lock = threading.RLock()
        self.ffmpeg = find_ffmpeg()
        self.files: list[str] = []
        self.out_dir = str(DEFAULT_OUT_DIR)
        self.running = False
        self.cancel = False
        self.progress = 0.0
        self.file_pct = 0.0
        self.speed = ""
        self.time_info = ""
        self.status = "Готов к работе"
        self.logs: list[str] = []
        self.proc: subprocess.Popen | None = None

    def log(self, msg: str):
        with self.lock:
            self.logs.append(msg)
            if len(self.logs) > 200:
                self.logs = self.logs[-200:]


ST = State()


def worker_convert(files: list[str], out_dir: str, preset_id: str, scale_mode: str):
    p = PRESET_MAP.get(preset_id, PRESETS[0])
    w, h, fps = p["w"], p["h"], p["fps"]
    if scale_mode == "crop":
        vf = f"scale={w}:{h}:force_original_aspect_ratio=increase,crop={w}:{h},setsar=1"
    else:
        vf = f"scale={w}:{h}:force_original_aspect_ratio=decrease,pad={w}:{h}:(ow-iw)/2:(oh-ih)/2:black,setsar=1"

    total = len(files)
    ok = 0
    try:
        os.makedirs(out_dir, exist_ok=True)
        dur_re = re.compile(r"Duration:\s*(\d+:\d+:\d+\.\d+)")

        def fmt_hms(sec: float) -> str:
            s = max(0, int(sec))
            hh, rem = divmod(s, 3600)
            mm, ss = divmod(rem, 60)
            return f"{hh}:{mm:02d}:{ss:02d}" if hh else f"{mm:02d}:{ss:02d}"

        for i, src in enumerate(files):
            with ST.lock:
                if ST.cancel:
                    break
                ST.file_pct = 0.0
                ST.speed = ""
                ST.time_info = ""
                ST.status = f"Файл {i + 1}/{total}: {os.path.basename(src)} — 0.0%"
            stem = os.path.splitext(os.path.basename(src))[0]
            dst = os.path.join(out_dir, stem + ".ts")
            ST.log(f"[{i + 1}/{total}] {os.path.basename(src)} -> {os.path.basename(dst)}")

            cmd = [
                ST.ffmpeg, "-y", "-nostdin", "-hide_banner", "-loglevel", "info",
                "-nostats", "-progress", "pipe:1",
                "-fflags", "+genpts+discardcorrupt",
                "-i", src,
                "-map", "0:v:0", "-map", "0:a:0?", "-sn", "-dn",
                "-vf", vf,
                "-r", str(fps),
                "-c:v", "libx264", "-profile:v", "baseline", "-level", "2.1",
                "-tune", "fastdecode",
                "-pix_fmt", "yuv420p", "-bf", "0", "-refs", "1",
                "-g", str(fps), "-keyint_min", str(fps), "-sc_threshold", "0",
                "-preset", "fast",
                "-b:v", p["bv"], "-maxrate", p["max"], "-bufsize", p["buf"],
                "-c:a", "aac", "-profile:a", "aac_low", "-ar", "44100", "-ac", "2", "-b:a", p["ba"],
                "-max_muxing_queue_size", "1024", "-shortest",
                "-f", "mpegts", "-mpegts_copyts", "0",
                dst,
            ]
            creationflags = subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0
            try:
                proc = subprocess.Popen(
                    cmd, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                    text=True, encoding="utf-8", errors="replace",
                    bufsize=1, creationflags=creationflags
                )
                with ST.lock:
                    ST.proc = proc
                total_sec = 0.0
                cur_sec = 0.0
                cur_speed = ""
                err_tail: list[str] = []
                assert proc.stdout is not None
                for raw in proc.stdout:
                    if ST.cancel:
                        break
                    line = raw.strip()
                    if not line:
                        continue
                    if total_sec <= 0 and "Duration:" in line:
                        m = dur_re.search(line)
                        if m:
                            total_sec = parse_hms(m.group(1))
                    elif line.startswith("out_time_us=") or line.startswith("out_time_ms="):
                        val = line.split("=", 1)[1].strip()
                        if val.isdigit():
                            cur_sec = int(val) / 1_000_000.0
                    elif line.startswith("out_time="):
                        cur_sec = parse_hms(line.split("=", 1)[1].strip())
                    elif line.startswith("speed="):
                        cur_speed = line.split("=", 1)[1].strip()
                    elif line.startswith("progress="):
                        prog_val = line.split("=", 1)[1].strip()
                        if prog_val == "end":
                            file_pct = 100.0
                        elif total_sec > 0:
                            file_pct = min(99.9, (cur_sec / total_sec) * 100.0)
                        else:
                            file_pct = 0.0
                        overall_pct = min(100.0, (i + file_pct / 100.0) * 100.0 / total)
                        t_info = f"{fmt_hms(cur_sec)} / {fmt_hms(total_sec)}" if total_sec > 0 else fmt_hms(cur_sec)
                        spd_txt = f" · {cur_speed}" if cur_speed and cur_speed != "N/A" else ""
                        with ST.lock:
                            ST.file_pct = round(file_pct, 1)
                            ST.progress = round(overall_pct, 1)
                            ST.speed = cur_speed
                            ST.time_info = t_info
                            ST.status = f"Файл {i + 1}/{total}: {file_pct:.1f}% ({t_info}{spd_txt})"
                    elif any(k in line.lower() for k in ("error", "invalid", "failed")):
                        err_tail.append(line)
                        if len(err_tail) > 5:
                            err_tail.pop(0)
                rc = proc.wait()
                if rc == 0 and not ST.cancel:
                    ok += 1
                    mb = os.path.getsize(dst) / (1024 * 1024) if os.path.isfile(dst) else 0
                    ST.log(f"  OK — 100% ({mb:.1f} МБ)")
                elif ST.cancel:
                    ST.log("  Отменено.")
                else:
                    ST.log(f"  Ошибка ffmpeg (код {rc})")
                    for el in err_tail:
                        ST.log(f"    {el}")
            except Exception as exc:
                ST.log(f"  Исключение: {exc}")
            finally:
                with ST.lock:
                    ST.proc = None
    except Exception as exc:
        ST.log(f"Ошибка: {exc}")
    finally:
        with ST.lock:
            ST.running = False
            if ST.cancel:
                ST.status = "Отменено пользователем"
            else:
                ST.file_pct = 100.0
                ST.progress = 100.0
                ST.status = f"Готово: {ok} из {total} файлов (100%)"
        if not ST.cancel:
            ST.log(f"=== Завершено: {ok}/{total}. Папка: {out_dir} ===")


HTML = r"""<!doctype html>
<html lang="ru">
<head>
<meta charset="utf-8">
<title>Wi-Fi Radio ESP32-S3 — Конвертер видео в .ts</title>
<style>
  * { box-sizing: border-box; }
  body { margin:0; font-family: system-ui, -apple-system, Segoe UI, sans-serif; background:#0b1120; color:#e2e8f0; }
  .wrap { max-width: 780px; margin: 22px auto; padding: 0 16px; }
  .card { background:#111c33; border:1px solid #243b61; border-radius:14px; padding:16px; margin-bottom:14px; }
  h1 { margin:0 0 6px; font-size:1.3rem; color:#7dd3fc; }
  .sub { font-size:0.86rem; color:#94a3b8; margin-bottom:10px; }
  .row { display:flex; gap:8px; align-items:center; flex-wrap:wrap; margin-bottom:10px; }
  button { background:#2563eb; color:#fff; border:none; border-radius:8px; padding:8px 14px; cursor:pointer; font-weight:600; font-size:0.88rem; }
  button:hover { background:#1d4ed8; }
  button:disabled { opacity:0.45; cursor:default; }
  button.sec { background:#1e293b; border:1px solid #334155; color:#cbd5e1; }
  button.sec:hover { background:#334155; }
  button.red { background:#dc2626; }
  button.ok { background:#16a34a; }
  select, input[type=text] { background:#0f172a; color:#f1f5f9; border:1px solid #334155; border-radius:8px; padding:8px 10px; font-size:0.88rem; }
  input[type=text] { flex:1; min-width:220px; }
  .list { background:#0f172a; border:1px solid #1e293b; border-radius:10px; max-height:190px; overflow-y:auto; padding:6px; }
  .item { display:flex; justify-content:space-between; align-items:center; padding:6px 8px; border-bottom:1px solid #1e293b; font-size:0.86rem; }
  .item:last-child { border-bottom:none; }
  .bar-bg { width:100%; height:14px; background:#0f172a; border-radius:7px; overflow:hidden; border:1px solid #1e293b; margin:8px 0; }
  .bar { height:100%; width:0%; background:linear-gradient(90deg,#38bdf8,#22c55e); transition:width .25s; }
  pre { background:#090f1d; border:1px solid #1e293b; border-radius:10px; padding:10px; height:145px; overflow-y:auto; font-size:0.8rem; color:#94a3b8; margin:0; white-space:pre-wrap; }
  .badge-ok { color:#4ade80; font-weight:600; }
  .badge-err { color:#f87171; font-weight:600; }
</style>
</head>
<body>
<div class="wrap">
  <div class="card">
    <h1>🎬 Конвертер видео в .ts для Wi-Fi Радио ESP32-S3</h1>
    <div class="sub">H.264 Baseline + AAC (MPEG-TS) · <span id="ffBadge">проверка ffmpeg...</span></div>

    <div class="row">
      <button onclick="addFiles()">➕ Добавить видеофайлы...</button>
      <button class="sec" onclick="clearFiles()">Очистить список</button>
    </div>
    <div id="fileList" class="list"><div style="color:#64748b;padding:8px;">Список пуст. Нажмите «Добавить видеофайлы...»</div></div>
  </div>

  <div class="card">
    <div class="row">
      <label>Пресет:</label>
      <select id="preset"></select>
    </div>
    <div class="row">
      <label>Масштаб:</label>
      <label><input type="radio" name="scale" value="fit" checked> Вписать с полями (без обрезки)</label>
      <label><input type="radio" name="scale" value="crop"> Заполнить экран (обрезка краёв)</label>
    </div>
    <div class="row">
      <label>Папка вывода:</label>
      <input type="text" id="outDir">
      <button class="sec" onclick="pickOut()">Обзор...</button>
      <button class="sec" onclick="openOut()">📂 Открыть</button>
    </div>
    <div class="row" style="margin-top:12px;">
      <button class="ok" id="btnStart" onclick="startConv()">▶ Конвертировать в .ts</button>
      <button class="red" id="btnCancel" onclick="cancelConv()" disabled>⏹ Отмена</button>
      <span id="statusTxt" style="margin-left:auto; color:#fde047; font-weight:600;">Готов</span>
    </div>
    <div class="bar-bg" style="position:relative;height:22px;"><div id="bar" class="bar"></div><div id="barPct" style="position:absolute;inset:0;display:flex;align-items:center;justify-content:center;font-size:0.8rem;font-weight:700;color:#fff;text-shadow:0 1px 2px #000;">0%</div></div>
    <pre id="logBox"></pre>
  </div>
</div>
<script>
const $ = id => document.getElementById(id);
let initialized = false;

async function api(url, body) {
  const opt = body !== undefined
    ? { method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify(body) }
    : { cache:'no-store' };
  const r = await fetch(url, opt);
  return r.json();
}

function render(s) {
  if (!initialized) {
    initialized = true;
    $('preset').innerHTML = s.presets.map(p => `<option value="${p.id}">${p.label}</option>`).join('');
    $('outDir').value = s.out_dir;
  }
  $('ffBadge').innerHTML = s.ffmpeg
    ? `<span class="badge-ok">ffmpeg: ${s.ffmpeg}</span>`
    : `<span class="badge-err">ffmpeg НЕ НАЙДЕН! Положите ffmpeg.exe в tools/video_conv/</span>`;
  $('fileList').innerHTML = s.files.length
    ? s.files.map((f, i) => `<div class="item"><span>${i+1}. <b>${f.split(/[\\/]/).pop()}</b> <span style="color:#64748b;font-size:0.78rem;">(${f})</span></span><button class="sec" style="padding:3px 8px;" onclick="delFile(${i})">✕</button></div>`).join('')
    : '<div style="color:#64748b;padding:8px;">Список пуст. Нажмите «Добавить видеофайлы...»</div>';
  $('btnStart').disabled = s.running || !s.ffmpeg || !s.files.length;
  $('btnCancel').disabled = !s.running;
  $('statusTxt').textContent = s.status;
  $('bar').style.width = (s.progress || 0) + '%';
  $('barPct').textContent = (s.running || s.progress > 0) ? ((s.progress || 0).toFixed(1) + '%') : '0%';
  $('logBox').textContent = s.logs.join('\n');
  $('logBox').scrollTop = $('logBox').scrollHeight;
}

let polling = false;
async function poll() {
  if (polling) return;
  polling = true;
  try { render(await api('/api/state')); } catch(_) {}
  finally { polling = false; }
}
async function addFiles() { render(await api('/api/pick_files', {})); }
async function delFile(i) { render(await api('/api/del_file', {idx:i})); }
async function clearFiles() { render(await api('/api/clear', {})); }
async function pickOut() {
  const s = await api('/api/pick_out', {cur: $('outDir').value});
  if (s.out_dir) $('outDir').value = s.out_dir;
  render(s);
}
async function openOut() { await api('/api/open_out', {out_dir: $('outDir').value}); }
async function startConv() {
  const scale = document.querySelector('input[name=scale]:checked').value;
  render(await api('/api/start', { preset: $('preset').value, scale, out_dir: $('outDir').value }));
}
async function cancelConv() { render(await api('/api/cancel', {})); }

poll();
setInterval(poll, 700);
</script>
</body>
</html>
"""


class Handler(BaseHTTPRequestHandler):
    def log_message(self, fmt, *args):
        return

    def _send_json(self, obj, code=200):
        data = json.dumps(obj, ensure_ascii=False).encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(data)

    def _state_dict(self):
        with ST.lock:
            return {
                "ffmpeg": os.path.basename(ST.ffmpeg) if ST.ffmpeg else None,
                "files": list(ST.files),
                "out_dir": ST.out_dir,
                "running": ST.running,
                "progress": ST.progress,
                "status": ST.status,
                "logs": list(ST.logs),
                "presets": PRESETS,
            }

    def do_GET(self):
        if self.path == "/" or self.path.startswith("/?"):
            data = HTML.encode("utf-8")
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(data)))
            self.send_header("Connection", "close")
            self.end_headers()
            self.wfile.write(data)
            return
        if self.path == "/api/state":
            self._send_json(self._state_dict())
            return
        self.send_error(404)

    def do_POST(self):
        ln = int(self.headers.get("Content-Length", "0"))
        body = json.loads(self.rfile.read(ln).decode("utf-8")) if ln > 0 else {}

        if self.path == "/api/pick_files":
            picked = pick_files_dialog()
            with ST.lock:
                for p in picked:
                    if p not in ST.files:
                        ST.files.append(p)
            self._send_json(self._state_dict())
            return
        if self.path == "/api/del_file":
            idx = int(body.get("idx", -1))
            with ST.lock:
                if 0 <= idx < len(ST.files):
                    ST.files.pop(idx)
            self._send_json(self._state_dict())
            return
        if self.path == "/api/clear":
            with ST.lock:
                ST.files.clear()
            self._send_json(self._state_dict())
            return
        if self.path == "/api/pick_out":
            cur = body.get("cur") or ST.out_dir
            picked = pick_folder_dialog(cur)
            if picked:
                with ST.lock:
                    ST.out_dir = picked
            self._send_json(self._state_dict())
            return
        if self.path == "/api/open_out":
            d = (body.get("out_dir") or ST.out_dir).strip()
            os.makedirs(d, exist_ok=True)
            if os.name == "nt":
                os.startfile(d)
            self._send_json({"ok": True})
            return
        if self.path == "/api/start":
            with ST.lock:
                if ST.running or not ST.ffmpeg or not ST.files:
                    self._send_json(self._state_dict())
                    return
                ST.out_dir = (body.get("out_dir") or ST.out_dir).strip() or str(DEFAULT_OUT_DIR)
                ST.running = True
                ST.cancel = False
                ST.progress = 0.0
                ST.status = "Запуск..."
                files = list(ST.files)
                out_dir = ST.out_dir
            threading.Thread(
                target=worker_convert,
                args=(files, out_dir, body.get("preset", "180_15"), body.get("scale", "fit")),
                daemon=True,
            ).start()
            self._send_json(self._state_dict())
            return
        if self.path == "/api/cancel":
            with ST.lock:
                ST.cancel = True
                if ST.proc and ST.proc.poll() is None:
                    try:
                        ST.proc.terminate()
                    except Exception:
                        pass
                ST.status = "Отмена..."
            self._send_json(self._state_dict())
            return
        self.send_error(404)


def main():
    disable_console_quick_edit()
    ThreadingHTTPServer.allow_reuse_address = True
    srv = ThreadingHTTPServer((HOST, PORT), Handler)
    url = f"http://{HOST}:{PORT}/"
    print(f"Конвертер видео запущен: {url}")
    print(f"ffmpeg: {ST.ffmpeg or 'НЕ НАЙДЕН'}")
    print("Закройте это окно для выхода.")
    threading.Timer(0.6, lambda: webbrowser.open(url)).start()
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        srv.server_close()


if __name__ == "__main__":
    main()
