# Reliable Metronome Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Build a terminal metronome in C that uses ALSA blocking writes for hardware-precise timing.

**Architecture:** Single C file streams pre-calculated audio buffers to ALSA. The sound card's crystal oscillator drives timing — no sleep calls, no timers.

**Tech Stack:** C, ALSA (libasound2), math library

---

### Task 1: Project scaffold

**Files:**
- Create: `metronome.c`
- Create: `Makefile`
- Create: `.gitignore`

**Step 1: Create .gitignore**

```
metronome
*.o
```

**Step 2: Create Makefile**

```makefile
CC = gcc
CFLAGS = -O2 -Wall -Wextra
LDFLAGS = -lasound -lm

metronome: metronome.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

clean:
	rm -f metronome

.PHONY: clean
```

**Step 3: Create minimal metronome.c**

```c
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char *argv[]) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <BPM> [beats_per_bar]\n", argv[0]);
        return 1;
    }

    int bpm = atoi(argv[1]);
    if (bpm < 40 || bpm > 240) {
        fprintf(stderr, "BPM must be between 40 and 240\n");
        return 1;
    }

    int beats_per_bar = 4;
    if (argc >= 3) {
        beats_per_bar = atoi(argv[2]);
        if (beats_per_bar < 1 || beats_per_bar > 12) {
            fprintf(stderr, "Beats per bar must be between 1 and 12\n");
            return 1;
        }
    }

    printf("Metronome: %d BPM, %d/4\n", bpm, beats_per_bar);
    return 0;
}
```

**Step 4: Build and verify**

Run: `make`
Expected: Compiles without warnings.

Run: `./metronome`
Expected: Prints usage message, exits 1.

Run: `./metronome 120`
Expected: Prints "Metronome: 120 BPM, 4/4", exits 0.

**Step 5: Initialize git and commit**

```bash
git init
git add .gitignore Makefile metronome.c docs/
git commit -m "feat: scaffold project with arg parsing and build system"
```

---

### Task 2: Click synthesis

**Files:**
- Modify: `metronome.c`

**Step 1: Add click generation constants and function**

Add these includes and constants at the top:

```c
#include <math.h>
#include <string.h>

#define SAMPLE_RATE 44100
#define CLICK_DURATION_MS 15
#define CLICK_SAMPLES (SAMPLE_RATE * CLICK_DURATION_MS / 1000)
#define DOWNBEAT_FREQ 1000.0
#define BEAT_FREQ 800.0
#define DOWNBEAT_AMP 0.9
#define BEAT_AMP 0.6
```

Add click generation function:

```c
static void generate_click(int16_t *buf, double freq, double amplitude) {
    for (int i = 0; i < CLICK_SAMPLES; i++) {
        double t = (double)i / SAMPLE_RATE;
        double envelope = exp(-t * 300.0);
        double sample = sin(2.0 * M_PI * freq * t) * envelope * amplitude;
        buf[i] = (int16_t)(sample * 32767.0);
    }
}
```

**Step 2: Call it from main to verify it compiles**

Add after arg parsing in main:

```c
int16_t downbeat_click[CLICK_SAMPLES];
int16_t beat_click[CLICK_SAMPLES];
generate_click(downbeat_click, DOWNBEAT_FREQ, DOWNBEAT_AMP);
generate_click(beat_click, BEAT_FREQ, BEAT_AMP);
printf("Generated clicks: %d samples each\n", CLICK_SAMPLES);
```

**Step 3: Build and verify**

Run: `make`
Expected: Compiles without warnings.

Run: `./metronome 120`
Expected: Prints BPM line and "Generated clicks: 661 samples each" (44100 * 15 / 1000 = 661).

**Step 4: Commit**

```bash
git add metronome.c
git commit -m "feat: add click sound synthesis with exponential decay"
```

---

### Task 3: ALSA setup and playback

**Files:**
- Modify: `metronome.c`

**Step 1: Add ALSA includes and setup function**

Add include:

```c
#include <alsa/asoundlib.h>
```

Add ALSA init function:

```c
static snd_pcm_t *alsa_init(void) {
    snd_pcm_t *pcm;
    int err;

    if ((err = snd_pcm_open(&pcm, "default", SND_PCM_STREAM_PLAYBACK, 0)) < 0) {
        fprintf(stderr, "Cannot open audio device: %s\n", snd_strerror(err));
        exit(1);
    }

    snd_pcm_hw_params_t *params;
    snd_pcm_hw_params_alloca(&params);
    snd_pcm_hw_params_any(pcm, params);
    snd_pcm_hw_params_set_access(pcm, params, SND_PCM_ACCESS_RW_INTERLEAVED);
    snd_pcm_hw_params_set_format(pcm, params, SND_PCM_FORMAT_S16_LE);
    snd_pcm_hw_params_set_channels(pcm, params, 1);

    unsigned int rate = SAMPLE_RATE;
    snd_pcm_hw_params_set_rate_near(pcm, params, &rate, 0);

    /* Small buffer for low latency, but large enough to avoid underruns */
    snd_pcm_uframes_t buffer_size = SAMPLE_RATE / 4;  /* 250ms */
    snd_pcm_hw_params_set_buffer_size_near(pcm, params, &buffer_size);

    snd_pcm_uframes_t period_size = SAMPLE_RATE / 16;  /* ~62ms */
    snd_pcm_hw_params_set_period_size_near(pcm, params, &period_size, 0);

    if ((err = snd_pcm_hw_params(pcm, params)) < 0) {
        fprintf(stderr, "Cannot set audio parameters: %s\n", snd_strerror(err));
        snd_pcm_close(pcm);
        exit(1);
    }

    return pcm;
}
```

**Step 2: Add the main beat loop**

Add a write helper:

```c
static void alsa_write(snd_pcm_t *pcm, const int16_t *buf, snd_pcm_uframes_t frames) {
    while (frames > 0) {
        snd_pcm_sframes_t written = snd_pcm_writei(pcm, buf, frames);
        if (written < 0) {
            written = snd_pcm_recover(pcm, (int)written, 0);
            if (written < 0) {
                fprintf(stderr, "ALSA write error: %s\n", snd_strerror((int)written));
                exit(1);
            }
        }
        buf += written;
        frames -= (snd_pcm_uframes_t)written;
    }
}
```

Replace the printf/return at end of main with the beat loop:

```c
snd_pcm_t *pcm = alsa_init();

int samples_per_beat = SAMPLE_RATE * 60 / bpm;
int silence_samples = samples_per_beat - CLICK_SAMPLES;
int16_t *silence = calloc((size_t)silence_samples, sizeof(int16_t));
if (!silence) {
    fprintf(stderr, "Out of memory\n");
    snd_pcm_close(pcm);
    return 1;
}

printf("Metronome: %d BPM, %d/4\nCtrl+C to stop\n", bpm, beats_per_bar);

int beat = 0;
while (1) {
    int16_t *click = (beat == 0) ? downbeat_click : beat_click;
    alsa_write(pcm, click, CLICK_SAMPLES);
    alsa_write(pcm, silence, (snd_pcm_uframes_t)silence_samples);
    beat = (beat + 1) % beats_per_bar;
}

free(silence);
snd_pcm_drain(pcm);
snd_pcm_close(pcm);
return 0;
```

**Step 3: Build and verify**

Run: `make`
Expected: Compiles without warnings.

Run: `timeout 5 ./metronome 120`
Expected: Hear a steady click at 120 BPM for 5 seconds with accented downbeat every 4 beats.

**Step 4: Commit**

```bash
git add metronome.c
git commit -m "feat: add ALSA playback with hardware-timed beat loop"
```

---

### Task 4: Signal handling and terminal display

**Files:**
- Modify: `metronome.c`

**Step 1: Add signal handling for clean exit**

Add include:

```c
#include <signal.h>
```

Add global flag and handler before main:

```c
static volatile sig_atomic_t running = 1;

static void handle_sigint(int sig) {
    (void)sig;
    running = 0;
}
```

In main, before the loop:

```c
signal(SIGINT, handle_sigint);
```

Change `while (1)` to `while (running)`.

**Step 2: Add beat display**

Replace the beat loop body with:

```c
while (running) {
    int16_t *click = (beat == 0) ? downbeat_click : beat_click;
    alsa_write(pcm, click, CLICK_SAMPLES);
    alsa_write(pcm, silence, (snd_pcm_uframes_t)silence_samples);

    /* Display beat indicator */
    printf("\r");
    for (int i = 0; i < beats_per_bar; i++) {
        if (i == beat)
            printf(i == 0 ? " [>]" : " [x]");
        else
            printf("  .  ");
    }
    fflush(stdout);

    beat = (beat + 1) % beats_per_bar;
}
```

After the loop, add cleanup:

```c
printf("\n");
free(silence);
snd_pcm_drain(pcm);
snd_pcm_close(pcm);
return 0;
```

**Step 3: Build and verify**

Run: `make`
Expected: Compiles without warnings.

Run: `timeout 5 ./metronome 120`
Expected: Hear clicks and see beat indicators updating in terminal. Clean exit after 5s.

**Step 4: Commit**

```bash
git add metronome.c
git commit -m "feat: add signal handling and terminal beat display"
```

---

### Task 5: Real-time scheduling

**Files:**
- Modify: `metronome.c`

**Step 1: Add real-time scheduling attempt**

Add include:

```c
#include <sched.h>
```

Add function:

```c
static void try_realtime(void) {
    struct sched_param param;
    param.sched_priority = 50;
    if (sched_setscheduler(0, SCHED_FIFO, &param) == 0) {
        fprintf(stderr, "Real-time scheduling enabled (SCHED_FIFO)\n");
    }
    /* Silently fall back to normal scheduling if not permitted */
}
```

Call `try_realtime()` early in main, before `alsa_init()`.

**Step 2: Build and verify**

Run: `make`
Expected: Compiles without warnings.

Run: `timeout 3 ./metronome 120`
Expected: Runs normally (no RT message unless running as root).

Run: `timeout 3 sudo chrt -f 50 ./metronome 120`
Expected: Prints "Real-time scheduling enabled" and plays clicks.

**Step 3: Commit**

```bash
git add metronome.c
git commit -m "feat: attempt real-time scheduling for maximum timing accuracy"
```

---

### Task 6: Final polish

**Files:**
- Modify: `metronome.c`

**Step 1: Add memory lock to prevent page faults**

Add include:

```c
#include <sys/mman.h>
```

In `try_realtime()`, after the scheduler call:

```c
mlockall(MCL_CURRENT | MCL_FUTURE);  /* Prevent page faults during playback */
```

**Step 2: Validate the complete program**

Run: `make clean && make`
Expected: Clean build, no warnings.

Run: `timeout 10 ./metronome 60`
Expected: Slow, steady click — one per second. Downbeat clearly accented.

Run: `timeout 5 ./metronome 200 3`
Expected: Fast 3/4 time with accent on beat 1.

Run: `timeout 5 ./metronome 39`
Expected: Error "BPM must be between 40 and 240".

Run: `./metronome`
Expected: Usage message.

**Step 3: Commit**

```bash
git add metronome.c
git commit -m "feat: add memory locking to prevent page faults during playback"
```

---

### Task 7: README

**Files:**
- Create: `README.md`

**Step 1: Write README**

```markdown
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
```

**Step 2: Commit**

```bash
git add README.md
git commit -m "docs: add README with build and usage instructions"
```
