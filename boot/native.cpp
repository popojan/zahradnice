// A firmware that starts an old system drives the graphics card through the BIOS
// of the card, and that knows 1024x768 at best. A newer card has a driver for UEFI
// in the same ROM, left asleep. Here it is woken, and gets the card.
//
// Each step is written to native.txt before it is taken: if the PC stops, the
// last line says where. Who sees nothing waits: after 20 s the PC starts anew.
//
// The stick remembers in cards.txt: a card that went well is not asked about
// again, one that did not is left alone, until its line is deleted.
#include "firmware.h"
#include "../src/terminal.h"
#include "../src/wide_io.h"

static std::string diary;
static void note(const std::string &s) {
    diary += s + "\n";
    write_file("native.txt", diary);
    say((s + "\n").c_str());
}
static std::string outcome(efi_status s) {
    return EFI_ERROR(s) ? "error " + std::to_string(s & 0xffff) : "fine";
}

// The x64 image for UEFI in an option ROM: from the start of its driver to the end.
static bool find_driver(const efi_pci *p, const u8 *&from, u32 &size, bool &packed) {
    if (!p->rom) return false;
    auto half = [&](u64 at) { return static_cast<u32>(p->rom[at] | p->rom[at + 1] << 8); };
    for (u64 at = 0; at + 0x1a < p->rom_size && half(at) == 0xaa55;) {
        const u64 data = at + half(at + 0x18);
        if (data + 0x16 > p->rom_size || p->rom[data] != 'P' || p->rom[data + 1] != 'C') return false;
        const u64 length = half(data + 0x10) * 512ull, used = half(at + 2) * 512ull, head = half(at + 0x16);
        if (p->rom[data + 0x14] == 3 && half(at + 0x0a) == 0x8664 && used > head && at + used <= p->rom_size) {
            from = p->rom + at + head;
            size = static_cast<u32>(used - head);
            packed = half(at + 0x0c) == 1;
            return true;
        }
        if (p->rom[data + 0x15] & 0x80 || !length) return false;
        at += length;
    }
    return false;
}

static bool wake(efi_handle card, const u8 *from, u32 size, bool packed, efi_handle us, efi_handle &driver) {
    static const efi_guid unpacker = UNPACK_GUID, path_name = PATH_GUID;
    efi_boot_services *b = firmware->boot;
    std::string image(reinterpret_cast<const char *>(from), size);
    if (packed) {
        efi_unpack *u;
        u32 full = 0, work = 0;
        if (EFI_ERROR(b->locate_protocol(&unpacker, nullptr, reinterpret_cast<void **>(&u)))
            || EFI_ERROR(u->sizes(u, from, size, &full, &work))) { note("cannot be unpacked"); return false; }
        std::string room(work, 0);
        image.assign(full, 0);
        const efi_status s = u->unpack(u, from, size, image.data(), full, room.data(), work);
        note("unpacked to " + std::to_string(full) + " bytes: " + outcome(s));
        if (EFI_ERROR(s)) return false;
    }
    void *path = nullptr;
    b->handle_protocol(card, &path_name, &path);
    efi_status s = b->load_image(0, us, path, image.data(), image.size(), &driver);
    note("loaded: " + outcome(s));
    if (EFI_ERROR(s)) return false;
    note("starting it");
    s = b->start_image(driver, nullptr, nullptr);
    note("started: " + outcome(s));
    return !EFI_ERROR(s);
}

// What the monitor likes best; if it does not say, the largest in place of a small one.
static void best_mode(efi_graphics *g, bool larger) {
    static const efi_guid active = EDID_GUID;
    u32 width = 0, height = 0;
    efi_edid *e;
    if (!EFI_ERROR(firmware->boot->locate_protocol(&active, nullptr, reinterpret_cast<void **>(&e))) && e->data && e->size >= 128) {
        const u8 *t = e->data + 54;
        width = t[2] | (t[4] & 0xf0u) << 4;
        height = t[5] | (t[7] & 0xf0u) << 4;
        note("the monitor likes " + std::to_string(width) + "x" + std::to_string(height));
    }
    std::string all = "modes:";
    u32 best = g->mode->current;
    u64 most = 0;
    for (u32 i = 0; i < g->mode->modes; ++i) {
        efi_graphics_info *info;
        u64 size;
        if (EFI_ERROR(g->query(g, i, &size, &info))) continue;
        all += " " + std::to_string(info->width) + "x" + std::to_string(info->height);
        if (!width && !larger && g->mode->info->width > 1024) continue;
        const u64 worth = info->width == width && info->height == height ? ~0ull : static_cast<u64>(info->width) * info->height;
        if (worth > most) { most = worth; best = i; }
    }
    note(all);
    if (best != g->mode->current) note("set: " + outcome(g->set(g, best)));
    note("now " + std::to_string(g->mode->info->width) + "x" + std::to_string(g->mode->info->height));
}

static const char CARDS[] = "cards.txt";
static std::string known(const std::string &card) {
    std::string all;
    read_file(CARDS, all);
    const size_t at = all.find(card + " ");
    return at == all.npos ? "" : all.substr(at + card.size() + 1, all.find('\n', at) - at - card.size() - 1);
}
static void remember(const std::string &card, const std::string &what) {
    std::string all, old = known(card);
    read_file(CARDS, all);
    if (!old.empty()) all.erase(all.find(card + " "), card.size() + old.size() + 2);
    write_file(CARDS, all + card + " " + what + "\n");
}
static std::string hex(u32 x) {
    std::string s;
    for (int i = 12; i >= 0; i -= 4) s += "0123456789abcdef"[x >> i & 15];
    return s;
}

// `always`: even if the firmware offers more than the old way would. For tests.
bool native(bool always) {
    static const efi_guid pci = PCI_GUID, graphics = GRAPHICS_GUID;
    efi_boot_services *b = firmware->boot;
    diary.clear();
    efi_graphics *now;
    if (!always && !EFI_ERROR(b->locate_protocol(&graphics, nullptr, reinterpret_cast<void **>(&now))))
        for (u32 i = 0; i < now->mode->modes; ++i) {
            efi_graphics_info *info;
            u64 size;
            if (EFI_ERROR(now->query(now, i, &size, &info)) || info->width <= 1024) continue;
            best_mode(now, false);                       // the firmware does well by itself
            return true;
        }
    efi_handle *cards;
    u64 n = 0;
    if (EFI_ERROR(b->locate_handles(2, &pci, nullptr, &n, &cards))) return false;
    for (u64 i = 0; i < n; ++i) {
        efi_pci *p;
        u32 id[3];
        const u8 *from;
        u32 size;
        bool packed;
        if (EFI_ERROR(b->handle_protocol(cards[i], &pci, reinterpret_cast<void **>(&p)))
            || EFI_ERROR(p->read_config(p, AS_32, 0, 3, id)) || id[2] >> 24 != 3 || !find_driver(p, from, size, packed)) continue;
        const std::string card = hex(id[0]) + ":" + hex(id[0] >> 16), past = known(card);
        note("card " + card + " with a driver for UEFI, " + std::to_string(size) + " bytes, known as: " + past);
        if (past == "failed") continue;
        remember(card, "failed");                   // until the contrary is seen
        efi_handle driver = nullptr;
        if (!wake(cards[i], from, size, packed, image_handle, driver)) return false;
        note("taking the card from the firmware");
        note("taken: " + outcome(b->disconnect(cards[i], nullptr, nullptr)));
        efi_handle drivers[] = {driver, nullptr};
        const efi_status s = b->connect(cards[i], drivers, nullptr, 1);
        note("given to its driver: " + outcome(s));

        efi_graphics *g;
        if (EFI_ERROR(b->locate_protocol(&graphics, nullptr, reinterpret_cast<void **>(&g)))) {
            note("no screen came of it; starting anew");
            firmware->runtime->reset(RESET_COLD, 0, 0, nullptr);
        }
        best_mode(g, always);
        own_screen = g;

        if (past == "good") { remember(card, past); return true; }

        Terminal t;
        t.open();
        t.print(t.rows() / 2 - 1, 4, L"The card is driven by its own driver, "
                + std::to_wstring(g->mode->info->width) + L"x" + std::to_wstring(g->mode->info->height) + L".");
        t.print(t.rows() / 2 + 1, 4, L"If you can read this, press a key. Without one the PC starts anew in 20 seconds.");
        t.show();
        note("waiting for somebody who sees it");
        if (t.key(20000) == Terminal::NONE) {
            note("nobody did; starting anew");
            firmware->runtime->reset(RESET_COLD, 0, 0, nullptr);
        }
        note("seen");
        remember(card, "good");
        return true;
    }
    note("no card with a driver for UEFI");
    return false;
}
