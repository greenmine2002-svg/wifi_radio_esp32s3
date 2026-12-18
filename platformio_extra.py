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
