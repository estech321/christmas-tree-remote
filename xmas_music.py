#!/usr/bin/env python3
"""Make the Christmas tree react to music playing on a Mac.

Audio is read from BlackHole; action numbers are sent over SSH to xmas_menu
on the Pi.

  python3 xmas_music.py           # effect follows how energetic the music is
  python3 xmas_music.py --beat    # colour flips on bass beats
"""
import argparse
import collections
import queue
import subprocess
import time

import numpy as np
import sounddevice as sd

# Change these to suit your setup
PI = "pi@raspberrypi.local"
PI_PROGRAM = "sudo -n /usr/local/bin/xmas_menu"
AUDIO_DEVICE = "BlackHole 2ch"

# Menu numbers in xmas_menu
OFF, ON = 1, 2
STEADY_WW, STEADY_MLT = 3, 4
CALM = [5, 7]      # Slow Fade W/M, Fade W W
MEDIUM = [8, 9]    # Fade MLT, Sparkle W W
LOUD = [6, 10]     # Fast Fade W/M, Sparkle MLT

BLOCK = 1024
SILENCE = 0.001    # loudness below this counts as silence
MIN_HOLD = 4.0     # seconds before changing effect
BEAT_GAP = 0.35    # minimum seconds between beat flashes
BEAT_SENS = 1.6    # higher = fewer beats


class Tree:
    def __init__(self):
        self.ssh = subprocess.Popen(
            ["ssh", PI, PI_PROGRAM],
            stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, text=True)

    def send(self, number):
        if self.ssh.poll() is not None:
            raise SystemExit("Lost the connection to the Pi")
        self.ssh.stdin.write(f"{number}\n")
        self.ssh.stdin.flush()

    def close(self):
        try:
            self.ssh.communicate("q\n", timeout=5)
        except (OSError, ValueError, subprocess.TimeoutExpired):
            self.ssh.kill()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--beat", action="store_true")
    args = parser.parse_args()

    blocks = queue.Queue()

    def callback(data, frames, time_info, status):
        blocks.put(data.mean(axis=1))

    rate = int(sd.query_devices(AUDIO_DEVICE, "input")["default_samplerate"])
    freqs = np.fft.rfftfreq(BLOCK, 1 / rate)
    bass_bins = (freqs >= 40) & (freqs <= 160)
    window = np.hanning(BLOCK)
    bass_history = collections.deque(maxlen=rate // BLOCK)  # about 1 second

    tree = Tree()
    short = long = 0.0
    is_on = False
    current = None
    changed = last_send = last_beat = last_sound = 0.0
    turns = flips = 0

    def send(number, now):
        nonlocal last_send
        tree.send(number)
        last_send = now

    try:
        with sd.InputStream(device=AUDIO_DEVICE, channels=2, samplerate=rate,
                            blocksize=BLOCK, callback=callback):
            print("Listening. Ctrl+C to stop.")
            while True:
                audio = blocks.get()
                now = time.monotonic()
                level = float(np.sqrt(np.mean(audio ** 2)))
                spectrum = np.abs(np.fft.rfft(audio * window))
                bass = float(spectrum[bass_bins].sum())

                usual_bass = np.mean(bass_history) if bass_history else bass
                beat = level > SILENCE and bass > BEAT_SENS * usual_bass
                bass_history.append(bass)

                if level > SILENCE:
                    last_sound = now
                    # recent loudness (~2 s) against the longer trend (~30 s)
                    short += (level - short) * BLOCK / rate / 2
                    long = long or level
                    long += (level - long) * BLOCK / rate / 30
                    short = short or level

                # let the previous transmission finish before the next
                if now - last_send < 0.3:
                    continue

                if now - last_sound > 3:
                    if is_on:
                        send(OFF, now)
                        is_on, current = False, None
                    continue

                if level <= SILENCE:
                    continue

                if not is_on:
                    send(ON, now)
                    is_on = True
                    continue

                if args.beat:
                    if beat and now - last_beat > BEAT_GAP:
                        flips += 1
                        send(STEADY_MLT if flips % 2 else STEADY_WW, now)
                        last_beat = now
                    continue

                ratio = short / long
                group = CALM if ratio < 0.85 else LOUD if ratio > 1.1 else MEDIUM
                held = now - changed
                new_mood = current not in group and held > MIN_HOLD
                stale = held > 20
                if current is None or new_mood or stale:
                    turns += 1
                    current = group[turns % len(group)]
                    send(current, now)
                    changed = now
                    print(f"energy {ratio:.2f} -> action {current}")
    except KeyboardInterrupt:
        pass
    finally:
        tree.close()


if __name__ == "__main__":
    main()
