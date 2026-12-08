# VIBEMACHINE WAVE EDITION for the M-VAVE FM-1

A synth groovebox firmware for the M-VAVE FM-1, sister of VIBEMACHINE BEAT EDITION. *Vibecoded by Naik.*

![card](docs/card.png)

## Sister firmwares, made to play live

VIBEMACHINE comes in two editions, **BEAT** and **WAVE**, made as a pair for creating music and playing it live. On both you build patterns fast, play them, and throw effects on them at the same time: the white keys switch patterns while the black keys play the FX.

Each edition does one thing well, so it sounds better and can do more than one firmware trying to do everything: this one specializes in **synths**, the [BEAT EDITION](https://github.com/nykshox-dot/vibemachine-beat-edition) in the drums. Two FM-1s link easily over MIDI (USB, DIN or Bluetooth): one sends the clock and the other follows, start and stop included.

## What it does

- **3 synth tracks at once: BASS, LEAD and KEYS.** Choose any of **40 sounds** for each track: wobble and reese basses, supersaws, plucks, chip leads and bells, pads, lasers, computer bleeps...
- **Deep synthesis editing**: oscillators, sub, noise, filter with key tracking and velocity, amp and mod envelopes with sustain, a pitch envelope, and an LFO with fade, retrigger and routing. Envelope and LFO pages draw their shapes.
- **Notes sequencer**: up to 64 steps per track, play with the FM-1 keys in a scale (with scale-guide LEDs), step record, hold a step to edit it.
- **6 banks x 16 patterns** saved in flash, **song mode**, pattern queueing.
- **12 sound sets / styles** and a generator for bass, lead and chords, arpeggios or bleeps, following root and scale, plus mutate.
- **11 FX on the black keys**, the same rack as the BEAT EDITION: 29 types to choose from, 4 parameters each, wet and latch.
- **MIDI over USB, DIN and Bluetooth**: clock master or follower, Start/Stop, notes in and out on 3 channels, clock thru that never echoes back to its source.
- **Bluetooth name VM-W1**, CONNECT page driven by the knobs. Links to another FM-1 (for example a BEAT EDITION) for synced playing.
- **13 color skins**, including PINK. Animated glitch boot screen.

Full manual (Spanish): [WAVE_EDITION.md](WAVE_EDITION.md)

## Build

Windows: `COMPILAR.bat` builds `VIBEMACHINE-WAVE.fwsc`; `CREAR_INSTALADOR.bat` builds a web installer. Firmware identity: `FM-1_8962452`.

## Notes

- Built on M-VAVE's official **FM1 Open** (V14) SDK, GPL-3.0 (see `LICENSE.md`, `THIRD_PARTY.md`, original readme in `README_FM1_OPEN.md`). The sound engine binary of the SDK is closed source, as in FM1 Open.
- To fit the FM-1, the stock factory projects, sample bank, DX7 libraries and project save/load of the stock synth were removed. Firmware updates work as before.
- VIBEMACHINE code: `app/screen.c` (UI) and `app/vd/` (audio, sequencer, FX, sounds, storage).
