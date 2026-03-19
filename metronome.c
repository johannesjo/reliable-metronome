#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <stdint.h>

#define SAMPLE_RATE 44100
#define CLICK_DURATION_MS 15
#define CLICK_SAMPLES (SAMPLE_RATE * CLICK_DURATION_MS / 1000)
#define DOWNBEAT_FREQ 1000.0
#define BEAT_FREQ 800.0
#define DOWNBEAT_AMP 0.9
#define BEAT_AMP 0.6

static void generate_click(int16_t *buf, double freq, double amplitude) {
    for (int i = 0; i < CLICK_SAMPLES; i++) {
        double t = (double)i / SAMPLE_RATE;
        double envelope = exp(-t * 300.0);
        double sample = sin(2.0 * M_PI * freq * t) * envelope * amplitude;
        buf[i] = (int16_t)(sample * 32767.0);
    }
}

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

    int16_t downbeat_click[CLICK_SAMPLES];
    int16_t beat_click[CLICK_SAMPLES];
    generate_click(downbeat_click, DOWNBEAT_FREQ, DOWNBEAT_AMP);
    generate_click(beat_click, BEAT_FREQ, BEAT_AMP);
    printf("Generated clicks: %d samples each\n", CLICK_SAMPLES);

    return 0;
}
