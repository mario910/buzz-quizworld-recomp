"""Bake the original Classic Rounds cues as mono PCM for the mod mixer."""
import io
import math
from pathlib import Path
import struct
import wave

rate = 48000
tau = math.tau
bank = bytearray(b"BGT1")


def add(key, duration, sample):
    data = io.BytesIO()
    with wave.open(data, "wb") as w:
        w.setparams((1, 2, rate, 0, "NONE", ""))
        w.writeframes(b"".join(struct.pack("<h", round(32767 * sample(i/rate)))
                               for i in range(round(duration*rate))))
    bank.extend(struct.pack("<32sI", key.encode(), len(data.getvalue())))
    bank.extend(data.getvalue())


def flyby():
    wind, noise = 0, 1

    def render(t):
        nonlocal wind, noise
        noise = (noise*1664525 + 1013904223) & 0xffffffff
        wind += .12*((noise >> 16)/32768 - 1 - wind)
        return math.sin(math.pi*t/3.8)**2 * (.31*wind + .048*math.sin(tau*t*(172-14*t)))
    return render


def notes(events, volume=.09, attack=240, decay=21):
    return lambda t: sum(volume*min(1,x*attack)*math.exp(-decay*x)*math.sin(tau*hz*x)
                         for delay, hz in events if (x := t-delay) > 0)


add("takeoff", 3.8, flyby())
add("arrival", 1.2, notes([(0,784),(.15,1174.66)], .13, 180, 5))
for key, events in {
    "penalty": [(0,294),(.08,196)],
    "steal": [(0,784),(.08,392),(.18,988)],
    "pot": [(0,523),(.08,659),(.16,784),(.24,1047)],
    "tile": [(0,880),(.05,1175)],
    "solved": [(0,587),(.1,880),(.2,1175)],
}.items():
    add(key, .7, notes(events))
Path("mods/classic-rounds/effects.bin").write_bytes(bank)
