import os

Import("env")

lwip_fast_dir = os.path.join(env.subst("$PROJECT_DIR"), "src", "net", "lwip_fast_tcp")
lwip_fast_a = os.path.join(lwip_fast_dir, "liblwip_fast_tcp.a")
if os.path.isfile(lwip_fast_a):
    # Подключаем liblwip_fast_tcp.a через --whole-archive в начале LINKFLAGS,
    # чтобы GNU ld безусловно взял наши tcp.c / tcp_in.c / tcp_out.c / api_msg.c / api_lib.c
    # ДО сканирования стоковой liblwip.a (неиспользуемые функции всё равно уберёт --gc-sections).
    env.Append(LINKFLAGS=[
        "-Wl,--whole-archive",
        lwip_fast_a,
        "-Wl,--no-whole-archive",
    ])
    print("[platformio_post] Force-linked liblwip_fast_tcp.a via --whole-archive (TCP_WND=32768, RECVMBOX=24)")
