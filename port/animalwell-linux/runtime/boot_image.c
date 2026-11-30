#include "cpu.h"
#undef C
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"
#include <stdio.h>
#include <stdlib.h>

void F_140062130(CPU* c){
  // The game passes its internal stb memory-reader context, not a raw buffer.
  uint64_t source=rd64(c->rcx+0xb8),end=rd64(c->rcx+0xc0);
  if(rd32(c->rcx+0x30)||end<source||end-source>128*1024*1024){fprintf(stderr,"Unsupported game image reader\n");exit(3);}
  int width,height,channels;
  unsigned char* pixels=stbi_load_from_memory((const unsigned char*)(uintptr_t)source,(int)(end-source),&width,&height,&channels,(int)rd32(c->rsp+40));
  if(pixels){if(c->rdx)wr32(c->rdx,width);if(c->r8)wr32(c->r8,height);if(c->r9)wr32(c->r9,channels);wr32(c->rcx,width);wr32(c->rcx+4,height);wr32(c->rcx+8,channels);}
  c->rax=(uintptr_t)pixels;c->rsp+=8;
}
