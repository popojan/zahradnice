// SDL_mixer as far as the engine knows it, on the driver in sound.cpp.
#include "firmware.h"
#include <SDL2/SDL_mixer.h>
#include <string>
#include <vector>
#include "../src/wide_io.h"

struct Mix_Chunk { std::vector<short> frames; int volume = 128; };

int Mix_OpenAudio(int, int, int, int) { return sound_on() ? 0 : -1; }
void Mix_CloseAudio() { sound_off(); }
void Mix_Quit() {}
int Mix_AllocateChannels(int n) { return n; }
void Mix_FreeChunk(Mix_Chunk *) {}                  // may be playing still
int Mix_VolumeChunk(Mix_Chunk *c, int volume) {
    if (!c) return 0;
    const int old = c->volume;
    if (volume >= 0) c->volume = volume;
    return old;
}
int Mix_PlayChannel(int, Mix_Chunk *c, int) {
    return c && sound_play({c->frames.data(), c->frames.size() / 2, c->volume}) ? 0 : -1;
}

// Plain WAV of 8, 16, 24 or 32 bits, brought to 48000 stereo frames a second.
static Mix_Chunk *from_wav(const std::string &file) {
    if (file.size() < 12 || file.compare(0, 4, "RIFF") || file.compare(8, 4, "WAVE")) return nullptr;
    auto number = [&](size_t at, int bytes) {
        u32 x = 0;
        for (int i = bytes; i--;) x = x << 8 | static_cast<u8>(file[at + static_cast<size_t>(i)]);
        return x;
    };
    u32 channels = 0, rate = 0, bytes = 0;
    for (size_t at = 12; at + 8 <= file.size();) {
        size_t size = number(at + 4, 4), body = at + 8;
        if (size > file.size() - body) size = file.size() - body;
        if (!file.compare(at, 4, "fmt ") && size >= 16) {
            channels = number(body + 2, 2);
            rate = number(body + 4, 4);
            bytes = number(body + 14, 2) / 8;
        } else if (!file.compare(at, 4, "data")) {
            if (!channels || !rate || !bytes || bytes > 4) return nullptr;
            const u64 n = size / (channels * bytes);
            auto sample = [&](u64 frame, u32 channel) -> long {
                if (frame >= n) return 0;
                const size_t p = body + (frame * channels + (channel < channels ? channel : 0)) * bytes;
                return bytes == 1 ? (static_cast<u8>(file[p]) - 128) * 256 : static_cast<short>(number(p + bytes - 2, 2));
            };
            Mix_Chunk *c = new Mix_Chunk;
            const u64 out = n * 48000 / rate;
            c->frames.resize(out * 2);
            for (u64 i = 0; i < out; ++i) {
                const u64 where = i * rate, whole = where / 48000;
                const long part = static_cast<long>(where % 48000);
                for (u32 k = 0; k < 2; ++k)
                    c->frames[2 * i + k] = static_cast<short>((sample(whole, k) * (48000 - part) + sample(whole + 1, k) * part) / 48000);
            }
            return c;
        }
        at = body + size + (size & 1);
    }
    return nullptr;
}

Mix_Chunk *Mix_LoadWAV(const char *path) {
    std::string file;
    return read_file(path, file) ? from_wav(file) : nullptr;
}

static std::string in_memory;
SDL_RWops *SDL_RWFromConstMem(const void *from, int n) {
    in_memory.assign(static_cast<const char *>(from), static_cast<size_t>(n));
    return nullptr;
}
Mix_Chunk *Mix_LoadWAV_RW(SDL_RWops *, int) { return from_wav(in_memory); }
