// What the runtime parts share.
#pragma once
#include "efi.h"

extern efi_system *firmware;
extern efi_handle image_handle;          // us
extern efi_file *root;                  // of the volume we were started from; may be null
u64 microseconds();                     // since start
extern const char *complaint();         // what went to stderr so far
void use_screen(efi_graphics *);         // after every change of mode
void paint(const u32 *from, u32 from_stride, u32 x, u32 y, u32 width, u32 height, bool by_firmware = false);
bool combine_writes(bool on);

// Sound, 48000 stereo frames a second. Voices are mixed while the program runs.
struct Sound { const short *frames; u64 n; int volume; };     // volume of 128
bool sound_on();
void sound_off();
bool sound_play(const Sound &);
extern char sound_story[400];           // what came of it
u64 sound_played();                     // frames since it was switched on

extern efi_graphics *own_screen;        // if the driver of the card was started by us
void say(const char *utf8);             // on the text console of the firmware
