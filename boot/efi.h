// The part of UEFI that boot/ uses, written out by hand from the specification
// (https://uefi.org/specifications). The firmware hands us tables of function
// pointers; only the order of the fields matters, so what we do not call is
// a void* keeping its place.
#pragma once

typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef unsigned long long u64;
#ifdef __cplusplus
typedef char16_t efi_char;
#define _Static_assert static_assert
#else
typedef u16   efi_char;
#endif
                                    // text is UTF-16: u"like this"
typedef u64   efi_status;           // 0 is success, errors have the top bit set
typedef void *efi_handle;           // names a thing: a disk, a program, ...
typedef void *efi_event;            // something that can be waited for

#define EFI_ERROR(s) ((s) >> 63)

// Every interface ("protocol") is asked for by a 128-bit name.
typedef struct { u32 a; u16 b, c; u8 d[8]; } efi_guid;

#define LOADED_IMAGE_GUID \
    { 0x5B1B31A1, 0x9562, 0x11d2, { 0x8E, 0x3F, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B } }
#define FILE_SYSTEM_GUID \
    { 0x964e5b22, 0x6459, 0x11d2, { 0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b } }

typedef struct { u64 signature; u32 revision, size, crc, reserved; } efi_header;

// --- text out ---

typedef struct efi_text_out efi_text_out;
struct efi_text_out {
    void *reset;
    efi_status (*print)(efi_text_out *, const efi_char *);      // OutputString
    void *test_string, *query_mode, *set_mode;
    efi_status (*set_attribute)(efi_text_out *, u64);           // fore | back << 4
    efi_status (*clear)(efi_text_out *);                        // ClearScreen
    efi_status (*set_cursor)(efi_text_out *, u64 col, u64 row);
    efi_status (*enable_cursor)(efi_text_out *, u8 visible);
    void *mode;
};

// --- keys ---

typedef struct { u16 scan; efi_char ch; } efi_key;              // ch is 0 for arrows and the like
enum { SCAN_UP = 1, SCAN_DOWN, SCAN_RIGHT, SCAN_LEFT, SCAN_ESC = 0x17 };

typedef struct efi_text_in efi_text_in;
struct efi_text_in {
    void *reset;
    efi_status (*read_key)(efi_text_in *, efi_key *);           // does not wait: error if there is none
    efi_event wait_for_key;
};

// --- files ---

#define FILE_READ       1ull
#define FILE_WRITE      2ull
#define FILE_CREATE     (1ull << 63)
#define FILE_DIRECTORY  0x10ull

typedef struct {
    u64 size;                       // of this record, name included
    u64 file_size, disk_size;
    u8  created[16], accessed[16], modified[16];
    u64 attribute;                  // & FILE_DIRECTORY
    efi_char name[];                // ends with 0
} efi_file_info;

typedef struct efi_file efi_file;
struct efi_file {
    u64 revision;
    efi_status (*open)(efi_file *, efi_file **out, const efi_char *name, u64 mode, u64 attributes);
    efi_status (*close)(efi_file *);
    efi_status (*remove)(efi_file *);                           // closes it, too
    // On a directory each read gives one efi_file_info; *size is 0 after the last.
    efi_status (*read)(efi_file *, u64 *size, void *buffer);
    efi_status (*write)(efi_file *, u64 *size, const void *buffer);
    void *get_position, *set_position;
    efi_status (*get_info)(efi_file *, const efi_guid *, u64 *size, void *buffer);
    efi_status (*set_info)(efi_file *, const efi_guid *, u64 size, const void *buffer);
    efi_status (*flush)(efi_file *);
};

typedef struct efi_file_system efi_file_system;
struct efi_file_system {
    u64 revision;
    efi_status (*open_volume)(efi_file_system *, efi_file **root);
};

#define FILE_INFO_GUID \
    { 0x09576e92, 0x6d3f, 0x11d2, { 0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b } }

// What the firmware knows about a program it started: us.
typedef struct {
    u32 revision;
    efi_handle parent;
    void *system;
    efi_handle device;              // where we were loaded from
} efi_loaded_image;

// --- framebuffer ---

#define GRAPHICS_GUID \
    { 0x9042a9de, 0x23dc, 0x4a38, { 0x96, 0xfb, 0x7a, 0xde, 0xd0, 0x80, 0x51, 0x6a } }

typedef struct {
    u32 version, width, height;
    u32 format, masks[4], stride;
} efi_graphics_info;

typedef struct {
    u32 modes, current;
    efi_graphics_info *info;
    u64 info_size, base, size;
} efi_graphics_mode;

enum { BLT_FILL, BLT_FROM_SCREEN, BLT_TO_SCREEN };

typedef struct efi_graphics efi_graphics;
struct efi_graphics {
    efi_status (*query)(efi_graphics *, u32 mode, u64 *size, efi_graphics_info **);
    efi_status (*set)(efi_graphics *, u32 mode);
    // Pixels are 0x00RRGGBB whatever the card has; the last argument is bytes per line.
    efi_status (*blt)(efi_graphics *, u32 *pixels, int operation, u64 from_x, u64 from_y,
                      u64 to_x, u64 to_y, u64 width, u64 height, u64 delta);
    efi_graphics_mode *mode;
};

// --- mouse ---

#define POINTER_GUID \
    { 0x31878c87, 0x0b75, 0x11d5, { 0x9a, 0x4f, 0x00, 0x90, 0x27, 0x3f, 0xc1, 0x4d } }
#define TABLET_GUID \
    { 0x8d59d32b, 0xc655, 0x4ae9, { 0x9b, 0x15, 0xf2, 0x59, 0x04, 0x99, 0x2a, 0x43 } }

typedef struct { int x, y, z; u8 left, right; } efi_motion;     // since the last time
typedef struct efi_pointer efi_pointer;
struct efi_pointer {
    efi_status (*reset)(efi_pointer *, u8 thorough);
    efi_status (*state)(efi_pointer *, efi_motion *);           // error if nothing happened
    efi_event moved;
    struct { u64 x, y, z; u8 left, right; } *per_mm;
};

// --- what sits on the bus ---

#define PCI_GUID \
    { 0x4cf5b200, 0x68b8, 0x4ca5, { 0x9e, 0xec, 0xb2, 0x3e, 0x3f, 0x50, 0x02, 0x9a } }

enum { AS_8, AS_16, AS_32 };
typedef struct efi_pci efi_pci;
typedef efi_status (*efi_pci_bar)(efi_pci *, int width, u8 bar, u64 offset, u64 n, void *);
typedef efi_status (*efi_pci_config)(efi_pci *, int width, u32 offset, u64 n, void *);
struct efi_pci {
    void *poll_memory, *poll_io;
    efi_pci_bar read, write, read_io, write_io;
    efi_pci_config read_config, write_config;
    void *copy;
    efi_status (*map)(efi_pci *, int how, void *, u64 *bytes, u64 *for_device, void **mapping);     // 2: both read and write
    efi_status (*unmap)(efi_pci *, void *mapping);
    efi_status (*allocate)(efi_pci *, int how, int type, u64 pages, void **, u64 attributes);
    efi_status (*free)(efi_pci *, u64 pages, void *);
    void *flush;
    efi_status (*location)(efi_pci *, u64 *segment, u64 *bus, u64 *device, u64 *function);
    efi_status (*attributes)(efi_pci *, int how, u64 which, u64 *);     // 2 enable; 0x200 memory, 0x400 DMA
    void *get_bar, *set_bar;
    u64 rom_size;
    u8 *rom;
};

#define PATH_GUID \
    { 0x09576e91, 0x6d3f, 0x11d2, { 0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b } }

// Drivers in ROM are packed.
#define UNPACK_GUID \
    { 0xd8117cfe, 0x94a6, 0x11d4, { 0x9a, 0x3a, 0x00, 0x90, 0x27, 0x3f, 0xc1, 0x4d } }
typedef struct efi_unpack efi_unpack;
struct efi_unpack {
    efi_status (*sizes)(efi_unpack *, const void *from, u32 size, u32 *to_size, u32 *work_size);
    efi_status (*unpack)(efi_unpack *, const void *from, u32 size, void *to, u32 to_size, void *work, u32 work_size);
};

// --- the monitor ---

#define EDID_GUID \
    { 0xbd8c1056, 0x9f36, 0x44ec, { 0x92, 0xa8, 0xa6, 0x33, 0x7f, 0x81, 0x79, 0x86 } }
#define EDID_FOUND_GUID \
    { 0x1c0c34f6, 0xd380, 0x41fa, { 0xa0, 0x49, 0x8a, 0xd0, 0x6c, 0x1a, 0x66, 0xaa } }

typedef struct { u32 size; u8 *data; } efi_edid;

// --- services ---

typedef struct {
    u16 year;
    u8  month, day, hour, minute, second, pad;
    u32 nanosecond;
    short zone;
    u8  summer, pad2;
} efi_time;

enum { RESET_COLD, RESET_WARM, RESET_SHUTDOWN };

typedef struct {
    efi_header header;
    efi_status (*get_time)(efi_time *, void *);
    void *set_time, *get_wakeup, *set_wakeup, *set_map, *convert;
    void *get_variable, *next_variable, *set_variable, *next_count;
    void (*reset)(int how, efi_status, u64 size, void *data);
} efi_runtime;

typedef struct {
    efi_header header;
    u64 (*raise_tpl)(u64);          // 4 programs, 8 callbacks, 16 notices: who is lower, waits
    void (*restore_tpl)(u64);
    efi_status (*allocate_pages)(int how, int type, u64 pages, u64 *address);   // 0 anywhere, 2 data
    efi_status (*free_pages)(u64 address, u64 pages);
    void *get_memory_map, *allocate_pool, *free_pool;
    efi_status (*create_event)(u32 type, u64 level, void *call, void *with, efi_event *);
    efi_status (*set_timer)(efi_event, int how, u64 units);     // 1 again and again, 2 once, after so many 100 ns
    efi_status (*wait_for_event)(u64 n, efi_event *, u64 *which);
    void *signal_event;
    efi_status (*close_event)(efi_event);
    void *check_event;
    void *install_protocol, *reinstall_protocol, *uninstall_protocol;
    efi_status (*handle_protocol)(efi_handle, const efi_guid *, void **out);
    void *reserved, *register_notify, *locate_handle, *locate_device_path, *install_table;
    efi_status (*load_image)(u8 by_menu, efi_handle parent, void *path, void *from, u64 size, efi_handle *);
    efi_status (*start_image)(efi_handle, u64 *, efi_char **);
    void *exit, *unload_image, *exit_boot_services;
    void *next_count;
    efi_status (*stall)(u64 microseconds);
    efi_status (*set_watchdog)(u64 seconds, u64 code, u64 size, efi_char *why);
    efi_status (*connect)(efi_handle device, efi_handle *drivers, void *, u8 all_below);
    efi_status (*disconnect)(efi_handle device, efi_handle driver, efi_handle child);
    void *open_protocol, *close_protocol, *protocol_info, *protocols;
    efi_status (*locate_handles)(int how, const efi_guid *, void *, u64 *n, efi_handle **);    // 2 by protocol
    efi_status (*locate_protocol)(const efi_guid *, void *, void **out);
} efi_boot_services;

typedef struct {
    efi_header header;
    efi_char *vendor;               // who wrote this firmware
    u32 revision;
    efi_handle in_handle;
    efi_text_in *in;
    efi_handle out_handle;
    efi_text_out *out;
    efi_handle err_handle;
    efi_text_out *err;
    efi_runtime *runtime;
    efi_boot_services *boot;
} efi_system;

// A field left out above would shift all that follow; these are the offsets of the specification.
#define AT(type, field, offset) _Static_assert(__builtin_offsetof(type, field) == (offset), #field)
AT(efi_system, in, 48);
AT(efi_system, out, 64);
AT(efi_system, boot, 96);
AT(efi_boot_services, wait_for_event, 96);
AT(efi_boot_services, handle_protocol, 152);
AT(efi_boot_services, stall, 248);
AT(efi_boot_services, set_watchdog, 256);
AT(efi_boot_services, load_image, 200);
AT(efi_boot_services, connect, 264);
AT(efi_boot_services, locate_handles, 312);
AT(efi_boot_services, locate_protocol, 320);
AT(efi_pci, location, 112);
AT(efi_pci, rom, 152);
AT(efi_runtime, reset, 104);
AT(efi_text_out, set_attribute, 40);
AT(efi_file, read, 32);
AT(efi_file_info, name, 80);
AT(efi_loaded_image, device, 24);
AT(efi_file, set_info, 72);
AT(efi_graphics_info, stride, 32);
#undef AT
