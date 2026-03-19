#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <stdint.h>
#include <signal.h>
#include <sched.h>
#include <sys/mman.h>
#include <termios.h>
#include <unistd.h>
#include <fcntl.h>
#include <alsa/asoundlib.h>

#define SAMPLE_RATE 44100
#define CLICK_DURATION_MS 30
#define CLICK_SAMPLES (SAMPLE_RATE * CLICK_DURATION_MS / 1000)
#define DOWNBEAT_FREQ 1000.0
#define BEAT_FREQ 800.0
#define DOWNBEAT_AMP 0.9
#define BEAT_AMP 0.6
#define BPM_MIN 40
#define BPM_MAX 240

static volatile sig_atomic_t running = 1;

static void handle_sigint(int sig) {
    (void)sig;
    running = 0;
}

static void generate_click(int16_t *buf, double freq, double amplitude) {
    for (int i = 0; i < CLICK_SAMPLES; i++) {
        double t = (double)i / SAMPLE_RATE;
        double envelope = exp(-t * 150.0);
        double sample = sin(2.0 * M_PI * freq * t) * envelope * amplitude;
        buf[i] = (int16_t)(sample * 32767.0);
    }
}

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

static void try_realtime(void) {
    struct sched_param param;
    param.sched_priority = 50;
    if (sched_setscheduler(0, SCHED_FIFO, &param) == 0) {
        fprintf(stderr, "Real-time scheduling enabled (SCHED_FIFO)\n");
        mlockall(MCL_CURRENT | MCL_FUTURE);  /* Prevent page faults during playback */
    }
    /* Silently fall back to normal scheduling if not permitted */
}

static struct termios orig_termios;

static void term_raw(void) {
    struct termios raw;
    tcgetattr(STDIN_FILENO, &orig_termios);
    raw = orig_termios;
    raw.c_lflag &= (tcflag_t)~(ECHO | ICANON);
    tcsetattr(STDIN_FILENO, TCSANOW, &raw);
    fcntl(STDIN_FILENO, F_SETFL, O_NONBLOCK);
}

static void term_restore(void) {
    tcsetattr(STDIN_FILENO, TCSANOW, &orig_termios);
}

/* Read all pending keys, accumulate BPM delta */
static int read_keys(void) {
    int delta = 0;
    unsigned char c;
    while (read(STDIN_FILENO, &c, 1) == 1) {
        if (c == 27) {  /* escape sequence */
            unsigned char seq[2];
            if (read(STDIN_FILENO, &seq[0], 1) != 1) continue;
            if (read(STDIN_FILENO, &seq[1], 1) != 1) continue;
            if (seq[0] == '[') {
                if (seq[1] == 'A') delta += 1;        /* up arrow: +1 */
                if (seq[1] == 'B') delta -= 1;        /* down arrow: -1 */
                if (seq[1] == '5') {                   /* Page Up: +10 */
                    if (read(STDIN_FILENO, &c, 1)) {}  /* consume '~' */
                    delta += 10;
                }
                if (seq[1] == '6') {                   /* Page Down: -10 */
                    if (read(STDIN_FILENO, &c, 1)) {}  /* consume '~' */
                    delta -= 10;
                }
            }
        }
    }
    return delta;
}

int main(int argc, char *argv[]) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <BPM> [beats_per_bar]\n", argv[0]);
        return 1;
    }

    int bpm = atoi(argv[1]);
    if (bpm < BPM_MIN || bpm > BPM_MAX) {
        fprintf(stderr, "BPM must be between %d and %d\n", BPM_MIN, BPM_MAX);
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

    try_realtime();

    int16_t downbeat_click[CLICK_SAMPLES];
    int16_t beat_click[CLICK_SAMPLES];
    generate_click(downbeat_click, DOWNBEAT_FREQ, DOWNBEAT_AMP);
    generate_click(beat_click, BEAT_FREQ, BEAT_AMP);

    snd_pcm_t *pcm = alsa_init();

    /* Pre-allocate silence buffer for slowest BPM (largest beat) */
    int max_silence = SAMPLE_RATE * 60 / BPM_MIN;
    int16_t *silence = calloc((size_t)max_silence, sizeof(int16_t));
    if (!silence) {
        fprintf(stderr, "Out of memory\n");
        snd_pcm_close(pcm);
        return 1;
    }

    signal(SIGINT, handle_sigint);
    term_raw();

    printf("Metronome: %d BPM, %d/4  [up/down arrows to adjust]\nCtrl+C to stop\n", bpm, beats_per_bar);

    int beat = 0;
    int poll_chunk = SAMPLE_RATE / 20;  /* ~50ms chunks for key polling */

    while (running) {
        int samples_per_beat = SAMPLE_RATE * 60 / bpm;
        int silence_samples = samples_per_beat - CLICK_SAMPLES;

        int16_t *click = (beat == 0) ? downbeat_click : beat_click;
        alsa_write(pcm, click, CLICK_SAMPLES);

        /* Write silence in small chunks, polling for keys between each */
        int remaining = silence_samples;
        while (remaining > 0 && running) {
            int chunk = (remaining < poll_chunk) ? remaining : poll_chunk;
            alsa_write(pcm, silence, (snd_pcm_uframes_t)chunk);
            remaining -= chunk;

            int delta = read_keys();
            if (delta) {
                int new_bpm = bpm + delta;
                if (new_bpm < BPM_MIN) new_bpm = BPM_MIN;
                if (new_bpm > BPM_MAX) new_bpm = BPM_MAX;
                bpm = new_bpm;

                /* Update display immediately */
                printf("\r%3d BPM ", bpm);
                fflush(stdout);
            }
        }

        /* Display beat indicator and current BPM */
        printf("\r%3d BPM ", bpm);
        for (int i = 0; i < beats_per_bar; i++) {
            if (i == beat)
                printf(i == 0 ? " [>]" : " [x]");
            else
                printf("  .  ");
        }
        printf("   ");
        fflush(stdout);

        beat = (beat + 1) % beats_per_bar;
    }

    printf("\n");
    term_restore();
    free(silence);
    snd_pcm_drain(pcm);
    snd_pcm_close(pcm);
    return 0;
}
