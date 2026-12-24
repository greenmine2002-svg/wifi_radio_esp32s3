#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
GUI-конвертер текстовых книг (.fb2, .fb2.zip, .txt, .epub) в MP3
для Wi-Fi Радио ESP32-S3 («Аудиокниги SD/USB»).
Движки:
  - Silero TTS v5.6 + RUAccent (100% офлайн, умная расстановка ударений и «ё»)
  - Microsoft Edge TTS (онлайн, нейронные голоса Дмитрий / Светлана)
"""

import asyncio
import base64
import html
import io
import json
import os
import re
import shutil
import subprocess
import sys
import threading
import time
import urllib.request
import wave
import webbrowser
import zipfile
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse
import xml.etree.ElementTree as ET

import numpy as np

BASE_DIR = Path(__file__).resolve().parent
MODELS_DIR = BASE_DIR / "models"
MODEL_FILE = MODELS_DIR / "v5_6_ru.pt"
MODEL_URL = "https://models.silero.ai/models/tts/ru/v5_6_ru.pt"
RUACCENT_DIR = MODELS_DIR / "ruaccent"
DEFAULT_OUT_DIR = BASE_DIR / "output"

HOST = "127.0.0.1"
PORT = 8765

SILERO_VOICES = [
    {"id": "kseniya", "name": "Ксения (жен., мягкий дикторский)"},
    {"id": "xenia",   "name": "Ксения 2 (жен., выразительный)"},
    {"id": "baya",    "name": "Бая (жен., спокойный)"},
    {"id": "eugene",  "name": "Евгений (муж., спокойный дикторский)"},
    {"id": "aidar",   "name": "Айдар (муж., чёткий)"},
]

EDGE_VOICES = [
    {"id": "ru-RU-DmitryNeural",   "name": "Дмитрий (муж., Edge Neural)"},
    {"id": "ru-RU-SvetlanaNeural", "name": "Светлана (жен., Edge Neural)"},
]

# ---------------------------------------------------------------------------
# Состояние приложения
# ---------------------------------------------------------------------------
state_lock = threading.Lock()
current_book = {
    "loaded": False,
    "filename": "",
    "title": "",
    "author": "",
    "cover_bytes": None,
    "cover_mime": "image/jpeg",
    "chapters": [],  # [{"title": str, "text": str, "chars": int}]
}
job_state = {
    "running": False,
    "cancel": False,
    "done": False,
    "error": "",
    "status": "Готов к работе",
    "chapter_idx": 0,
    "chapter_total": 0,
    "chapter_name": "",
    "chunk_idx": 0,
    "chunk_total": 0,
    "percent": 0,
    "out_dir": "",
    "elapsed_sec": 0,
}

tts_lock = threading.Lock()
tts_model = None
tts_device = None
accent_lock = threading.Lock()
accent_model = None
ffmpeg_exe_cache = None


def check_pkg_installed(mod_name: str) -> bool:
    try:
        __import__(mod_name)
        return True
    except Exception:
        return False


def ensure_ruaccent_loaded():
    global accent_model
    with accent_lock:
        if accent_model is not None:
            return accent_model
        from ruaccent import RUAccent
        RUACCENT_DIR.mkdir(parents=True, exist_ok=True)
        print("[RUAccent] Загрузка модели ударений turbo3.1...")
        acc = RUAccent()
        acc.load(
            omograph_model_size="turbo3.1",
            use_dictionary=True,
            workdir=str(RUACCENT_DIR),
        )
        accent_model = acc
        print("[RUAccent] Готов к работе (офлайн)")
        return accent_model


def apply_ruaccent(text: str) -> str:
    try:
        acc = ensure_ruaccent_loaded()
        out = acc.process_all(text)
        return out if out else text
    except Exception as e:
        print(f"[RUAccent] Ошибка расстановки ударений: {e}")
        return text


def get_ffmpeg_exe() -> str:
    global ffmpeg_exe_cache
    if ffmpeg_exe_cache:
        return ffmpeg_exe_cache
    try:
        import imageio_ffmpeg
        ffmpeg_exe_cache = imageio_ffmpeg.get_ffmpeg_exe()
        return ffmpeg_exe_cache
    except Exception:
        pass
    found = shutil.which("ffmpeg")
    if found:
        ffmpeg_exe_cache = found
        return found
    raise RuntimeError("Не найден ffmpeg. Запустите install.bat для установки imageio-ffmpeg.")


def ensure_model_loaded(prefer_device: str = "auto"):
    global tts_model, tts_device
    import torch

    with tts_lock:
        if prefer_device == "cuda" and torch.cuda.is_available():
            target_dev = "cuda"
        elif prefer_device == "cpu":
            target_dev = "cpu"
        else:
            target_dev = "cuda" if torch.cuda.is_available() else "cpu"

        if tts_model is not None and tts_device == target_dev:
            return tts_model, tts_device

        MODELS_DIR.mkdir(parents=True, exist_ok=True)
        if not MODEL_FILE.exists() or MODEL_FILE.stat().st_size < 100_000_000:
            print(f"[TTS] Скачиваю модель Silero v5.6 ({MODEL_URL})...")
            urllib.request.urlretrieve(MODEL_URL, str(MODEL_FILE))

        torch.set_num_threads(max(1, min(6, os.cpu_count() or 4)))
        importer = torch.package.PackageImporter(str(MODEL_FILE))
        model = importer.load_pickle("tts_models", "model")
        model.to(torch.device(target_dev))
        tts_model = model
        tts_device = target_dev
        print(f"[TTS] Модель Silero v5.6 загружена на {target_dev.upper()}")
        return tts_model, tts_device


# ---------------------------------------------------------------------------
# Парсинг книг (.fb2, .fb2.zip, .txt, .epub)
# ---------------------------------------------------------------------------
def sanitize_filename(name: str, max_len: int = 80) -> str:
    name = re.sub(r'[<>:"/\\|?*\x00-\x1f]+', " ", name)
    name = re.sub(r"\s+", " ", name).strip(" .")
    if not name:
        name = "Untitled"
    return name[:max_len].strip(" .")


def strip_xml_ns(tag: str) -> str:
    return tag.rsplit("}", 1)[-1] if "}" in tag else tag


def extract_text_recursive(elem) -> str:
    parts = []
    if elem.text:
        parts.append(elem.text)
    for child in elem:
        parts.append(extract_text_recursive(child))
        if child.tail:
            parts.append(child.tail)
    return "".join(parts)


def parse_fb2_bytes(data: bytes, fallback_name: str):
    # Исправление распространённых проблем с кодировкой в старых FB2
    try:
        root = ET.fromstring(data)
    except ET.ParseError:
        text = data.decode("utf-8", errors="ignore")
        text = re.sub(r"[\x00-\x08\x0b\x0c\x0e-\x1f]", "", text)
        root = ET.fromstring(text.encode("utf-8"))

    title = ""
    author_parts = []
    cover_id = ""
    cover_bytes = None
    cover_mime = "image/jpeg"

    for elem in root.iter():
        tag = strip_xml_ns(elem.tag)
        if tag == "book-title" and not title:
            title = extract_text_recursive(elem).strip()
        elif tag == "author" and not author_parts:
            fn = ln = ""
            for ch in elem:
                ct = strip_xml_ns(ch.tag)
                if ct == "first-name":
                    fn = extract_text_recursive(ch).strip()
                elif ct == "last-name":
                    ln = extract_text_recursive(ch).strip()
            if fn or ln:
                author_parts.append(f"{fn} {ln}".strip())
        elif tag == "coverpage" and not cover_id:
            for ch in elem.iter():
                if strip_xml_ns(ch.tag) == "image":
                    for k, v in ch.attrib.items():
                        if k.endswith("href") and v:
                            cover_id = v.lstrip("#")
                            break
        elif tag == "binary" and cover_id:
            if elem.attrib.get("id") == cover_id and elem.text:
                try:
                    cover_bytes = base64.b64decode(elem.text)
                    cover_mime = elem.attrib.get("content-type", "image/jpeg")
                except Exception:
                    pass

    chapters = []

    def walk_section(sec, prefix=""):
        sec_title = ""
        paras = []
        sub_sections = []
        for ch in sec:
            ct = strip_xml_ns(ch.tag)
            if ct == "title":
                t_lines = []
                for p in ch:
                    t = re.sub(r"\s+", " ", extract_text_recursive(p)).strip()
                    if t:
                        t_lines.append(t)
                sec_title = ". ".join(t_lines)
            elif ct in ("p", "subtitle", "v"):
                t = re.sub(r"\s+", " ", extract_text_recursive(ch)).strip()
                if t:
                    paras.append(t)
            elif ct in ("poem", "cite", "epigraph"):
                for p in ch.iter():
                    if strip_xml_ns(p.tag) in ("p", "v", "text-author"):
                        t = re.sub(r"\s+", " ", extract_text_recursive(p)).strip()
                        if t:
                            paras.append(t)
            elif ct == "section":
                sub_sections.append(ch)

        full_title = sec_title or prefix or f"Глава {len(chapters) + 1}"
        if paras:
            body_text = "\n".join(paras)
            if len(body_text) >= 10:
                chapters.append({
                    "title": full_title[:90],
                    "text": body_text,
                    "chars": len(body_text),
                })
        for sub in sub_sections:
            walk_section(sub, full_title if not paras else "")

    for child in root:
        if strip_xml_ns(child.tag) == "body":
            name_attr = child.attrib.get("name", "")
            if name_attr.lower() == "notes":
                continue
            for sec in child:
                if strip_xml_ns(sec.tag) == "section":
                    walk_section(sec)

    if not chapters:
        all_p = [
            re.sub(r"\s+", " ", extract_text_recursive(el)).strip()
            for el in root.iter()
            if strip_xml_ns(el.tag) == "p"
        ]
        all_p = [p for p in all_p if p]
        if all_p:
            chapters = split_text_to_chapters("\n".join(all_p))

    return {
        "title": title or Path(fallback_name).stem,
        "author": ", ".join(author_parts),
        "cover_bytes": cover_bytes,
        "cover_mime": cover_mime,
        "chapters": chapters,
    }


def split_text_to_chapters(text: str, chunk_chars: int = 9000):
    lines = [ln.strip() for ln in text.replace("\r\n", "\n").replace("\r", "\n").split("\n")]
    chapter_re = re.compile(
        r"^(глава|часть|раздел|книга|пролог|эпилог|введение|chapter|part)\b.*",
        re.IGNORECASE,
    )
    chapters = []
    cur_title = "Начало"
    cur_buf = []

    for ln in lines:
        if not ln:
            continue
        if len(ln) <= 80 and chapter_re.match(ln) and cur_buf:
            body = "\n".join(cur_buf).strip()
            if body:
                chapters.append({"title": cur_title, "text": body, "chars": len(body)})
            cur_title = ln
            cur_buf = []
        else:
            if not cur_buf and len(ln) <= 80 and chapter_re.match(ln):
                cur_title = ln
            else:
                cur_buf.append(ln)

    if cur_buf:
        body = "\n".join(cur_buf).strip()
        if body:
            chapters.append({"title": cur_title, "text": body, "chars": len(body)})

    # Если книга не разбита на главы (1 огромный кусок) — делим на удобные части
    if len(chapters) <= 1:
        full_text = chapters[0]["text"] if chapters else text.strip()
        paras = [p.strip() for p in full_text.split("\n") if p.strip()]
        chapters = []
        buf = []
        buf_len = 0
        part_num = 1
        for p in paras:
            if buf and buf_len + len(p) > chunk_chars:
                body = "\n".join(buf)
                chapters.append({"title": f"Часть {part_num}", "text": body, "chars": len(body)})
                part_num += 1
                buf = [p]
                buf_len = len(p)
            else:
                buf.append(p)
                buf_len += len(p)
        if buf:
            body = "\n".join(buf)
            chapters.append({"title": f"Часть {part_num}", "text": body, "chars": len(body)})

    return chapters


def parse_txt_bytes(data: bytes, fallback_name: str):
    text = None
    for enc in ("utf-8-sig", "utf-8", "cp1251", "cp866", "latin-1"):
        try:
            text = data.decode(enc)
            break
        except UnicodeDecodeError:
            continue
    if text is None:
        text = data.decode("utf-8", errors="ignore")
    chapters = split_text_to_chapters(text)
    return {
        "title": Path(fallback_name).stem,
        "author": "",
        "cover_bytes": None,
        "cover_mime": "image/jpeg",
        "chapters": chapters,
    }


def parse_epub_bytes(data: bytes, fallback_name: str):
    zf = zipfile.ZipFile(io.BytesIO(data))
    names = zf.namelist()
    opf_path = next((n for n in names if n.lower().endswith(".opf")), None)
    title = Path(fallback_name).stem
    author = ""
    cover_bytes = None
    cover_mime = "image/jpeg"
    spine_files = []

    if opf_path:
        opf_dir = os.path.dirname(opf_path)
        root = ET.fromstring(zf.read(opf_path))
        manifest = {}
        cover_item_id = ""
        for el in root.iter():
            tag = strip_xml_ns(el.tag)
            if tag == "title" and el.text and title == Path(fallback_name).stem:
                title = el.text.strip()
            elif tag == "creator" and el.text and not author:
                author = el.text.strip()
            elif tag == "meta" and el.attrib.get("name") == "cover":
                cover_item_id = el.attrib.get("content", "")
            elif tag == "item":
                iid = el.attrib.get("id", "")
                href = el.attrib.get("href", "")
                mtype = el.attrib.get("media-type", "")
                props = el.attrib.get("properties", "")
                if iid and href:
                    manifest[iid] = (href, mtype)
                if "cover-image" in props and not cover_item_id:
                    cover_item_id = iid
            elif tag == "itemref":
                idref = el.attrib.get("idref", "")
                if idref in manifest:
                    href, _ = manifest[idref]
                    full = f"{opf_dir}/{href}" if opf_dir else href
                    spine_files.append(full.replace("\\", "/"))

        if cover_item_id and cover_item_id in manifest:
            href, mtype = manifest[cover_item_id]
            full = f"{opf_dir}/{href}" if opf_dir else href
            full = full.replace("\\", "/")
            if full in names:
                cover_bytes = zf.read(full)
                cover_mime = mtype or "image/jpeg"

    if not spine_files:
        spine_files = sorted(
            n for n in names if n.lower().endswith((".xhtml", ".html", ".htm"))
        )

    chapters = []
    for sp in spine_files:
        if sp not in names:
            continue
        raw = zf.read(sp).decode("utf-8", errors="ignore")
        # Убираем <script>/<style> и достаём заголовки/текст
        raw = re.sub(r"(?is)<(script|style).*?</\1>", "", raw)
        m_h = re.search(r"(?is)<h[1-3][^>]*>(.*?)</h[1-3]>", raw)
        ch_title = html.unescape(re.sub(r"<[^>]+>", "", m_h.group(1))).strip() if m_h else ""
        # Заменяем закрывающие теги абзацев на перенос строки
        txt = re.sub(r"(?i)</(p|div|h[1-6]|br|li)>", "\n", raw)
        txt = html.unescape(re.sub(r"<[^>]+>", "", txt))
        lines = [re.sub(r"\s+", " ", ln).strip() for ln in txt.split("\n")]
        lines = [ln for ln in lines if ln]
        body = "\n".join(lines)
        if len(body) >= 40:
            chapters.append({
                "title": (ch_title or f"Глава {len(chapters) + 1}")[:90],
                "text": body,
                "chars": len(body),
            })

    return {
        "title": title,
        "author": author,
        "cover_bytes": cover_bytes,
        "cover_mime": cover_mime,
        "chapters": chapters,
    }


def parse_book_file(filename: str, data: bytes):
    low = filename.lower()
    if low.endswith(".fb2.zip") or low.endswith(".zip"):
        zf = zipfile.ZipFile(io.BytesIO(data))
        fb2_name = next((n for n in zf.namelist() if n.lower().endswith(".fb2")), None)
        if fb2_name:
            return parse_fb2_bytes(zf.read(fb2_name), fb2_name)
        txt_name = next((n for n in zf.namelist() if n.lower().endswith(".txt")), None)
        if txt_name:
            return parse_txt_bytes(zf.read(txt_name), txt_name)
        raise ValueError("В ZIP-архиве не найден файл .fb2 или .txt")
    elif low.endswith(".fb2"):
        return parse_fb2_bytes(data, filename)
    elif low.endswith(".epub"):
        return parse_epub_bytes(data, filename)
    elif low.endswith(".txt"):
        return parse_txt_bytes(data, filename)
    else:
        raise ValueError("Поддерживаются форматы: .fb2, .fb2.zip, .txt, .epub")


# ---------------------------------------------------------------------------
# Подготовка текста и синтез Silero TTS v4
# ---------------------------------------------------------------------------
def clean_for_silero(text: str) -> str:
    text = text.replace("—", " - ").replace("–", " - ").replace("…", "...")
    text = text.replace("«", '"').replace("»", '"').replace("„", '"').replace("“", '"')
    # Заменяем латиницу на пробелы только если это не одиночные буквы, но сохраняем кириллицу и знаки
    text = re.sub(r"[^\w\s.,!?;:\-()+ёЁа-яА-Яa-zA-Z]", " ", text)
    # Простые числа -> оставляем (Silero v4 не любит цифры — преобразуем базово или пробелами)
    text = re.sub(r"\s+", " ", text).strip()
    return text


def split_into_tts_chunks(text: str, max_chars: int = 700):
    chunks = []
    for para in text.split("\n"):
        para = clean_for_silero(para)
        if not para or not re.search(r"[а-яА-ЯёЁa-zA-Z]", para):
            continue
        if len(para) <= max_chars:
            chunks.append(para)
            continue
        # Режем по предложениям
        sents = re.split(r"(?<=[.!?…])\s+", para)
        cur = ""
        for s in sents:
            if not s:
                continue
            if len(cur) + len(s) + 1 <= max_chars:
                cur = f"{cur} {s}".strip()
            else:
                if cur:
                    chunks.append(cur)
                if len(s) <= max_chars:
                    cur = s
                else:
                    # Очень длинное предложение режем по запятым/словам
                    words = s.split(" ")
                    cur = ""
                    for w in words:
                        if len(cur) + len(w) + 1 <= max_chars:
                            cur = f"{cur} {w}".strip()
                        else:
                            if cur:
                                chunks.append(cur)
                            cur = w
        if cur:
            chunks.append(cur)
    return chunks


def pack_chunks_for_edge(chunks, max_chars: int = 3500):
    """Склеивает короткие абзацы в крупные блоки (~3500 знаков),
    чтобы Edge TTS делал в 10-20 раз меньше запросов к серверу Microsoft."""
    packed = []
    cur = ""
    for ch in chunks:
        if not ch:
            continue
        if not cur:
            cur = ch
        elif len(cur) + len(ch) + 2 <= max_chars:
            cur = cur + "\n\n" + ch
        else:
            packed.append(cur)
            cur = ch
    if cur:
        packed.append(cur)
    return packed


def speed_to_ssml_rate(speed: float) -> str:
    pct = int(round(max(0.6, min(1.6, speed)) * 100))
    return f"{pct}%"


def speed_to_edge_rate(speed: float) -> str:
    delta = int(round((max(0.6, min(1.6, speed)) - 1.0) * 100))
    return f"{delta:+d}%"


def synth_edge_mp3_bytes(
    text: str,
    voice: str,
    speed: float,
    proxy: str = "",
    check_cancel: bool = False,
) -> bytes:
    import edge_tts

    rate_str = speed_to_edge_rate(speed)
    proxy_val = proxy.strip() or None

    async def _run():
        comm = edge_tts.Communicate(
            text=text,
            voice=voice,
            rate=rate_str,
            proxy=proxy_val,
            max_retries=1,
        )
        parts = []
        async for msg in comm.stream():
            if msg["type"] == "audio":
                parts.append(msg["data"])
        return b"".join(parts)

    delays = (2, 5)
    last_err = None
    for attempt in range(len(delays) + 1):
        if check_cancel:
            with state_lock:
                if job_state["cancel"]:
                    return b""
        try:
            data = asyncio.run(_run())
            if data:
                return data
            last_err = RuntimeError("Edge TTS вернул пустой аудиопоток")
        except Exception as e:
            last_err = e
            if attempt < len(delays):
                wait_s = delays[attempt]
                if check_cancel:
                    with state_lock:
                        job_state["status"] = f"[EDGE] Повтор {attempt + 2}/{len(delays) + 1} через {wait_s} с (Microsoft сбросил соединение)…"
                for _ in range(wait_s * 2):
                    if check_cancel:
                        with state_lock:
                            if job_state["cancel"]:
                                return b""
                    time.sleep(0.5)

    err_s = str(last_err)
    if "ConnectionClosedBeforeAudio" in err_s or "1006" in err_s or "403" in err_s:
        raise RuntimeError(
            "Edge TTS отклонил соединение (Microsoft ограничил IP или нужен прокси/VPN). "
            "Укажите прокси или переключитесь на офлайн-движок Silero v4."
        )
    raise RuntimeError(f"Ошибка Edge TTS: {err_s}")


def synth_chunk_pcm16(
    model,
    text: str,
    speaker: str,
    speed: float,
    sample_rate: int = 48000,
    use_ruaccent: bool = True,
) -> bytes:
    src_text = apply_ruaccent(text) if use_ruaccent else text
    escaped = html.escape(src_text, quote=False)
    rate_str = speed_to_ssml_rate(speed)
    ssml = f'<speak><prosody rate="{rate_str}">{escaped}</prosody></speak>'
    try:
        audio = model.apply_tts(
            ssml_text=ssml,
            speaker=speaker,
            sample_rate=sample_rate,
            put_accent=True,
            put_yo=True,
            put_stress_homo=True,
            put_yo_homo=True,
        )
    except Exception:
        # Фолбэк без SSML, если попался нестандартный символ
        plain = re.sub(r"[^а-яА-ЯёЁ+\s.,!?;:\-]", " ", src_text)
        plain = re.sub(r"\s+", " ", plain).strip()
        if not plain or not re.search(r"[а-яА-ЯёЁ]", plain):
            return b""
        audio = model.apply_tts(
            text=plain,
            speaker=speaker,
            sample_rate=sample_rate,
            put_accent=True,
            put_yo=True,
            put_stress_homo=True,
            put_yo_homo=True,
        )
    arr = audio.detach().cpu().numpy()
    arr = np.clip(arr, -1.0, 1.0)
    pcm16 = (arr * 32767.0).astype(np.int16)
    return pcm16.tobytes()


def encode_mp3_stream_to_file(
    mp3_bytes: bytes,
    out_path: Path,
    bitrate_kbps: int,
    title: str,
    album: str,
    artist: str,
    track_num: int,
):
    ffmpeg = get_ffmpeg_exe()
    cmd = [
        ffmpeg,
        "-y",
        "-f", "mp3",
        "-i", "pipe:0",
        "-codec:a", "libmp3lame",
        "-b:a", f"{bitrate_kbps}k",
        "-metadata", f"title={title}",
        "-metadata", f"album={album}",
        "-metadata", f"artist={artist}",
        "-metadata", f"track={track_num}",
        str(out_path),
    ]
    creationflags = subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0
    proc = subprocess.run(
        cmd,
        input=mp3_bytes,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.PIPE,
        creationflags=creationflags,
    )
    if proc.returncode != 0:
        err = proc.stderr.decode("utf-8", errors="ignore")[-300:]
        raise RuntimeError(f"Ошибка ffmpeg: {err}")


def pcm16_to_wav_bytes(pcm_bytes: bytes, sample_rate: int = 48000) -> bytes:
    buf = io.BytesIO()
    with wave.open(buf, "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(sample_rate)
        wf.writeframes(pcm_bytes)
    return buf.getvalue()


def encode_pcm16_to_mp3(
    pcm_bytes: bytes,
    out_path: Path,
    bitrate_kbps: int,
    title: str,
    album: str,
    artist: str,
    track_num: int,
    sample_rate: int = 48000,
):
    ffmpeg = get_ffmpeg_exe()
    cmd = [
        ffmpeg,
        "-y",
        "-f", "s16le",
        "-ar", str(sample_rate),
        "-ac", "1",
        "-i", "pipe:0",
        "-codec:a", "libmp3lame",
        "-b:a", f"{bitrate_kbps}k",
        "-metadata", f"title={title}",
        "-metadata", f"album={album}",
        "-metadata", f"artist={artist}",
        "-metadata", f"track={track_num}",
        str(out_path),
    ]
    creationflags = subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0
    proc = subprocess.run(
        cmd,
        input=pcm_bytes,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.PIPE,
        creationflags=creationflags,
    )
    if proc.returncode != 0:
        err = proc.stderr.decode("utf-8", errors="ignore")[-300:]
        raise RuntimeError(f"Ошибка ffmpeg: {err}")


def run_conversion_job(
    indices,
    engine,
    speaker,
    speed,
    bitrate,
    device_pref,
    use_ruaccent,
    proxy,
    out_root,
):
    t_start = time.time()
    try:
        with state_lock:
            book_title = current_book["title"] or "Аудиокнига"
            book_author = current_book["author"] or ""
            cover_bytes = current_book["cover_bytes"]
            all_ch = list(current_book["chapters"])

        selected = [(i, all_ch[i]) for i in indices if 0 <= i < len(all_ch)]
        if not selected:
            raise RuntimeError("Не выбрано ни одной главы")

        model = None
        dev = "edge"
        if engine == "silero":
            with state_lock:
                job_state["status"] = "Загрузка модели Silero v5.6..."
            model, dev = ensure_model_loaded(device_pref)
            if use_ruaccent:
                with state_lock:
                    job_state["status"] = "Загрузка модели ударений RUAccent..."
                ensure_ruaccent_loaded()
        else:
            with state_lock:
                job_state["status"] = "Подготовка Edge TTS (онлайн)..."

        out_base = Path(out_root) if out_root else DEFAULT_OUT_DIR
        book_dir = out_base / sanitize_filename(book_title)
        book_dir.mkdir(parents=True, exist_ok=True)

        # Сохраняем обложку cover.jpg (под наш плеер «Аудиокниги SD/USB»)
        if cover_bytes:
            try:
                (book_dir / "cover.jpg").write_bytes(cover_bytes)
            except Exception:
                pass

        pause_pcm = bytes(int(48000 * 0.45) * 2)  # 0.45 сек тишины между абзацами
        tag_label = "EDGE" if engine == "edge" else (f"{dev.upper()}+RUAccent" if use_ruaccent else dev.upper())

        total_ch = len(selected)
        for pos, (orig_idx, ch) in enumerate(selected, start=1):
            with state_lock:
                if job_state["cancel"]:
                    job_state["status"] = "Остановлено пользователем"
                    job_state["running"] = False
                    return
                job_state["chapter_idx"] = pos
                job_state["chapter_total"] = total_ch
                job_state["chapter_name"] = ch["title"]
                job_state["status"] = f"[{tag_label}] Озвучка главы {pos}/{total_ch}: {ch['title']}"
                job_state["out_dir"] = str(book_dir)

            # Добавляем озвучку названия главы в начало
            ch_text = f"{ch['title']}.\n{ch['text']}"
            chunk_lim = 2000 if engine == "edge" else 700
            chunks = split_into_tts_chunks(ch_text, max_chars=chunk_lim)
            if engine == "edge":
                chunks = pack_chunks_for_edge(chunks, max_chars=2000)
            if not chunks:
                continue

            num_prefix = f"{pos:02d}" if total_ch < 100 else f"{pos:03d}"
            mp3_name = f"{num_prefix} - {sanitize_filename(ch['title'], 55)}.mp3"
            out_mp3 = book_dir / mp3_name

            # Пропускаем уже готовые главы (удобно при докачке после обрыва сети)
            if out_mp3.exists() and out_mp3.stat().st_size > 2048:
                with state_lock:
                    job_state["percent"] = min(99, int((pos / total_ch) * 100))
                continue

            if engine == "edge":
                mp3_parts = []
                for ci, chunk in enumerate(chunks, start=1):
                    with state_lock:
                        if job_state["cancel"]:
                            job_state["status"] = "Остановлено пользователем"
                            job_state["running"] = False
                            return
                        job_state["chunk_idx"] = ci
                        job_state["chunk_total"] = len(chunks)
                        ch_frac = ((pos - 1) + (ci / max(1, len(chunks)))) / total_ch
                        job_state["percent"] = min(99, int(ch_frac * 100))
                        job_state["elapsed_sec"] = int(time.time() - t_start)

                    part = synth_edge_mp3_bytes(chunk, speaker, speed, proxy, check_cancel=True)
                    if part:
                        mp3_parts.append(part)
                    if ci < len(chunks):
                        time.sleep(0.35)
                if mp3_parts:
                    encode_mp3_stream_to_file(
                        b"".join(mp3_parts),
                        out_mp3,
                        bitrate_kbps=bitrate,
                        title=ch["title"],
                        album=book_title,
                        artist=book_author or book_title,
                        track_num=pos,
                    )
            else:
                pcm_parts = []
                for ci, chunk in enumerate(chunks, start=1):
                    with state_lock:
                        if job_state["cancel"]:
                            job_state["status"] = "Остановлено пользователем"
                            job_state["running"] = False
                            return
                        job_state["chunk_idx"] = ci
                        job_state["chunk_total"] = len(chunks)
                        ch_frac = ((pos - 1) + (ci / max(1, len(chunks)))) / total_ch
                        job_state["percent"] = min(99, int(ch_frac * 100))
                        job_state["elapsed_sec"] = int(time.time() - t_start)

                    pcm = synth_chunk_pcm16(model, chunk, speaker, speed, 48000, use_ruaccent=use_ruaccent)
                    if pcm:
                        pcm_parts.append(pcm)
                        pcm_parts.append(pause_pcm)

                if pcm_parts:
                    encode_pcm16_to_mp3(
                        b"".join(pcm_parts),
                        book_dir / mp3_name,
                        bitrate_kbps=bitrate,
                        title=ch["title"],
                        album=book_title,
                        artist=book_author or book_title,
                        track_num=pos,
                        sample_rate=48000,
                    )

        with state_lock:
            job_state["percent"] = 100
            job_state["done"] = True
            job_state["running"] = False
            job_state["elapsed_sec"] = int(time.time() - t_start)
            job_state["status"] = f"Готово! Сохранено в {book_dir}"
    except Exception as e:
        with state_lock:
            job_state["error"] = str(e)
            job_state["status"] = f"Ошибка: {e}"
            job_state["running"] = False


# ---------------------------------------------------------------------------
# Встроенный офлайн HTML/CSS/JS интерфейс
# ---------------------------------------------------------------------------
INDEX_HTML = r"""<!DOCTYPE html>
<html lang="ru">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Конвертер книг в MP3 (Silero + RUAccent / Edge TTS)</title>
<style>
  :root {
    --bg: #111318; --card: #1a1d24; --card2: #222630; --bd: #2e3442;
    --fg: #edf1f7; --muted: #9aa4b5; --gold: #e6c07b; --gold2: #c99748;
    --ok: #34d399; --err: #f87171; --blue: #60a5fa;
  }
  * { box-sizing: border-box; }
  body { margin: 0; font-family: system-ui, -apple-system, 'Segoe UI', sans-serif; background: var(--bg); color: var(--fg); }
  .wrap { max-width: 960px; margin: 0 auto; padding: 20px 16px 40px; }
  header { display: flex; align-items: center; justify-content: space-between; gap: 12px; margin-bottom: 18px; border-bottom: 1px solid var(--bd); padding-bottom: 12px; }
  header h1 { margin: 0; font-size: 1.35rem; color: var(--gold); }
  .pill { font-size: 0.78rem; padding: 4px 10px; border-radius: 99px; background: var(--card2); border: 1px solid var(--bd); color: var(--muted); }
  .grid { display: grid; grid-template-columns: 1.1fr 0.9fr; gap: 16px; }
  @media (max-width: 780px) { .grid { grid-template-columns: 1fr; } }
  .card { background: var(--card); border: 1px solid var(--bd); border-radius: 12px; padding: 14px 16px; margin-bottom: 14px; }
  .card h2 { margin: 0 0 10px; font-size: 0.98rem; color: var(--gold); display: flex; justify-content: space-between; align-items: center; }
  .drop { border: 2px dashed #444d60; border-radius: 10px; padding: 22px 14px; text-align: center; cursor: pointer; transition: 0.15s; background: #151820; }
  .drop:hover, .drop.over { border-color: var(--gold); background: #1d1a14; }
  .drop input { display: none; }
  .book-meta { display: flex; gap: 12px; align-items: center; margin-top: 12px; }
  .cov { width: 58px; height: 80px; border-radius: 6px; background: var(--card2); border: 1px solid var(--bd); display: flex; align-items: center; justify-content: center; overflow: hidden; flex-shrink: 0; font-size: 1.6rem; }
  .cov img { width: 100%; height: 100%; object-fit: cover; }
  .ch-list { max-height: 290px; overflow-y: auto; border: 1px solid var(--bd); border-radius: 8px; background: #14171e; padding: 4px 6px; margin-top: 8px; }
  .ch-row { display: flex; align-items: center; gap: 8px; padding: 6px 6px; border-bottom: 1px solid #222631; font-size: 0.86rem; }
  .ch-row:last-child { border-bottom: none; }
  .ch-row label { flex: 1; cursor: pointer; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .ch-chars { color: var(--muted); font-size: 0.76rem; font-variant-numeric: tabular-nums; }
  .field { margin-bottom: 11px; }
  .field label { display: flex; justify-content: space-between; font-size: 0.83rem; color: var(--muted); margin-bottom: 4px; }
  select, input[type="text"], textarea { width: 100%; background: var(--card2); color: var(--fg); border: 1px solid var(--bd); border-radius: 8px; padding: 8px 10px; font-size: 0.88rem; font-family: inherit; }
  input[type="range"] { width: 100%; accent-color: var(--gold); }
  .row { display: flex; gap: 8px; flex-wrap: wrap; align-items: center; }
  button { background: var(--card2); color: var(--fg); border: 1px solid var(--bd); border-radius: 8px; padding: 9px 14px; font-size: 0.88rem; font-weight: 600; cursor: pointer; }
  button:hover:not(:disabled) { border-color: var(--gold); }
  button:disabled { opacity: 0.5; cursor: not-allowed; }
  button.primary { background: linear-gradient(135deg, var(--gold2), #a8762a); border-color: var(--gold); color: #161109; }
  button.danger { background: #5a1c1c; border-color: #b91c1c; color: #fecaca; }
  .prog-track { height: 10px; background: #262b36; border-radius: 99px; overflow: hidden; margin: 8px 0; }
  .prog-fill { height: 100%; width: 0%; background: linear-gradient(90deg, var(--gold2), var(--gold)); transition: width 0.3s; }
  .status { font-size: 0.84rem; color: var(--muted); min-height: 1.2em; }
  .status.ok { color: var(--ok); }
  .status.err { color: var(--err); }
  audio { width: 100%; margin-top: 8px; height: 36px; }
  .small-btn { padding: 4px 8px; font-size: 0.76rem; }
</style>
</head>
<body>
<div class="wrap">
  <header>
    <h1>📖 Конвертер книг в MP3 (Silero + RUAccent / Edge)</h1>
    <span class="pill" id="hwBadge">Проверка устройства…</span>
  </header>

  <div class="grid">
    <!-- ЛЕВАЯ КОЛОНКА: КНИГА И ГЛАВЫ -->
    <div>
      <div class="card">
        <h2><span>1. Книга (.fb2, .fb2.zip, .txt, .epub)</span></h2>
        <div class="drop" id="dropZone" onclick="document.getElementById('fileIn').click()">
          <input type="file" id="fileIn" accept=".fb2,.zip,.txt,.epub">
          <div style="font-size:1.4rem; margin-bottom:4px;">📂</div>
          <div><b>Нажмите или перетащите файл книги сюда</b></div>
          <div style="font-size:0.8rem; color:var(--muted); margin-top:4px;">Поддерживаются FB2, FB2.ZIP, TXT (UTF-8 / Windows-1251), EPUB</div>
        </div>

        <div id="bookInfo" style="display:none;">
          <div class="book-meta">
            <div class="cov" id="bookCov">📖</div>
            <div style="min-width:0; flex:1;">
              <div id="bookTitle" style="font-weight:700; font-size:1rem;"></div>
              <div id="bookAuthor" style="color:var(--muted); font-size:0.84rem; margin-top:2px;"></div>
              <div id="bookStats" style="color:var(--gold); font-size:0.8rem; margin-top:4px;"></div>
            </div>
          </div>

          <div style="display:flex; justify-content:space-between; align-items:center; margin-top:12px;">
            <span style="font-size:0.82rem; color:var(--muted);">Главы для озвучки:</span>
            <div class="row">
              <button class="small-btn" onclick="toggleAllCh(true)">Выбрать все</button>
              <button class="small-btn" onclick="toggleAllCh(false)">Снять все</button>
            </div>
          </div>
          <div class="ch-list" id="chList"></div>
        </div>
      </div>
    </div>

    <!-- ПРАВАЯ КОЛОНКА: ГОЛОС, ПРОБА, КОНВЕРТАЦИЯ -->
    <div>
      <div class="card">
        <h2><span>2. Движок, голос и параметры</span></h2>

        <div class="field">
          <label><span>Движок озвучки</span></label>
          <select id="engineSel" onchange="onEngineChange()">
            <option value="silero" selected>Silero TTS v5.6 + RUAccent (100% офлайн)</option>
            <option value="edge">Microsoft Edge TTS (онлайн, живой диктор)</option>
          </select>
        </div>

        <div class="field">
          <label><span id="voiceLbl">Голос диктора</span></label>
          <select id="voiceSel"></select>
        </div>

        <div id="sileroOpts" class="field" style="display:flex; align-items:center; gap:8px; margin-top:-4px;">
          <input type="checkbox" id="ruaccentChk" checked style="width:auto; accent-color:var(--gold);">
          <label for="ruaccentChk" style="margin:0; cursor:pointer; color:var(--fg); font-size:0.84rem;">Умные ударения RUAccent (офлайн, омографы и «ё»)</label>
        </div>

        <div id="edgeOpts" class="field" style="display:none;">
          <label><span>Прокси для Edge TTS (необязательно, если нужен обход блокировки)</span></label>
          <input type="text" id="proxyIn" placeholder="Например: http://127.0.0.1:10808 (или оставьте пустым)">
        </div>

        <div class="field">
          <label><span>Скорость чтения</span><span id="speedVal" style="color:var(--fg); font-weight:600;">1.00×</span></label>
          <input type="range" id="speedRange" min="0.75" max="1.35" step="0.05" value="1.00"
                 oninput="document.getElementById('speedVal').textContent = Number(this.value).toFixed(2) + '×'">
        </div>

        <div class="row" style="margin-bottom:11px;">
          <div style="flex:1; min-width:120px;">
            <label style="display:block; font-size:0.83rem; color:var(--muted); margin-bottom:4px;">Битрейт MP3</label>
            <select id="bitrateSel">
              <option value="64">64 kbps (компактно)</option>
              <option value="96" selected>96 kbps (оптимально)</option>
              <option value="128">128 kbps (макс. качество)</option>
            </select>
          </div>
          <div id="devBox" style="flex:1; min-width:120px;">
            <label style="display:block; font-size:0.83rem; color:var(--muted); margin-bottom:4px;">Устройство расчёта</label>
            <select id="devSel">
              <option value="auto" selected>Авто (GPU / CPU)</option>
              <option value="cuda">NVIDIA GPU (CUDA)</option>
              <option value="cpu">Процессор (CPU)</option>
            </select>
          </div>
        </div>

        <div class="field">
          <label><span>Текст для прослушивания образца</span></label>
          <textarea id="sampleText" rows="2">На старый замок повесили новый дверной замок. Это стоит дорого, он стоит у двери и проверяет голос для Wi-Fi радио.</textarea>
        </div>

        <div class="row">
          <button id="btnSample" onclick="playSample()">▶ Послушать образец</button>
          <span id="sampleStatus" class="status"></span>
        </div>
        <audio id="sampleAudio" controls style="display:none;"></audio>
      </div>

      <div class="card">
        <h2><span>3. Выгрузка MP3 (для SD / USB)</span></h2>
        <div class="field">
          <label><span>Папка сохранения</span></label>
          <input type="text" id="outDirIn" value="">
        </div>

        <div class="row">
          <button id="btnStart" class="primary" style="flex:1;" onclick="startConvert()">🎙 Конвертировать в MP3</button>
          <button id="btnStop" class="danger" style="display:none;" onclick="stopConvert()">⏹ Стоп</button>
          <button id="btnOpen" style="display:none;" onclick="openOutFolder()">📂 Открыть папку</button>
        </div>

        <div class="prog-track"><div class="prog-fill" id="progFill"></div></div>
        <div id="jobStatus" class="status">Загрузите книгу слева, проверьте голос и нажмите «Конвертировать в MP3»</div>
      </div>
    </div>
  </div>
</div>

<script>
let bookChapters = [];
let pollTimer = null;
let voicesByEngine = { silero: [], edge: [] };

function onEngineChange() {
  const eng = document.getElementById('engineSel').value;
  const list = voicesByEngine[eng] || [];
  const sel = document.getElementById('voiceSel');
  sel.innerHTML = list.map(v => `<option value="${v.id}">${v.name}</option>`).join('');
  document.getElementById('sileroOpts').style.display = (eng === 'silero') ? 'flex' : 'none';
  document.getElementById('devBox').style.display = (eng === 'silero') ? 'block' : 'none';
  document.getElementById('edgeOpts').style.display = (eng === 'edge') ? 'block' : 'none';
  document.getElementById('voiceLbl').textContent = (eng === 'edge') ? 'Голос диктора (Edge TTS, онлайн)' : 'Голос диктора (Silero v5.6, офлайн)';
}

async function init() {
  const r = await fetch('/api/info');
  const d = await r.json();
  document.getElementById('hwBadge').textContent = d.cuda ? ('GPU: ' + d.gpuName + ' (CUDA)') : ('CPU (' + d.cpus + ' потоков)');
  document.getElementById('outDirIn').value = d.defaultOutDir;
  voicesByEngine.silero = d.sileroVoices || [];
  voicesByEngine.edge = d.edgeVoices || [];
  const accChk = document.getElementById('ruaccentChk');
  accChk.checked = !!d.ruaccentReady;
  accChk.disabled = !d.ruaccentInstalled;
  onEngineChange();
}

const dropZone = document.getElementById('dropZone');
dropZone.addEventListener('dragover', e => { e.preventDefault(); dropZone.classList.add('over'); });
dropZone.addEventListener('dragleave', () => dropZone.classList.remove('over'));
dropZone.addEventListener('drop', e => {
  e.preventDefault(); dropZone.classList.remove('over');
  if (e.dataTransfer.files && e.dataTransfer.files[0]) uploadBook(e.dataTransfer.files[0]);
});
document.getElementById('fileIn').addEventListener('change', e => {
  if (e.target.files && e.target.files[0]) uploadBook(e.target.files[0]);
});

async function uploadBook(file) {
  document.getElementById('jobStatus').textContent = 'Разбор файла «' + file.name + '»…';
  const buf = await file.arrayBuffer();
  const r = await fetch('/api/load?name=' + encodeURIComponent(file.name), {
    method: 'POST',
    headers: { 'Content-Type': 'application/octet-stream' },
    body: buf
  });
  const d = await r.json();
  if (!d.ok) {
    document.getElementById('jobStatus').className = 'status err';
    document.getElementById('jobStatus').textContent = 'Ошибка: ' + d.error;
    return;
  }
  bookChapters = d.chapters || [];
  document.getElementById('bookInfo').style.display = 'block';
  document.getElementById('bookTitle').textContent = d.title;
  document.getElementById('bookAuthor').textContent = d.author || 'Автор не указан';
  const totalChars = bookChapters.reduce((a, c) => a + c.chars, 0);
  const estMin = Math.max(1, Math.round(totalChars / 900));
  document.getElementById('bookStats').textContent = `Глав: ${bookChapters.length} · ~${Math.round(totalChars / 1000)} тыс. знаков (~${estMin} мин аудио)`;
  document.getElementById('bookCov').innerHTML = d.hasCover ? `<img src="/api/cover?t=${Date.now()}">` : '📖';

  if (d.samplePreview) {
    document.getElementById('sampleText').value = d.samplePreview;
  }

  document.getElementById('chList').innerHTML = bookChapters.map((ch, i) => `
    <div class="ch-row">
      <input type="checkbox" id="chk_${i}" checked>
      <label for="chk_${i}">${i + 1}. ${ch.title.replace(/[<>&]/g, s => ({'<':'&lt;','>':'&gt;','&':'&amp;'}[s]))}</label>
      <span class="ch-chars">${Math.max(1, Math.round(ch.chars / 1000))}k</span>
    </div>`).join('');

  document.getElementById('jobStatus').className = 'status ok';
  document.getElementById('jobStatus').textContent = 'Книга загружена! Можете послушать образец или запустить конвертацию.';
}

function toggleAllCh(val) {
  bookChapters.forEach((_, i) => {
    const el = document.getElementById('chk_' + i);
    if (el) el.checked = val;
  });
}

async function playSample() {
  const btn = document.getElementById('btnSample');
  const st = document.getElementById('sampleStatus');
  const aud = document.getElementById('sampleAudio');
  btn.disabled = true;
  st.className = 'status';
  st.textContent = 'Генерирую образец (при первом запуске загружается модель)…';
  try {
    const r = await fetch('/api/sample', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({
        engine: document.getElementById('engineSel').value,
        text: document.getElementById('sampleText').value,
        speaker: document.getElementById('voiceSel').value,
        speed: Number(document.getElementById('speedRange').value),
        device: document.getElementById('devSel').value,
        useRuaccent: document.getElementById('ruaccentChk').checked,
        proxy: document.getElementById('proxyIn').value.trim()
      })
    });
    if (!r.ok) {
      const err = await r.text();
      st.className = 'status err';
      st.textContent = 'Ошибка: ' + err;
      btn.disabled = false;
      return;
    }
    const blob = await r.blob();
    const url = URL.createObjectURL(blob);
    aud.src = url;
    aud.style.display = 'block';
    aud.play();
    st.className = 'status ok';
    st.textContent = 'Готово!';
  } catch (e) {
    st.className = 'status err';
    st.textContent = 'Ошибка связи: ' + e;
  }
  btn.disabled = false;
}

async function startConvert() {
  const indices = [];
  bookChapters.forEach((_, i) => {
    const el = document.getElementById('chk_' + i);
    if (el && el.checked) indices.push(i);
  });
  if (!indices.length) {
    document.getElementById('jobStatus').className = 'status err';
    document.getElementById('jobStatus').textContent = 'Сначала загрузите книгу и выберите хотя бы одну главу.';
    return;
  }
  const r = await fetch('/api/start', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({
      indices,
      engine: document.getElementById('engineSel').value,
      speaker: document.getElementById('voiceSel').value,
      speed: Number(document.getElementById('speedRange').value),
      bitrate: Number(document.getElementById('bitrateSel').value),
      device: document.getElementById('devSel').value,
      useRuaccent: document.getElementById('ruaccentChk').checked,
      proxy: document.getElementById('proxyIn').value.trim(),
      outDir: document.getElementById('outDirIn').value.trim()
    })
  });
  const d = await r.json();
  if (!d.ok) {
    document.getElementById('jobStatus').className = 'status err';
    document.getElementById('jobStatus').textContent = d.error;
    return;
  }
  pollStatus();
}

async function stopConvert() {
  await fetch('/api/stop', { method: 'POST' });
}

async function openOutFolder() {
  await fetch('/api/open_dir', { method: 'POST' });
}

async function pollStatus() {
  if (pollTimer) clearTimeout(pollTimer);
  const r = await fetch('/api/status');
  const d = await r.json();
  document.getElementById('progFill').style.width = d.percent + '%';
  const st = document.getElementById('jobStatus');
  st.className = 'status' + (d.error ? ' err' : (d.done ? ' ok' : ''));
  let txt = d.status;
  if (d.running && d.chunk_total > 0) {
    txt += ` · фрагмент ${d.chunk_idx}/${d.chunk_total} (${d.percent}%, ${d.elapsed_sec} с)`;
  }
  st.textContent = txt;
  document.getElementById('btnStart').disabled = d.running;
  document.getElementById('btnStop').style.display = d.running ? 'inline-block' : 'none';
  document.getElementById('btnOpen').style.display = d.out_dir ? 'inline-block' : 'none';
  if (d.running) pollTimer = setTimeout(pollStatus, 600);
}

init();
</script>
</body>
</html>
"""


class Handler(BaseHTTPRequestHandler):
    def log_message(self, fmt, *args):
        pass

    def _send_json(self, obj, code=200):
        raw = json.dumps(obj, ensure_ascii=False).encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(raw)))
        self.end_headers()
        self.wfile.write(raw)

    def do_GET(self):
        parsed = urlparse(self.path)
        if parsed.path == "/":
            raw = INDEX_HTML.encode("utf-8")
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(raw)))
            self.end_headers()
            self.wfile.write(raw)
        elif parsed.path == "/api/info":
            import torch
            cuda_ok = torch.cuda.is_available()
            gpu_name = torch.cuda.get_device_name(0) if cuda_ok else ""
            ruacc_ok = check_pkg_installed("ruaccent")
            self._send_json({
                "cuda": cuda_ok,
                "gpuName": gpu_name,
                "cpus": os.cpu_count() or 4,
                "sileroVoices": SILERO_VOICES,
                "edgeVoices": EDGE_VOICES,
                "ruaccentInstalled": ruacc_ok,
                "ruaccentReady": ruacc_ok,
                "edgeInstalled": check_pkg_installed("edge_tts"),
                "defaultOutDir": str(DEFAULT_OUT_DIR),
                "modelReady": MODEL_FILE.exists(),
            })
        elif parsed.path == "/api/cover":
            with state_lock:
                cov = current_book["cover_bytes"]
                mime = current_book["cover_mime"]
            if not cov:
                self.send_response(404)
                self.end_headers()
                return
            self.send_response(200)
            self.send_header("Content-Type", mime)
            self.send_header("Content-Length", str(len(cov)))
            self.end_headers()
            self.wfile.write(cov)
        elif parsed.path == "/api/status":
            with state_lock:
                st = dict(job_state)
                if st.get("running") and st.get("started_at"):
                    st["elapsed_sec"] = int(time.time() - st["started_at"])
                self._send_json(st)
        else:
            self.send_response(404)
            self.end_headers()

    def do_POST(self):
        parsed = urlparse(self.path)
        length = int(self.headers.get("Content-Length", "0"))
        body = self.rfile.read(length) if length > 0 else b""

        if parsed.path == "/api/load":
            qs = parse_qs(parsed.query)
            fname = qs.get("name", ["book.txt"])[0]
            try:
                info = parse_book_file(fname, body)
                preview = ""
                if info["chapters"]:
                    chunks = split_into_tts_chunks(info["chapters"][0]["text"], 260)
                    if chunks:
                        preview = chunks[0][:260]
                with state_lock:
                    current_book.update({
                        "loaded": True,
                        "filename": fname,
                        "title": info["title"],
                        "author": info["author"],
                        "cover_bytes": info["cover_bytes"],
                        "cover_mime": info["cover_mime"],
                        "chapters": info["chapters"],
                    })
                self._send_json({
                    "ok": True,
                    "title": info["title"],
                    "author": info["author"],
                    "hasCover": info["cover_bytes"] is not None,
                    "samplePreview": preview,
                    "chapters": [{"title": c["title"], "chars": c["chars"]} for c in info["chapters"]],
                })
            except Exception as e:
                self._send_json({"ok": False, "error": str(e)}, 400)

        elif parsed.path == "/api/sample":
            try:
                req = json.loads(body.decode("utf-8"))
                engine = req.get("engine", "silero")
                txt = req.get("text", "").strip()
                speaker = req.get("speaker", "kseniya")
                speed = float(req.get("speed", 1.0))
                dev_pref = req.get("device", "auto")
                use_ruacc = bool(req.get("useRuaccent", True))
                proxy = req.get("proxy", "")
                chunks = split_into_tts_chunks(txt, 600 if engine == "edge" else 500)
                if not chunks:
                    raise ValueError("Введите русский текст для образца")
                if engine == "edge":
                    mp3_data = synth_edge_mp3_bytes(chunks[0], speaker, speed, proxy)
                    self.send_response(200)
                    self.send_header("Content-Type", "audio/mpeg")
                    self.send_header("Content-Length", str(len(mp3_data)))
                    self.end_headers()
                    self.wfile.write(mp3_data)
                else:
                    model, _ = ensure_model_loaded(dev_pref)
                    pcm = synth_chunk_pcm16(model, chunks[0], speaker, speed, 48000, use_ruaccent=use_ruacc)
                    wav_data = pcm16_to_wav_bytes(pcm, 48000)
                    self.send_response(200)
                    self.send_header("Content-Type", "audio/wav")
                    self.send_header("Content-Length", str(len(wav_data)))
                    self.end_headers()
                    self.wfile.write(wav_data)
            except Exception as e:
                msg = str(e).encode("utf-8")
                self.send_response(500)
                self.send_header("Content-Type", "text/plain; charset=utf-8")
                self.send_header("Content-Length", str(len(msg)))
                self.end_headers()
                self.wfile.write(msg)

        elif parsed.path == "/api/start":
            req = json.loads(body.decode("utf-8"))
            with state_lock:
                if job_state["running"]:
                    self._send_json({"ok": False, "error": "Конвертация уже идёт"}, 409)
                    return
                job_state.update({
                    "running": True, "cancel": False, "done": False, "error": "",
                    "status": "Запуск…", "chapter_idx": 0, "chapter_total": 0,
                    "chapter_name": "", "chunk_idx": 0, "chunk_total": 0,
                    "percent": 0, "elapsed_sec": 0, "started_at": time.time(),
                })
            t = threading.Thread(
                target=run_conversion_job,
                args=(
                    req.get("indices", []),
                    req.get("engine", "silero"),
                    req.get("speaker", "kseniya"),
                    float(req.get("speed", 1.0)),
                    int(req.get("bitrate", 96)),
                    req.get("device", "auto"),
                    bool(req.get("useRuaccent", True)),
                    req.get("proxy", ""),
                    req.get("outDir", ""),
                ),
                daemon=True,
            )
            t.start()
            self._send_json({"ok": True})

        elif parsed.path == "/api/stop":
            with state_lock:
                job_state["cancel"] = True
            self._send_json({"ok": True})

        elif parsed.path == "/api/open_dir":
            with state_lock:
                od = job_state.get("out_dir", "")
            if od and os.path.isdir(od) and os.name == "nt":
                os.startfile(od)
            self._send_json({"ok": True})

        else:
            self.send_response(404)
            self.end_headers()


def main():
    DEFAULT_OUT_DIR.mkdir(parents=True, exist_ok=True)
    server = ThreadingHTTPServer((HOST, PORT), Handler)
    url = f"http://{HOST}:{PORT}"
    print("=" * 60)
    print(f" Конвертер книг в MP3 (Silero TTS v5.6 + RUAccent / Edge)")
    print(f" Откройте в браузере: {url}")
    print(" Для выхода закройте это окно или нажмите Ctrl+C")
    print("=" * 60)
    threading.Timer(0.7, lambda: webbrowser.open(url)).start()
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nЗавершение работы...")


if __name__ == "__main__":
    main()
