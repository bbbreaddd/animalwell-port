#include "cpu.h"
#undef C
#include "vorbis_stream.h"
#include "stb_vorbis.c"
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
// A registered descriptor holds one reference. Each active voice holds another.
struct AwVorbisSource {
  AwVorbisSource *next;
  unsigned refs;
  int length;
  unsigned char data[];
};
static pthread_mutex_t sources_mutex = PTHREAD_MUTEX_INITIALIZER;
static AwVorbisSource *sources;

AwVorbisSource *aw_vorbis_acquire(const void *token) {
  pthread_mutex_lock(&sources_mutex);
  AwVorbisSource *source = sources;
  while (source && source != token)
    source = source->next;
  if (source)
    ++source->refs;
  pthread_mutex_unlock(&sources_mutex);
  return source;
}

void aw_vorbis_release(AwVorbisSource *source) {
  pthread_mutex_lock(&sources_mutex);
  const int last = --source->refs == 0;
  pthread_mutex_unlock(&sources_mutex);
  if (last)
    free(source);
}

void aw_audio_free(void *memory) {
  pthread_mutex_lock(&sources_mutex);
  AwVorbisSource **entry = &sources;
  while (*entry && *entry != memory)
    entry = &(*entry)->next;
  AwVorbisSource *source = *entry;
  if (source)
    *entry = source->next;
  pthread_mutex_unlock(&sources_mutex);
  if (source)
    aw_vorbis_release(source);
  else
    free(memory);
}

stb_vorbis *aw_vorbis_open(const AwVorbisSource *source) {
  return stb_vorbis_open_memory(source->data, source->length, NULL, NULL);
}

static AwVorbisSource *register_stream(const unsigned char *data, int length) {
  AwVorbisSource *source = malloc(sizeof(*source) + (size_t)length);
  if (!source) {
    fprintf(stderr, "Native Vorbis source allocation failed\n");
    exit(3);
  }
  source->refs = 1;
  source->length = length;
  memcpy(source->data, data, (size_t)length);
  pthread_mutex_lock(&sources_mutex);
  source->next = sources;
  sources = source;
  pthread_mutex_unlock(&sources_mutex);
  return source;
}

// Startup launches many audio workers. Limit simultaneous decoder allocations.
static pthread_mutex_t decode_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t decode_available = PTHREAD_COND_INITIALIZER;
static unsigned active_decoders;
enum { decode_limit = 3 };
void F_140002500(CPU* c){
  pthread_mutex_lock(&decode_mutex);
  while (active_decoders == decode_limit)
    pthread_cond_wait(&decode_available, &decode_mutex);
  ++active_decoders;
  pthread_mutex_unlock(&decode_mutex);
  const unsigned char *data = (const unsigned char *)(uintptr_t)c->r8;
  int length = (int)c->r9;
  int error = 0;
  stb_vorbis *decoder = stb_vorbis_open_memory(data, length, &error, NULL);
  if(!decoder){fprintf(stderr,"Native Vorbis open failed: %d\n",error);exit(3);}
  stb_vorbis_info info=stb_vorbis_get_info(decoder);
  unsigned frames=stb_vorbis_stream_length_in_samples(decoder);
  if(!frames||info.channels<1||info.channels>2||frames>INT_MAX/(unsigned)info.channels){fprintf(stderr,"Invalid game Vorbis stream length\n");exit(3);}
  size_t samples=(size_t)frames*info.channels;
  // Large clips keep compressed input; only the native mixer consumes the token.
  void *audio;
  if (samples >= 1024 * 1024 / sizeof(short)) {
    audio = register_stream(data, length);
  } else {
    short *pcm = calloc(samples, sizeof(short));
    if (!pcm) {
      fprintf(stderr, "Native PCM allocation failed\n");
      exit(3);
    }
    int decoded = stb_vorbis_get_samples_short_interleaved(decoder, info.channels, pcm, (int)samples);
    if (decoded < 0 || (unsigned)decoded != frames) {
      fprintf(stderr, "Vorbis sample count mismatch: expected %u, decoded %d\n", frames, decoded);
      exit(3);
    }
    audio = pcm;
  }
  stb_vorbis_close(decoder);
  pthread_mutex_lock(&decode_mutex);
  --active_decoders;
  pthread_cond_signal(&decode_available);
  pthread_mutex_unlock(&decode_mutex);
  uint64_t descriptor=c->rdx;
  wr64(descriptor,(uintptr_t)audio);wr32(descriptor+8,(uint32_t)(samples*2));wr32(descriptor+12,info.sample_rate);wr16(descriptor+16,(uint16_t)info.channels);wr32(descriptor+20,rd32(c->rsp+48));wr8(descriptor+24,rd8(c->rsp+40));
  c->rsp+=8;
}
