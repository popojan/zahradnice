// In place of SDL_mixer: what the engine calls of it, in mixer.cpp.
#pragma once
struct Mix_Chunk;
#define MIX_DEFAULT_FORMAT 0
int Mix_OpenAudio(int, int, int, int);
void Mix_CloseAudio();
void Mix_Quit();
int Mix_AllocateChannels(int);
Mix_Chunk *Mix_LoadWAV(const char *);
struct SDL_RWops;
SDL_RWops *SDL_RWFromConstMem(const void *, int);
Mix_Chunk *Mix_LoadWAV_RW(SDL_RWops *, int);
void Mix_FreeChunk(Mix_Chunk *);
int Mix_VolumeChunk(Mix_Chunk *, int);
int Mix_PlayChannel(int, Mix_Chunk *, int);
