import os

Import("env")

env.AppendUnique(CPPPATH=[env.subst("$PROJECT_DIR")])

platform = env.PioPlatform()
framework_dir = platform.get_package_dir("framework-arduinoespressif32")
framework_libs_dir = platform.get_package_dir("framework-arduinoespressif32-libs")
if not framework_dir or not framework_libs_dir:
    raise RuntimeError("PlatformIO could not locate the Arduino framework packages")

# Снижаем приоритет фонового TinyUSB-хоста (usbhTuh) с 17 до 5.
# Приоритет 17 вытесняет loop() и аудио-декодер, из-за чего при вставленной
# MSC-флешке появляются постоянные тормоза и не отвечает веб-интерфейс.
usbhost_cpp = os.path.join(framework_dir, "cores", "esp32", "USBHost.cpp")
if os.path.isfile(usbhost_cpp):
    with open(usbhost_cpp, "r", encoding="utf-8", errors="replace") as f:
        src = f.read()
    patched = src.replace(
        'xTaskCreateUniversal(arduino_usb_host_tuh_worker, "usbhTuh", 8192, NULL, 17, &s_tuh_worker, _core)',
        'xTaskCreateUniversal(arduino_usb_host_tuh_worker, "usbhTuh", 8192, NULL, 5, &s_tuh_worker, _core)',
    )
    if patched != src:
        with open(usbhost_cpp, "w", encoding="utf-8") as f:
            f.write(patched)
        print("[platformio_extra] Patched TinyUSB host priority 17 -> 5")
    else:
        print("[platformio_extra] TinyUSB host priority already patched or pattern not found")

# Автопатч ESP32-audioI2S (Audio.cpp) для поддержки аудиокниг .m4b (без переименования в .m4a).
audio_cpp = os.path.join(
    env.subst("$PROJECT_LIBDEPS_DIR"),
    env.subst("$PIOENV"),
    "ESP32-audioI2S",
    "src",
    "Audio.cpp",
)
if os.path.isfile(audio_cpp):
    with open(audio_cpp, "r", encoding="utf-8", errors="replace") as f:
        asrc = f.read()
    apatched = asrc
    if 'ends_with_icase(".m4b")' not in apatched:
        apatched = apatched.replace(
            'if (extension.ends_with_icase(".m4a")) m_expectedCodec = CODEC_M4A;',
            'if (extension.ends_with_icase(".m4a") || extension.ends_with_icase(".m4b")) m_expectedCodec = CODEC_M4A;',
        )
        apatched = apatched.replace(
            'else if (extension.ends_with_icase(".m4a"))',
            'else if (extension.ends_with_icase(".m4a") || extension.ends_with_icase(".m4b"))',
        )
        apatched = apatched.replace(
            'if (c_path.ends_with_icase(".m4a")) m_codec = CODEC_M4A;',
            'if (c_path.ends_with_icase(".m4a") || c_path.ends_with_icase(".m4b")) m_codec = CODEC_M4A;',
        )
    if 'specialIndexOf(data, "M4B ", 20)' not in apatched:
        apatched = apatched.replace(
            'int m4a = specialIndexOf(data, "M4A ", 20);\n        int isom = specialIndexOf(data, "isom", 20);\n        int mp42 = specialIndexOf(data, "mp42", 20);\n\n        if ((m4a != 8) && (isom != 8) && (mp42 != 8)) {',
            'int m4a = specialIndexOf(data, "M4A ", 20);\n        int m4b = specialIndexOf(data, "M4B ", 20);\n        int isom = specialIndexOf(data, "isom", 20);\n        int mp42 = specialIndexOf(data, "mp42", 20);\n\n        if ((m4a != 8) && (m4b != 8) && (isom != 8) && (mp42 != 8)) {',
        )
        apatched = apatched.replace(
            'int m4a = specialIndexOf(data, "M4A ", 20);\r\n        int isom = specialIndexOf(data, "isom", 20);\r\n        int mp42 = specialIndexOf(data, "mp42", 20);\r\n\r\n        if ((m4a != 8) && (isom != 8) && (mp42 != 8)) {',
            'int m4a = specialIndexOf(data, "M4A ", 20);\r\n        int m4b = specialIndexOf(data, "M4B ", 20);\r\n        int isom = specialIndexOf(data, "isom", 20);\r\n        int mp42 = specialIndexOf(data, "mp42", 20);\r\n\r\n        if ((m4a != 8) && (m4b != 8) && (isom != 8) && (mp42 != 8)) {',
        )
    # Автопатч безопасности перемотки HTTPS-потоков (Книга в ухе / Подкасты):
    # 1) setTimeOffset: защита от !m_f_stream, m_audioDataSize == 0 и !m_f_acceptRanges
    # 2) httpRange: не вызывать stopSong() внутри, пока newInBuffStart держит mutex_audioTaskIsDecoding (deadlock/double-give)
    # 3) newInBuffStart: проверять результат audioFileSeek и не разыменовывать пустой m_decoder
    if '/*safe_seek_patch*/' not in apatched:
        apatched = apatched.replace(
            'if (!m_f_running) return false;  // guard',
            'if (!m_f_running || !m_f_stream || m_audioDataSize == 0) return false;  // guard /*safe_seek_patch*/\n    if ((m_streamType == ST_WEBFILE) && (!m_f_acceptRanges)) return false;',
        )
        apatched = apatched.replace(
            'if (!m_client->connect(hwoe.get(), port)) {\n        AUDIO_LOG_ERROR("connection lost {}", c_host.c_get());\n        stopSong();\n        return false;\n    }',
            'if (!m_client->connect(hwoe.get(), port)) {\n        AUDIO_LOG_ERROR("connection lost {}", c_host.c_get());\n        return false; /*safe_seek_patch*/\n    }',
        )
        apatched = apatched.replace(
            'if (!m_client->connect(hwoe.get(), port)) {\r\n        AUDIO_LOG_ERROR("connection lost {}", c_host.c_get());\r\n        stopSong();\r\n        return false;\r\n    }',
            'if (!m_client->connect(hwoe.get(), port)) {\r\n        AUDIO_LOG_ERROR("connection lost {}", c_host.c_get());\r\n        return false; /*safe_seek_patch*/\r\n    }',
        )
        apatched = apatched.replace(
            '    audioFileSeek(resumeFilePos);\n    InBuff.reset();',
            '    if (audioFileSeek(resumeFilePos) <= 0) goto fail; /*safe_seek_patch*/\n    InBuff.reset();',
        )
        apatched = apatched.replace(
            '    audioFileSeek(resumeFilePos);\r\n    InBuff.reset();',
            '    if (audioFileSeek(resumeFilePos) <= 0) goto fail; /*safe_seek_patch*/\r\n    InBuff.reset();',
        )
        apatched = apatched.replace(
            '        m_decoder->clear();',
            '        if (m_decoder) m_decoder->clear();',
        )
    if apatched != asrc:
        with open(audio_cpp, "w", encoding="utf-8") as f:
            f.write(apatched)
        print("[platformio_extra] Patched ESP32-audioI2S Audio.cpp (.m4b + safe HTTPS seek)")
    else:
        print("[platformio_extra] ESP32-audioI2S Audio.cpp already patched (.m4b + safe HTTPS seek)")


include_dirs = [
    os.path.join(framework_dir, "cores", "esp32"),
    os.path.join(framework_dir, "libraries", "FS", "src"),
    os.path.join(framework_dir, "libraries", "Network", "src"),
]

variant = env.BoardConfig().get("build.variant")
if variant:
    include_dirs.append(os.path.join(framework_dir, "variants", variant))

sdk_include_dir = os.path.join(
    framework_libs_dir, env.BoardConfig().get("build.mcu"), "include"
)
if not os.path.isdir(sdk_include_dir):
    raise RuntimeError("PlatformIO could not locate the ESP32-S3 SDK headers")

soc_register_dir = os.path.join(sdk_include_dir, "soc", "esp32s3", "register")
if not os.path.isdir(soc_register_dir):
    raise RuntimeError("PlatformIO could not locate the ESP32-S3 register headers")

include_dirs.append(soc_register_dir)

env.AppendUnique(CPPPATH=include_dirs)
