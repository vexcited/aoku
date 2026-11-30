#ifndef AOKU_SPECTRUM_H
#define AOKU_SPECTRUM_H

#include <stddef.h>
#include <stdint.h>

// what lazer asks BASS of the song it plays: how loud each of 256 notes
// is, from an FFT over 512 samples, and how loud the whole is. a song that
// is played tells them of the frames it keeps, one that is not is read
// apart to know them.

constexpr uint32_t SPECTRUM_NOTES = 256;

typedef struct spectrum spectrum;
typedef struct tempo_song tempo_song;

// reads a song on threads of its own, from `first` seconds into it first:
// what is not read yet is silence. nullptr when the system cannot read it.
spectrum *spectrum_load(const char *path, double first);
// the same of a file held in memory, which must outlive it.
spectrum *spectrum_load_bytes(const uint8_t *data, size_t size, double first);
// until all of it is read.
void spectrum_wait(spectrum *s);
void spectrum_free(spectrum *s);

// the notes heard `seconds` into the song, a full sine being 0.5 at its
// own. returns the loudest sample of the sixtieth of a second there, from
// 0 to 1. all are 0 out of the song.
float spectrum_at(const spectrum *s, double seconds,
                  float notes[SPECTRUM_NOTES]);
// the same of a song that is played, from the frames it keeps.
float spectrum_of_song(const tempo_song *song, double seconds,
                       float notes[SPECTRUM_NOTES]);

#endif
