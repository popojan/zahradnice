// What the runtime parts share.
#pragma once
#include "efi.h"

extern efi_system *firmware;
extern efi_file *root;                  // of the volume we were started from; may be null
u64 microseconds();                     // since start
extern const char *complaint();         // what went to stderr so far
void say(const char *utf8);             // on the text console of the firmware
