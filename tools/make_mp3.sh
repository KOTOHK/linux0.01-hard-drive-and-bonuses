#!/bin/bash
set -e
sudo DEBIAN_FRONTEND=noninteractive apt-get update -qq
sudo DEBIAN_FRONTEND=noninteractive apt-get install -y -qq lame mpg123
cd ~
python3 - <<'PY'
import math
import struct
import wave

w = wave.open('test.wav', 'wb')
w.setnchannels(1)
w.setsampwidth(2)
w.setframerate(44100)
frames = []
for i in range(44100 * 3):
    v = int(12000 * math.sin(2 * math.pi * 440 * i / 44100) +
            4000 * math.sin(2 * math.pi * 880 * i / 44100))
    frames.append(struct.pack('<h', max(-32768, min(32767, v))))
w.writeframes(b''.join(frames))
w.close()
PY
lame -b 64 -m m test.wav test.mp3
mpg123 -q -w ref.wav test.mp3
ls -l test.mp3 ref.wav
