import serial, time

port = "COM18"
baud = 115200
s = serial.Serial(port, baud, timeout=1)
s.setDTR(False); s.setRTS(True); time.sleep(0.1)
s.setDTR(True); time.sleep(0.05)
s.setDTR(False); s.setRTS(False); time.sleep(0.05)

start = time.time()
buf = b""
while time.time() - start < 12:
    d = s.read(8192)
    if d:
        buf += d
s.close()
print(buf.decode("utf-8", "replace"))
