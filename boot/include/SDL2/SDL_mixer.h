// In place of SDL_mixer: silence, until there is a driver (stage 5).
#pragma once
struct Mix_Chunk;
#define MIX_DEFAULT_FORMAT 0
inline int Mix_OpenAudio(int, int, int, int) { return 0; }
inline void Mix_CloseAudio() {}
inline void Mix_Quit() {}
inline int Mix_AllocateChannels(int n) { return n; }
inline Mix_Chunk *Mix_LoadWAV(const char *) { return nullptr; }
inline void Mix_FreeChunk(Mix_Chunk *) {}
inline int Mix_VolumeChunk(Mix_Chunk *, int) { return 0; }
inline int Mix_PlayChannel(int, Mix_Chunk *, int) { return -1; }
