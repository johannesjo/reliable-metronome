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
