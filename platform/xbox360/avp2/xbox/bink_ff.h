/* avp360: Bink video playback on top of a minimal FFmpeg (demuxer + bink/binkaudio decoders only).
 * Plain C types only: FFmpeg and the xsdk headers stay out of the windows.h shim. */
#ifndef AVP360_BINK_FF_H
#define AVP360_BINK_FF_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct BinkFF BinkFF;

/* Opens a .bik file (POSIX-style path as the xsdk libc takes it). NULL if it can't be opened or decoded. */
BinkFF *binkff_open(const char *path, int with_audio);
void binkff_info(const BinkFF *b, uint32_t *width, uint32_t *height, uint32_t *frames, double *fps);
/* O quadro pronto mais novo com numero <= due, ou NULL se nao ha novidade. Depois de copiar: binkff_release. */
const uint32_t *binkff_show(BinkFF *b, uint32_t due, uint32_t *num);
void binkff_release(BinkFF *b);
/* Solta o som: chamar ao mostrar o primeiro quadro. */
void binkff_play_audio(BinkFF *b);
int binkff_finished(const BinkFF *b);
uint32_t binkff_skipped(const BinkFF *b);
void binkff_close(BinkFF *b);

/* Mixer side (audio thread): adds the playing movie's sound to left/right (48 kHz). */
void binkff_mix(float *left, float *right, int frames);

#ifdef __cplusplus
}
#endif
#endif
