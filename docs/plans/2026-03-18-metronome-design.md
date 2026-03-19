# Reliable Metronome — Design Document

**Date:** 2026-03-18
**Status:** Approved

## Problem

Existing Ubuntu metronome apps (gnome-metronome, etc.) suffer from timing jitter because they rely on OS timers (sleep/usleep) which are subject to scheduling delays. Musicians need a steady, drift-free click.

## Solution

A single-file C program that uses ALSA's blocking write API so the sound card's hardware clock drives all timing. No sleep calls, no timers, no threads.

## Requirements

- Tempo range: 40–240 BPM
- Time signatures with accented downbeat (e.g. 3/4, 4/4, 6/8)
- Terminal app with CLI args
- Short audio click via ALSA (no WAV files — synthesized in memory)
- Zero external dependencies beyond libasound2-dev

## Architecture

Single C file (`metronome.c`) with this flow:

1. Parse CLI args: BPM (required), beats-per-bar (optional, default 4)
2. Generate two click sounds in memory (high pitch downbeat, low pitch regular)
3. Open ALSA PCM device (`default`) in blocking write mode
4. Loop: write click samples at beat boundaries, silence in between
5. ALSA's buffer consumption drives timing — hardware-precise

## Audio Specification

- Sample rate: 44100 Hz
- Format: 16-bit signed integer, mono
- Click generation: sine wave burst with exponential decay envelope
  - Downbeat: ~1000 Hz, ~15ms, full amplitude
  - Regular beat: ~800 Hz, ~15ms, ~70% amplitude

## Beat Timing

```
samples_per_beat = SAMPLE_RATE * 60 / BPM
```

Each beat: write click samples first, then fill remaining frames with silence. Beat counter (0 to beats_per_bar-1) determines accent. No timers involved — ALSA `snd_pcm_writei()` blocks when the hardware buffer is full, creating precise timing.

## Real-time Scheduling

Attempt `SCHED_FIFO` via `sched_setscheduler()` on startup. Falls back gracefully if insufficient permissions. This prevents kernel preemption during audio writes.

## Terminal Output

```
Metronome: 120 BPM, 4/4
[>] . . .
Ctrl+C to stop
```

Beat indicators update in-place with `\r`. `>` marks the downbeat. Clean exit on SIGINT (properly closes ALSA device).

## Usage

```bash
# Build
gcc -O2 -o metronome metronome.c -lasound -lm

# Run
./metronome 120        # 120 BPM, 4/4 (default)
./metronome 90 3       # 90 BPM, 3/4

# With real-time priority (optional, for maximum reliability)
sudo chrt -f 50 ./metronome 120
```

## Why This Works

The key insight: instead of "sleep then play," we continuously stream a pre-calculated audio buffer to ALSA. The sound card consumes samples at exactly 44100 per second — this is a crystal oscillator on the hardware. Timing drift is physically impossible as long as we keep the buffer fed.
