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
    # Автопатч хука сырого аудиопотока для записи эфира на microSD без перекодирования
    # (покрывает processWebStream, processWebFile и processWebStreamHLS)
    if '/*raw_rec_hook_v2*/' not in apatched:
        # Убираем старую v1-декларацию если была
        apatched = apatched.replace(
            '\nextern __attribute__((weak)) void audio_raw_stream_chunk(const uint8_t* data, size_t len); /*raw_rec_hook*/',
            '',
        )
        apatched = apatched.replace(
            '#include "Audio.h"',
            '#include "Audio.h"\nextern "C" __attribute__((weak)) void audio_raw_stream_chunk(const uint8_t* data, size_t len); /*raw_rec_hook_v2*/',
            1,
        )
        # 1) processWebStream
        old_fill = '        int32_t bytesAddedToBuffer = audioFileRead(InBuff.getWritePtr(), min(m_pwst.writeSpace, (uint32_t)UINT16_MAX));\n\n        if (bytesAddedToBuffer > 0) {'
        new_fill = '        uint8_t* _recPtr = InBuff.getWritePtr();\n        int32_t bytesAddedToBuffer = audioFileRead(_recPtr, min(m_pwst.writeSpace, (uint32_t)UINT16_MAX));\n\n        if (bytesAddedToBuffer > 0) {\n            if (audio_raw_stream_chunk) audio_raw_stream_chunk(_recPtr, (size_t)bytesAddedToBuffer);'
        apatched = apatched.replace(old_fill, new_fill)
        apatched = apatched.replace(old_fill.replace('\n', '\r\n'), new_fill.replace('\n', '\r\n'))
        # 2) processWebFile
        old_wf = '    m_pwf.bytesAddedToBuffer = audioFileRead(InBuff.getWritePtr(), min(m_pwf.availableBytes, (uint32_t)UINT16_MAX));\n    if (m_pwf.bytesAddedToBuffer > 0) { InBuff.bytesWritten(m_pwf.bytesAddedToBuffer); }'
        new_wf = '    uint8_t* _recWfPtr = InBuff.getWritePtr();\n    m_pwf.bytesAddedToBuffer = audioFileRead(_recWfPtr, min(m_pwf.availableBytes, (uint32_t)UINT16_MAX));\n    if (m_pwf.bytesAddedToBuffer > 0) { if (audio_raw_stream_chunk) audio_raw_stream_chunk(_recWfPtr, (size_t)m_pwf.bytesAddedToBuffer); InBuff.bytesWritten(m_pwf.bytesAddedToBuffer); }'
        apatched = apatched.replace(old_wf, new_wf)
        apatched = apatched.replace(old_wf.replace('\n', '\r\n'), new_wf.replace('\n', '\r\n'))
        # 3) processWebStreamHLS
        old_hls = '        if (InBuff.writeSpace() >= m_pwsHLS.availableBytes) {\n            //    if(availableBytes > 1024) availableBytes = 1024; // 1K throttle\n            bytesWasWritten = audioFileRead(InBuff.getWritePtr(), m_pwsHLS.availableBytes);\n        } else {\n            bytesWasWritten = audioFileRead(InBuff.getWritePtr(), InBuff.writeSpace());\n        }\n        InBuff.bytesWritten(bytesWasWritten);'
        new_hls = '        uint8_t* _recHlsPtr = InBuff.getWritePtr();\n        if (InBuff.writeSpace() >= m_pwsHLS.availableBytes) {\n            bytesWasWritten = audioFileRead(_recHlsPtr, m_pwsHLS.availableBytes);\n        } else {\n            bytesWasWritten = audioFileRead(_recHlsPtr, InBuff.writeSpace());\n        }\n        if (bytesWasWritten > 0 && audio_raw_stream_chunk) audio_raw_stream_chunk(_recHlsPtr, bytesWasWritten);\n        InBuff.bytesWritten(bytesWasWritten);'
        apatched = apatched.replace(old_hls, new_hls)
        apatched = apatched.replace(old_hls.replace('\n', '\r\n'), new_hls.replace('\n', '\r\n'))
    # Автопатч предбуферизации интернет-радио v2 (используем реальный InBuff.getBufsize() до 1 МБ!)
    if '/*prebuf_patch_v2*/' not in apatched:
        if '/*prebuf_patch*/' not in apatched:
            apatched = apatched.replace(
                '#include "Audio.h"',
                '#include "Audio.h"\nextern "C" __attribute__((weak)) uint8_t audio_get_radio_prebuf_pct(); /*prebuf_patch*/',
                1,
            )
            old_pb = '    if (((InBuff.bufferFilled() > m_pwst.maxFrameSize) || (m_f_allDataReceived)) && !m_f_stream) { // waiting for buffer filled'
            new_pb = (
                '    /*prebuf_patch_v2*/ static uint32_t _pbWaitStart = 0;\n'
                '    if (m_f_stream) { _pbWaitStart = 0; }\n'
                '    uint32_t _pbNeed = m_pwst.maxFrameSize;\n'
                '    if (!m_f_stream && !m_f_allDataReceived && audio_get_radio_prebuf_pct) {\n'
                '        uint8_t _pbPct = audio_get_radio_prebuf_pct();\n'
                '        if (_pbPct >= 10 && _pbPct <= 85) {\n'
                '            if (_pbWaitStart == 0) _pbWaitStart = millis();\n'
                '            uint32_t _pbCap = InBuff.getBufsize();\n'
                '            uint32_t _pbGoal = (uint32_t)(((uint64_t)_pbCap * _pbPct) / 100ULL);\n'
                '            if (_pbGoal > 750000U) _pbGoal = 750000U;\n'
                '            if ((millis() - _pbWaitStart) < 6500UL && _pbGoal > _pbNeed) _pbNeed = _pbGoal;\n'
                '        } else { _pbWaitStart = 0; }\n'
                '    }\n'
                '    if (((InBuff.bufferFilled() > _pbNeed) || (m_f_allDataReceived)) && !m_f_stream) { // waiting for buffer filled'
            )
            apatched = apatched.replace(old_pb, new_pb)
            apatched = apatched.replace(old_pb.replace('\n', '\r\n'), new_pb.replace('\n', '\r\n'))
        else:
            # Апгрейд уже пропатченного Audio.cpp с v1 (writeSpace <= 64 КБ) на v2 (реальный getBufsize)
            apatched = apatched.replace('/*prebuf_patch*/ static uint32_t _pbWaitStart', '/*prebuf_patch_v2*/ static uint32_t _pbWaitStart')
            apatched = apatched.replace('uint32_t _pbCap = InBuff.bufferFilled() + InBuff.writeSpace();', 'uint32_t _pbCap = InBuff.getBufsize();')
            apatched = apatched.replace('if (_pbGoal > 200000U) _pbGoal = 200000U;', 'if (_pbGoal > 750000U) _pbGoal = 750000U;')
            apatched = apatched.replace('if ((millis() - _pbWaitStart) < 4500UL && _pbGoal > _pbNeed)', 'if ((millis() - _pbWaitStart) < 6500UL && _pbGoal > _pbNeed)')
    # Автопатч выкачки TCP-сокета очередью до 64 КБ за вызов processWebStream() + счётчик реально принятых байт
    # (для стабильного воспроизведения 1411 kbps Ogg-FLAC без голодания TCP-окна при отрисовке TFT)
    if '/*net_burst_patch*/' not in apatched:
        apatched = apatched.replace(
            '#include "Audio.h"',
            '#include "Audio.h"\nextern "C" __attribute__((weak)) void audio_on_net_rx_bytes(uint32_t n); /*net_burst_patch*/',
            1,
        )
        old_burst = (
            '    if (m_pwst.availableBytes) {\n'
            '        m_pwst.writeSpace = min(m_pwst.writeSpace, (uint32_t)InBuff.writeSpace());\n'
            '        uint8_t* _recPtr = InBuff.getWritePtr();\n'
            '        int32_t bytesAddedToBuffer = audioFileRead(_recPtr, min(m_pwst.writeSpace, (uint32_t)UINT16_MAX));\n'
            '\n'
            '        if (bytesAddedToBuffer > 0) {\n'
            '            if (audio_raw_stream_chunk) audio_raw_stream_chunk(_recPtr, (size_t)bytesAddedToBuffer);\n'
            '            m_pwst.writeSpace -= bytesAddedToBuffer;\n'
            '            if (m_metaint) m_metacount -= bytesAddedToBuffer;\n'
            '            if (m_f_chunked) m_pwst.chunkSize -= bytesAddedToBuffer;\n'
            '            InBuff.bytesWritten(bytesAddedToBuffer);\n'
            '        }\n'
            '    }'
        )
        new_burst = (
            '    /*net_burst_patch*/ if (m_pwst.availableBytes) {\n'
            '        uint32_t _burstTotal = 0;\n'
            '        for (int _bi = 0; _bi < 8 && _burstTotal < 65536U; ++_bi) {\n'
            '            uint32_t _ws = (uint32_t)InBuff.writeSpace();\n'
            '            if (_ws == 0) break;\n'
            '            if (m_metaint) {\n'
            '                if (m_metacount == 0) break;\n'
            '                if (_ws > m_metacount) _ws = m_metacount;\n'
            '            }\n'
            '            if (m_f_chunked) {\n'
            '                if (m_pwst.chunkSize == 0) break;\n'
            '                if (_ws > m_pwst.chunkSize) _ws = m_pwst.chunkSize;\n'
            '            }\n'
            '            uint32_t _req = min(_ws, (uint32_t)UINT16_MAX);\n'
            '            uint8_t* _recPtr = InBuff.getWritePtr();\n'
            '            int32_t bytesAddedToBuffer = audioFileRead(_recPtr, _req);\n'
            '            if (bytesAddedToBuffer > 0) {\n'
            '                if (audio_raw_stream_chunk) audio_raw_stream_chunk(_recPtr, (size_t)bytesAddedToBuffer);\n'
            '                if (audio_on_net_rx_bytes) audio_on_net_rx_bytes((uint32_t)bytesAddedToBuffer);\n'
            '                if (m_metaint) m_metacount -= bytesAddedToBuffer;\n'
            '                if (m_f_chunked) m_pwst.chunkSize -= bytesAddedToBuffer;\n'
            '                InBuff.bytesWritten(bytesAddedToBuffer);\n'
            '                _burstTotal += (uint32_t)bytesAddedToBuffer;\n'
            '            } else {\n'
            '                break;\n'
            '            }\n'
            '            m_pwst.availableBytes = m_client->available();\n'
            '            if (!m_pwst.availableBytes) break;\n'
            '        }\n'
            '        m_pwst.writeSpace = (uint32_t)InBuff.writeSpace();\n'
            '    }'
        )
        apatched = apatched.replace(old_burst, new_burst)
        apatched = apatched.replace(old_burst.replace('\n', '\r\n'), new_burst.replace('\n', '\r\n'))
    # Автопатч audioTask: не спим 1 мс на каждом промежуточном шаге Ogg/FLAC, когда SamplesBuff ниже половины
    if '/*audio_task_fast_patch*/' not in apatched:
        old_at = (
            'void Audio::audioTask() {\n'
            '    while (m_f_audioTaskIsRunning) {\n'
            '        vTaskDelay(1 / portTICK_PERIOD_MS); // periodically every x ms\n'
            '        if (m_f_I2S_init) performAudioTask();\n'
            '    }\n'
            '    vTaskDelete(nullptr); // Delete this task\n'
            '}'
        )
        new_at = (
            'void Audio::audioTask() {\n'
            '    /*audio_task_fast_patch*/ uint8_t _noDelayBurst = 0;\n'
            '    while (m_f_audioTaskIsRunning) {\n'
            '        bool _urgent = (m_f_I2S_init && m_decoder && m_f_stream && SamplesBuff.bufferFilled() < 8192 && InBuff.bufferFilled() >= InBuff.getMaxBlockSize());\n'
            '        if (_urgent && _noDelayBurst < 4) {\n'
            '            ++_noDelayBurst;\n'
            '        } else {\n'
            '            _noDelayBurst = 0;\n'
            '            vTaskDelay(1 / portTICK_PERIOD_MS); // periodically every x ms\n'
            '        }\n'
            '        if (m_f_I2S_init) performAudioTask();\n'
            '    }\n'
            '    vTaskDelete(nullptr); // Delete this task\n'
            '}'
        )
        apatched = apatched.replace(old_at, new_at)
        apatched = apatched.replace(old_at.replace('\n', '\r\n'), new_at.replace('\n', '\r\n'))
    if apatched != asrc:
        with open(audio_cpp, "w", encoding="utf-8") as f:
            f.write(apatched)
        print("[platformio_extra] Patched ESP32-audioI2S Audio.cpp (.m4b + safe HTTPS seek + raw_rec + prebuf v2)")
    else:
        print("[platformio_extra] ESP32-audioI2S Audio.cpp already patched")

# Увеличиваем входной PSRAM-буфер ESP32-audioI2S (Audio.h) с 655 КБ до ~1 МБ (UINT16_MAX * 16)
# для плавного воспроизведения потокового Ogg-FLAC 1411 kbps и работы на слабом интернете.
audio_h = os.path.join(
    env.subst("$PROJECT_LIBDEPS_DIR"),
    env.subst("$PIOENV"),
    "ESP32-audioI2S",
    "src",
    "Audio.h",
)
if os.path.isfile(audio_h):
    with open(audio_h, "r", encoding="utf-8", errors="replace") as f:
        hsrc = f.read()
    hpatched = hsrc.replace(
        'static constexpr size_t DEFAULT_MAIN_BUFFER_SIZE = UINT16_MAX * 10;',
        'static constexpr size_t DEFAULT_MAIN_BUFFER_SIZE = UINT16_MAX * 16;',
    )
    if hpatched != hsrc:
        with open(audio_h, "w", encoding="utf-8") as f:
            f.write(hpatched)
        print("[platformio_extra] Patched ESP32-audioI2S Audio.h (DEFAULT_MAIN_BUFFER_SIZE -> 1MB)")
    else:
        print("[platformio_extra] ESP32-audioI2S Audio.h already patched")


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
