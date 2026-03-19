# reliable-metronome

A rock-solid terminal metronome for Linux. Uses ALSA blocking writes so the
sound card's hardware clock drives timing — no software timers, no drift.

## Build

    make

Requires: `libasound2-dev`

    sudo apt install libasound2-dev

## Usage

    ./metronome <BPM> [beats_per_bar]

    ./metronome 120        # 120 BPM, 4/4
    ./metronome 90 3       # 90 BPM, 3/4
    ./metronome 180 6      # 180 BPM, 6/4

BPM range: 40–240. Beats per bar: 1–12 (default: 4).

For maximum reliability under system load:

    sudo chrt -f 50 ./metronome 120

Ctrl+C to stop.

## How It Works

Instead of "sleep then play," the program continuously streams audio to ALSA.
Each beat is a pre-calculated buffer of click samples followed by silence.
The sound card consumes samples at exactly 44100/s via its crystal oscillator,
making timing drift physically impossible.
