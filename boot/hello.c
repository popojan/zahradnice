// Stage 0: a program with nothing under it but the firmware. It tells what the
// firmware has to offer; `make hello` puts it in the place of zahradnice.
#include "efi.h"

static efi_system *sys;

static void print(const efi_char *s) { sys->out->print(sys->out, s); }

static void number(u64 n) {
    efi_char s[21], *p = s + 20;
    *p = 0;
    do *--p = (efi_char)('0' + n % 10); while (n /= 10);
    print(p);
}

// `wait_for_key` is a value, an event, and not a function: it is handed to the
// firmware, which sleeps until it happens. Fetching the key is a call of its own.
static efi_key wait_key(void) {
    efi_key key = {0, 0};
    u64 which;
    sys->boot->wait_for_event(1, &sys->in->wait_for_key, &which);
    sys->in->read_key(sys->in, &key);
    return key;
}

// From us to the disk we came from, to its file system, to its root directory:
// at each step a thing is asked for one of its interfaces.
static void list_files(efi_handle image) {
    static const efi_guid loaded = LOADED_IMAGE_GUID, file_system = FILE_SYSTEM_GUID;
    efi_loaded_image *us;
    efi_file_system *volume;
    efi_file *root;
    if (EFI_ERROR(sys->boot->handle_protocol(image, &loaded, (void **)&us))
        || EFI_ERROR(sys->boot->handle_protocol(us->device, &file_system, (void **)&volume))
        || EFI_ERROR(volume->open_volume(volume, &root))) return;
    for (;;) {
        static _Alignas(8) u8 buffer[1024];
        u64 size = sizeof(buffer);
        if (EFI_ERROR(root->read(root, &size, buffer)) || !size) break;
        const efi_file_info *file = (void *)buffer;
        print(u"  ");
        print(file->name);
        print(file->attribute & FILE_DIRECTORY ? u"/\r\n" : u"\r\n");
    }
    root->close(root);
}

static void list_modes(void) {
    static const efi_guid graphics = GRAPHICS_GUID;
    efi_graphics *g;
    if (EFI_ERROR(sys->boot->locate_protocol(&graphics, 0, (void **)&g))) {
        print(u"no framebuffer\r\n");
        return;
    }
    print(u"framebuffer, * is now:");
    for (u32 i = 0; i < g->mode->modes; ++i) {
        efi_graphics_info *info;
        u64 size;
        if (EFI_ERROR(g->query(g, i, &size, &info))) continue;
        print(i == g->mode->current ? u"  *" : u"  ");
        number(info->width);
        print(u"x");
        number(info->height);
    }
    print(u"\r\n");
}

efi_status efi_main(efi_handle image, efi_system *system) {
    sys = system;
    sys->boot->set_watchdog(0, 0, 0, 0);    // or we are restarted after five minutes

    sys->out->clear(sys->out);
    sys->out->set_attribute(sys->out, 0x0a);
    print(u"zahradnice");
    sys->out->set_attribute(sys->out, 0x07);
    print(u" on UEFI ");
    number(system->header.revision >> 16);
    print(u".");
    number((system->header.revision & 0xffff) / 10);
    print(u" by ");
    print(sys->vendor);
    print(u"\r\n");
    list_modes();
    list_files(image);

    print(u"Keys are echoed, ESC leaves.\r\n");
    for (;;) {
        const efi_key key = wait_key();
        if (key.scan == SCAN_ESC) return 0;
        efi_char text[2] = {key.ch, 0};
        if (key.ch) print(text);
        else { print(u"<"); number(key.scan); print(u">"); }
    }
}
