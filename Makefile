CC = gcc
CFLAGS = -O2 -Wall -Wextra
LDFLAGS = -lasound -lm

metronome: metronome.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

clean:
	rm -f metronome

.PHONY: clean
