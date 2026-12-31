// Stage 0: a program with nothing under it but the firmware.
// It boots as it is; the numbered steps are to be filled in. README.md has hints.
#include "efi.h"

static efi_system *sys;

static void print(const efi_char *s) { sys->out->print(sys->out, s); }

// STEP 2. Wait for a key and return it.
//   sys->boot->wait_for_event sleeps until one of n events comes; ours is
//   sys->in->wait_for_key. Then sys->in->read_key gives the key.
static efi_key wait_key(void) {
    efi_key key = {0, 0};
    sys->boot->stall(5 * 1000 * 1000);      // for now: five seconds. Replace.
    return key;
}

// STEP 4. List the files in the root of the volume we were loaded from.
//   a. handle_protocol(image, LOADED_IMAGE_GUID)          -> efi_loaded_image
//   b. handle_protocol(its device, FILE_SYSTEM_GUID)      -> efi_file_system
//   c. open_volume                                        -> efi_file, the root directory
//   d. read it again and again, an efi_file_info each time, until size comes back 0
static void list_files(efi_handle image) {
    (void)image;
}

// The firmware calls this as it would any function. Returning goes back to it.
efi_status efi_main(efi_handle image, efi_system *system) {
    sys = system;

    // Whoever does not finish booting in five minutes is restarted. We never will.
    sys->boot->set_watchdog(0, 0, 0, 0);

    sys->out->clear(sys->out);
    print(u"zahradnice\r\n");

    // STEP 1. Say whose firmware this is (sys->vendor), in another colour (set_attribute).

    list_files(image);

    // STEP 3. Echo keys until ESC. For an arrow, ch is 0 and scan says which.
    wait_key();
    return 0;
}
