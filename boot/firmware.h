// What the runtime parts share.
#pragma once
#include "efi.h"

extern efi_system *firmware;
extern efi_handle image_handle;          // us
extern efi_file *root;                  // of the volume we were started from; may be null
u64 microseconds();                     // since start
extern const char *complaint();         // what went to stderr so far
extern efi_graphics *own_screen;        // if the driver of the card was started by us
void say(const char *utf8);             // on the text console of the firmware
