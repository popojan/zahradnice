#include "sample.h"
#include "synth.h"

static Mix_Chunk* load(const std::string& sound) {
    if (!zg::is_tone(sound)) return Mix_LoadWAV(sound.c_str());
    const std::string wav = zg::tone_wav(sound);
    return Mix_LoadWAV_RW(SDL_RWFromConstMem(wav.data(), static_cast<int>(wav.size())), 1);
}

sample::sample(const std::string &path, int volume)
    : chunk(load(path), Mix_FreeChunk) {
    if (!chunk.get()) {
        // LOG("Couldn't load audio sample: ", path);
    }

    Mix_VolumeChunk(chunk.get(), volume);
}

// -1 here means we let SDL_mixer pick the first channel that is free
// If no channel is free it'll return an err code.
void sample::play() {
    Mix_PlayChannel(-1, chunk.get(), 0);
}

void sample::play(int times) {
    Mix_PlayChannel(-1, chunk.get(), times - 1);
}

void sample::set_volume(int volume) {
    Mix_VolumeChunk(chunk.get(), volume);
}
