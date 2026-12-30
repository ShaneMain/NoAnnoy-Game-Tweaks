// Loads the built PengVIn mod with a fake host: entry, settings, the staged hook and ticks, on a title whose code doesn't match.
#include <dlfcn.h>

#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <cstring>

#include "pengvin_mod.h"

namespace {
int bools = 0, hooks = 0, calls = 0, reads = 0;
pengvin_hook_callback_fn asks = nullptr;
pengvin_hook_callback_fn hook = nullptr;
const uint64_t* gate = nullptr;
const uint64_t* wheelGate = nullptr;
int watches = 0;
}  // namespace

bool off = false;

int main(int argc, char** argv) {
    assert(argc == 2);
    void* lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    assert(lib);
    auto entry = reinterpret_cast<pengvin_mod_entry_fn>(dlsym(lib, "pengvin_mod_entry"));
    assert(entry);
    static uint8_t fake[16];
    static pengvin_host_api_t host{};
    pengvin_mod_callbacks_t cb{};
    cb.size = sizeof cb;
    host.abi_version = PENGVIN_MOD_ABI_VERSION;
    host.size = offsetof(pengvin_host_api_t, hooks);
    assert(!entry(&host, &cb));  // too old a host
    host.size = sizeof host;
    host.title_base = reinterpret_cast<uintptr_t>(fake) - 0xAB760C8;  // so the player's vehicle pointer is ours
    host.title_timestamp = 0x6AF783D4u;
    host.title_image_size = 0x0B06D000u;
    host.log = [](uintptr_t, pengvin_log_level_t, pengvin_utf8_t m) { std::printf("log: %.*s\n", int(m.len), reinterpret_cast<const char*>(m.data)); };
    host.config.register_bool = [](uintptr_t, pengvin_utf8_t key, pengvin_utf8_t label, pengvin_utf8_t, bool def, pengvin_config_bool_fn fn, uintptr_t user) -> pengvin_config_id_t {
        std::printf("setting %.*s: %.*s (%s)\n", int(key.len), reinterpret_cast<const char*>(key.data), int(label.len), reinterpret_cast<const char*>(label.data), def ? "on" : "off");
        assert(fn && user);
        return pengvin_config_id_t(++bools);
    };
    host.config.register_button = [](uintptr_t, pengvin_utf8_t, pengvin_utf8_t, pengvin_utf8_t, pengvin_config_button_fn fn, uintptr_t) { assert(fn); return pengvin_config_id_t(100); };
    host.config.get_bool = [](uintptr_t, pengvin_config_id_t id) { return id < 5 && !off; };
    host.hooks.stage_entry = [](uintptr_t, uintptr_t a, const uint8_t* e, size_t n, pengvin_hook_callback_fn before, pengvin_hook_callback_fn after, uintptr_t, const uint64_t* g) {
        if (a == host.title_base + 0x27AB6C0 || a == host.title_base + 0x1AD8AB0) return n >= 5 && before && !after;
        if (a == host.title_base + 0x1CF4740) {  // taking the headphones off: never without asking about a radio
            assert(n == 8 && e[0] == 0x41 && e[7] == 0x53 && before && !after && g && *g == !off);  // the option holds before the first tick
            pengvin_regs_t c{};
            c.rcx = 7, before(0, &c);
            assert(c.rcx == 7 && c.rdx && *reinterpret_cast<const uint32_t*>(c.rdx + 0x9C) == 0x1FFFF);
            c.rdx = 9, before(0, &c), assert(c.rdx == 9);
            return true;
        }
        assert(a == host.title_base + 0x5123680 && n == 7 && e[0] == 0x48 && before && !after && g);
        hook = before, gate = g, ++hooks;
        return true;
    };
    host.hooks.stage_call = [](uintptr_t, uintptr_t site, uintptr_t target, pengvin_hook_callback_fn before, pengvin_hook_callback_fn after, uintptr_t, const uint64_t* g, bool skip) {
        if (site == host.title_base + 0x1CF481F) return target == host.title_base + 0x1AD8AB0 && before && after && g && !*g && !skip;  // only while putting them on
        assert((site == host.title_base + 0x4C0C374 || site == host.title_base + 0x1CF475A) && target == host.title_base + 0x5123680 && !before && after && g && !skip);
        if (site == host.title_base + 0x1CF475A) assert(*g == !off);  // the title itself, getting in
        else wheelGate = g;                                           // the radio wheel
        asks = after, ++calls;
        return true;
    };
    host.natives.invoke = [](uint64_t, const uint64_t*, size_t, uint64_t*, size_t) { assert(!"no natives on unknown code"); return false; };
    host.native_watch.watch = [](uintptr_t, const pengvin_native_watch_desc_t* d) {
        assert(d->size == sizeof *d && d->pre && !d->post && (d->hash == 0x28E82D6395957260 || d->hash == 0x015459341C6A1F83));
        const uint64_t args[2] = {1, 2};
        assert(!d->pre(d->user, d->hash, args, 2, nullptr));  // the title's call goes ahead
        return uint64_t(++watches);
    };
    host.memory.read = [](uintptr_t, uint8_t* out, size_t n) { ++reads; std::memset(out, 0xCC, n); return true; };
    host.memory.call_win64 = [](uintptr_t, const uint64_t*, size_t, uint64_t*, uint32_t*) { assert(!"no title calls on unknown code"); return false; };
    assert(entry(&host, &cb) && cb.tick && bools == 8 && hooks == 1 && calls == 2 && *gate == 0);
    for (int f = 0; f < 90; ++f) cb.tick(cb.user, uint32_t(f), 1.0 / 30, f > 10);
    assert(reads == 1 && *gate == 0);  // the option is off: the hook never runs
    const uint64_t mine = 0x1234560;
    std::memcpy(fake, &mine, 8);
    pengvin_regs_t r{};
    r.rcx = mine, hook(0, &r), assert(r.rcx == 0);          // the player's vehicle: "no vehicle, no radio"
    r.rcx = mine + 8, hook(0, &r), assert(r.rcx == mine + 8);  // anyone else's: untouched
    r.rax = 0xFF01, asks(0, &r), assert(r.rax == 0xFF00);
    assert(watches == 2 && wheelGate && !*wheelGate);  // it hears that the car has a radio
    off = true; bools = hooks = calls = 0;
    assert(entry(&host, &cb) && hooks == 1 && calls == 2);  // all options off: every gate is shut
    std::puts("pengvin_load_test: ok");
}
