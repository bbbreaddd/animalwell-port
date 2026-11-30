#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AwVorbisSource AwVorbisSource;
typedef struct stb_vorbis stb_vorbis;

AwVorbisSource *aw_vorbis_acquire(const void *token);
void aw_vorbis_release(AwVorbisSource *source);
void aw_audio_free(void *memory);
stb_vorbis *aw_vorbis_open(const AwVorbisSource *source);
void stb_vorbis_close(stb_vorbis *decoder);
int stb_vorbis_seek_start(stb_vorbis *decoder);
int stb_vorbis_get_samples_short_interleaved(stb_vorbis *decoder, int channels,
                                            short *buffer, int samples);
#ifdef __cplusplus
}
#endif
