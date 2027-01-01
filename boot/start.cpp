// From the call of the firmware to main() of the engine and back.
#include "firmware.h"
#include <cstdlib>
#include <string>
#include <vector>
#include "../src/wide_io.h"

efi_system *firmware;
efi_handle image_handle;
efi_file *root;

int main(int, char **);
void release_memory();
int probe();
bool native(bool always);

// The firmware promises 128 kB of stack; the engine was written for 8 MB.
static constexpr u64 STACK = 1 << 20;
extern "C" int on_stack(int argc, char **argv, u64 top);
asm(R"(
    .text
    .globl on_stack
on_stack:
    push %rbp
    mov %rsp, %rbp
    lea -32(%r8), %rsp
    call main
    mov %rbp, %rsp
    pop %rbp
    ret
)");

// `boot.args` on the stick holds what would stand on the command line, a run
// per line; `poweroff` alone switches off, `probe` looks around,
// `native` tries to have the graphics card driven by its own driver. This is how the tests drive us.
static std::vector<std::vector<std::string>> runs() {
    std::string text;
    if (!read_file("boot.args", text)) text = "native\nprograms/index.cfg";
    std::vector<std::vector<std::string>> all(1);
    std::string word;
    for (const char c : text + "\n") {
        if (c != ' ' && c != '\n' && c != '\r') { word += c; continue; }
        if (!word.empty()) all.back().push_back(word);
        word.clear();
        if (c == '\n' && !all.back().empty()) all.emplace_back();
    }
    all.pop_back();
    return all;
}

extern "C" efi_status efi_main(efi_handle image, efi_system *system) {
    firmware = system;
    image_handle = image;
    system->boot->set_watchdog(0, 0, 0, nullptr);
    microseconds();

    static const efi_guid loaded = LOADED_IMAGE_GUID, file_system = FILE_SYSTEM_GUID;
    efi_loaded_image *us;
    efi_file_system *volume;
    if (EFI_ERROR(system->boot->handle_protocol(image, &loaded, (void **)&us))
        || EFI_ERROR(system->boot->handle_protocol(us->device, &file_system, (void **)&volume))
        || EFI_ERROR(volume->open_volume(volume, &root))) root = nullptr;

    u64 stack = 0;
    if (EFI_ERROR(system->boot->allocate_pages(0, 2, STACK / 4096, &stack))) return 1;
    int result = 0;
    for (auto &words : runs()) {
        if (words[0] == "probe") { probe(); continue; }
        if (words[0] == "native") { native(words.size() > 1 && words[1] == "always"); continue; }
        if (words[0] == "poweroff") system->runtime->reset(RESET_SHUTDOWN, 0, 0, nullptr);
        std::vector<char *> argv = {const_cast<char *>("zahradnice")};
        for (auto &w : words) argv.push_back(w.data());
        argv.push_back(nullptr);
        result = on_stack(static_cast<int>(argv.size()) - 1, argv.data(), stack + STACK);
        if (result) {                   // the screen was cleared on the way out
            say(complaint());
            say("A key, or ten seconds.\n");
            efi_key key;
            for (int i = 0; i < 100 && EFI_ERROR(system->in->read_key(system->in, &key)); ++i) system->boot->stall(100000);
        }
    }
    system->boot->free_pages(stack, STACK / 4096);
    sound_off();
    // The firmware lost its screen to us; what it starts next may count on it.
    if (own_screen) system->runtime->reset(RESET_COLD, 0, 0, nullptr);
    if (root) root->close(root);
    release_memory();
    return result;
}
