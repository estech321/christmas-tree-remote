
# Christmas Tree Remote - Sync Your Tree to Music

Control 433 MHz Christmas tree lights from a Raspberry Pi, with no transmitter
module, and make them react to music playing on a Mac. Great for Christmas parties! Adding an additional disco light and turning off the ordinary white house lights will vastly improve the vibe, and having the Christmas tree itself react to the music is sure to surprise your guests!

## Tested hardware
- Christmas tree with built-in lights whose remote has [FCC ID: 2AV4T-QY-M7](https://fccid.io/2AV4T-QY-M7)

Other lights may work but haven't been tested.

## Contents

| File | Purpose |
| --- | --- |
| `xmas_menu.c` | Interactive menu of all the light modes |
| `xmas_music.py` | Runs on the Mac and picks modes to match the music |
| `christmas-tree-remote-urh` | Universal Radio Hacker analysis of the remote (incomplete) |

## Requirements

- Raspberry Pi Zero to Pi 4 (**not** Pi 5), with SSH enabled, placed right next to the tree
- A Mac with Python 3 and [Homebrew](https://brew.sh)

> **Radio warning:** This method radiates on 144.6 MHz (inside the 2 m amateur
> band) and other harmonics, as well as near 433.9 MHz. Unlicensed transmission
> on these may be illegal where you live. Avoid antenna wires or keep them very short and the power
> local, or use a filter or a proper 433 MHz transmitter module instead. Radio signals are transmitted on GPIO4 (physical pin 7).

## Raspberry Pi setup

Disable 1-Wire if it is enabled (it uses GPIO4 by default), then:

```bash
sudo apt install git build-essential
git clone https://github.com/estech321/christmas-tree-remote.git christmas-tree
cd christmas-tree
make
sudo make install
```

`make` compiles the program and `make install` copies it to
`/usr/local/bin`. To compile it by hand:

```bash
gcc -O2 -D_FILE_OFFSET_BITS=64 -o xmas_menu xmas_menu.c
```

Usage:

```bash
sudo xmas_menu    # choose a number, or q to quit
```

## Mac setup

```bash
git clone https://github.com/estech321/christmas-tree-remote.git christmas-tree
cd christmas-tree
python3 -m venv .venv
source .venv/bin/activate
pip install -r requirements.txt
```

### BlackHole and the Multi-Output Device

BlackHole is a virtual audio device that lets the script hear what the Mac plays.

1. Run `brew install blackhole-2ch`, then restart the Mac.
2. Connect any AUX or Bluetooth speakers/disco lights.
3. Open **Audio MIDI Setup** (in Applications > Utilities).
4. Click **+** at the bottom left and choose **Create Multi-Output Device**.
5. Tick **BlackHole 2ch** and any other sound outputs you want to enable.
6. Set your speakers as the primary device, and enable drift correction for
   any other devices.
7. In **System Settings > Sound > Output**, select the Multi-Output Device.

The Mac's volume keys don't work with a Multi-Output Device. Select the individual outputs and adjust their volume, then return to the Multi-Output Device.

### Setting up passwordless startup
*You can skip the following steps if you're willing to type the Pi's password yourself each time you run `xmas_music.py`*

The script logs in to the Pi without typing a password:

```bash
ssh-keygen -t ed25519    # skip if you already have a key
ssh-copy-id pi@raspberrypi.local
```

In `xmas_music.py`, set `PI` to your username and hostname.

If `sudo` on the Pi asks for a password, run
`sudo visudo -f /etc/sudoers.d/xmas` there and add this line, replacing `pi`
with your username:

```
pi ALL=(root) NOPASSWD: /usr/local/bin/xmas_menu
```

## Running with music

Play some music on the Mac, then activate the `venv` and start your chosen light show mode:

```bash
source .venv/bin/activate
python3 xmas_music.py          # effects follow the energy of the music
python3 xmas_music.py --beat   # colour flips on bass beats
```

Allow microphone access if asked. Press Ctrl+C to stop.

## Speed up the transmissions (optional)

If you find the transmissionas too delayed, you can decrease the amount of repeats that are transmitted, at the risk of the tree missing them more often. In `xmas_menu.c` on the Pi, change REPEATS from 10 to 4 (or anywhere in between, just find the speed spot) and rebuild. Each command then takes about 0.2 seconds instead of 0.5. If the tree starts missing commands, raise it again.

## How it works

### The remote

The remote uses on-off keying near 433.92 MHz, in an EV1527-style format. Each
frame is 24 bits, most significant first, followed by a sync pulse. With a time
unit T of about 397 µs:

| Symbol | Carrier on | Carrier off |
| --- | --- | --- |
| 0 | 1T | 3T |
| 1 | 3T | 1T |
| sync | 1T | 31T |

| Mode | Code |
| --- | --- |
| OFF | `0x681703` |
| ON | `0x681701` |
| Steady warm white | `0x681707` |
| Steady multicolour | `0x681708` |
| Slow fade W/M | `0x681709` |
| Fast fade W/M | `0x68170A` |
| Fade warm white | `0x68170B` |
| Fade multicolour | `0x68170C` |
| Sparkle warm white | `0x68170D` |
| Sparkle multicolour | `0x68170E` |
| Demo | `0x68170F` |

`rtl_433` shows these inverted, with the sync as a 25th bit (`97e8fe8` for ON).
To check the signal with an RTL-SDR:

```bash
rtl_433 -f 433.92M -R 0 -X 'n=xmas,m=OOK_PWM,s=400,l=1192,g=2000,r=15000,t=300,bits=25,repeats>=2,invert'
```

Or assess the raw signals:
```bash
rtl_433 -R 0 -A
```

which will return the following values:

| Function      | Code    |
| ------------- | ------- |
| OFF           | `97e8fc8` |
| ON            | `97e8fe8` |
| Steady W W    | `97e8f88` |
| Steady MLT    | `97e8f78` |
| Slow Fade W/M | `97e8f68` |
| Fast Fade W/M | `97e8f58` |
| Fade W W      | `97e8f48` |
| Fade MLT      | `97e8f38` |
| Sparkle W W   | `97e8f28` |
| Sparkle MLT   | `97e8f18` |
| Demo          | `97e8f08` |

### The transmitter

The Pi's clock generator outputs a square wave at a third of the target
frequency on GPIO4. Its third harmonic is the carrier. Switching the pin between
clock output and low keys the carrier on and off.

The frequency is set by `CARRIER_HZ` and the number of times each code is sent
by `REPEATS`. Around 4 repeats suits music; raise it if commands are missed.

### The music script

It reads audio from BlackHole and compares recent loudness with the longer-term
level to choose a calm, medium or lively mode. In `--beat` mode it watches for
jumps in bass energy. Mode numbers are written over SSH to `xmas_menu`. After
about 3 seconds of silence it turns the tree off.

## AI usage
This project was massively helped by Claude Sonnet 5.6 Medium (on the Claude Free plan). I prompted everything, but all the code and lots of this `README` (but not this section) has been AI-generated. Claude also helped me figure out the remote codes using `rtl_433`. I have tested all the code but not in the production-style, streamlined-install format that Claude has supplied for this repo (the `makefile`, installing to the Raspberry Pi's bin folder, etc). If you run into issues, please raise an issue in Github and I will look into fixing it.