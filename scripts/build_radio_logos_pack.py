#!/usr/bin/env python3
"""
Генератор облачного пака логотипов российских радиостанций для «Радио Wинегрет» (GitHub + jsDelivr CDN).
Читает archive_local/radio_icons_pack/станции_иконки.zip, конвертирует все логотипы в 128x128 JPEG
и формирует компактный index.json (название / домен потока -> logo_id).
"""
import csv
import io
import json
import os
import re
import zipfile
from urllib.parse import urlparse
from PIL import Image

ZIP_PATH = r"e:\Arduino\wifi_radio\archive_local\radio_icons_pack\станции_иконки.zip"
OUT_DIR = r"e:\Arduino\radio_logos"
LOGOS_DIR = os.path.join(OUT_DIR, "logos")


def norm_name(s: str) -> str:
    s = (s or "").lower().replace("ё", "е")
    s = re.sub(r"\([^)]*\)", " ", s)
    s = re.sub(r"\b\d{2,3}[.,]\d\s*(fm|фм|мгц|mhz)?\b", " ", s)
    s = re.sub(r"[^a-zа-я0-9\s]", " ", s)
    s = re.sub(r"\s+", " ", s).strip()
    return s


def extract_urls(raw_url: str):
    if not raw_url:
        return []
    out = []
    for part in raw_url.split("&"):
        part = part.strip()
        if "#" in part:
            part = part.split("#", 1)[1].strip()
        if part.startswith("http://") or part.startswith("https://"):
            out.append(part)
    return out


def convert_to_128_jpg(raw_bytes: bytes) -> bytes:
    with Image.open(io.BytesIO(raw_bytes)) as im:
        im = im.convert("RGBA")
        # Вписываем в квадрат 128x128 с сохранением пропорций на чистом тёмно-синем/белом фоне
        # (белый фон лучше смотрится для большинства прозрачных логотипов с тёмным текстом)
        im.thumbnail((128, 128), Image.Resampling.LANCZOS)
        bg = Image.new("RGB", (128, 128), (255, 255, 255))
        ox = (128 - im.width) // 2
        oy = (128 - im.height) // 2
        bg.paste(im, (ox, oy), im)
        out = io.BytesIO()
        bg.save(out, format="JPEG", quality=82, optimize=True)
        return out.getvalue()


def main():
    os.makedirs(LOGOS_DIR, exist_ok=True)
    available_ids = set()
    total_bytes = 0
    failed = 0

    with zipfile.ZipFile(ZIP_PATH, "r") as z:
        csv_entry = None
        for info in z.infolist():
            low = info.filename.lower()
            if low.endswith(".csv"):
                csv_entry = info.filename
            elif low.endswith((".png", ".jpg", ".jpeg", ".webp")):
                base = os.path.splitext(os.path.basename(info.filename))[0].strip()
                if not base:
                    continue
                try:
                    jpg = convert_to_128_jpg(z.read(info.filename))
                    out_path = os.path.join(LOGOS_DIR, f"{base}.jpg")
                    with open(out_path, "wb") as f:
                        f.write(jpg)
                    available_ids.add(base)
                    total_bytes += len(jpg)
                except Exception:
                    failed += 1

        name_map = {}
        host_map = {}
        if csv_entry:
            text = z.read(csv_entry).decode("utf-8", errors="replace")
            reader = csv.DictReader(io.StringIO(text))
            for row in reader:
                lid = (row.get("logo_id") or "").strip()
                if lid not in available_ids:
                    continue
                title = (row.get("title") or "").strip()
                nn = norm_name(title)
                if nn and nn not in name_map:
                    name_map[nn] = lid
                # Также сохраняем короткое имя без «радио » в начале
                if nn.startswith("радио ") and len(nn) > 8:
                    short_n = nn[6:].strip()
                    if short_n and short_n not in name_map:
                        name_map[short_n] = lid
                for u in extract_urls(row.get("url") or ""):
                    try:
                        pu = urlparse(u)
                        host = (pu.hostname or "").lower()
                        path_key = (pu.path or "").strip("/").split("/")[0].lower()
                        # Не индексируем общие хостинги только по домену (там десятки разных станций)
                        generic = any(g in host for g in (
                            "hostingradio.ru", "myradio24.com", "101.ru", "cdnvideo.ru",
                            "streamr.ru", "radioheart.ru", "11one.ru", "laut.fm", "radiopotok.ru"
                        ))
                        if host and not generic and host not in host_map:
                            host_map[host] = lid
                        elif host and generic and path_key and len(path_key) >= 3:
                            k = f"{host}/{path_key}"
                            if k not in host_map:
                                host_map[k] = lid
                    except Exception:
                        pass

    idx_path = os.path.join(OUT_DIR, "index.json")
    idx_data = {"n": name_map, "h": host_map}
    with open(idx_path, "w", encoding="utf-8") as f:
        json.dump(idx_data, f, ensure_ascii=False, separators=(",", ":"))

    readme_path = os.path.join(OUT_DIR, "README.md")
    with open(readme_path, "w", encoding="utf-8") as f:
        f.write(
            "# radio_logos — Облачная база логотипов для «Радио Wинегрет»\n\n"
            f"- Логотипов `128×128 JPEG`: **{len(available_ids)}**\n"
            f"- Записей в `index.json`: **{len(name_map)}** названий, **{len(host_map)}** хостов\n"
            f"- Общий размер: **{total_bytes / (1024*1024):.2f} МБ**\n\n"
            "Используется автоматически веб-интерфейсом «Радио Wинегрет» через jsDelivr CDN.\n"
        )

    print(
        f"DONE! Logos: {len(available_ids)} (failed: {failed}), "
        f"total JPG size: {total_bytes / (1024*1024):.2f} MB, "
        f"index.json: {os.path.getsize(idx_path) / 1024:.1f} KB "
        f"({len(name_map)} names, {len(host_map)} hosts)"
    )


if __name__ == "__main__":
    main()
