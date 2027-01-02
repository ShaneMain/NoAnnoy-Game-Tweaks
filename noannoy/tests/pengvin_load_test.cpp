// Loads the built NoAnnoy with a fake host: all five parts, one settings page, on a title whose code doesn't match.
#include <dlfcn.h>

#undef NDEBUG
#include <cassert>
#include <cstddef>
#include <cstdio>
#include <map>
#include <set>
#include <string>

#include "pengvin_mod.h"

namespace {
std::set<std::string> keys, labels, hooks;
std::map<std::string, long> defaults;
std::string logs;
int headings = 0;
std::string str(pengvin_utf8_t t) { return {reinterpret_cast<const char*>(t.data), t.len}; }
pengvin_config_id_t add(pengvin_utf8_t key, pengvin_utf8_t label) {
    std::printf("%-22s %s\n", str(key).c_str(), str(label).c_str());
    assert(keys.insert(str(key)).second && labels.insert(str(label)).second);
    return pengvin_config_id_t(keys.size());
}
}  // namespace

int main(int argc, char** argv) {
    assert(argc == 2);
    void* lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    assert(lib);
    auto entry = reinterpret_cast<pengvin_mod_entry_fn>(dlsym(lib, "pengvin_mod_entry"));
    assert(entry);
    static pengvin_host_api_t host{};
    pengvin_mod_callbacks_t cb{};
    cb.size = sizeof cb;
    host.abi_version = PENGVIN_MOD_ABI_VERSION;
    host.size = 64;
    assert(!entry(&host, &cb));  // too old a host
    host.size = offsetof(pengvin_host_api_t, memory_ext) + sizeof(pengvin_memory_ext_api_t);  // the oldest that will do
    host.title_base = 0x140000000ull;
    host.title_timestamp = 0x6AF783D4u;
    host.title_image_size = 0x0B06D000u;
    host.log = [](uintptr_t, pengvin_log_level_t, pengvin_utf8_t m) { logs += str(m) + "\n"; };
    host.toast = [](uintptr_t, pengvin_utf8_t, uint32_t) {};
    host.config.register_bool = [](uintptr_t, pengvin_utf8_t k, pengvin_utf8_t l, pengvin_utf8_t, bool v, pengvin_config_bool_fn, uintptr_t) { defaults[str(k)] = v; return add(k, l); };
    host.config.register_int = [](uintptr_t, pengvin_utf8_t k, pengvin_utf8_t l, pengvin_utf8_t, int64_t v, int64_t, int64_t, int64_t, pengvin_config_int_fn, uintptr_t) { defaults[str(k)] = long(v); return add(k, l); };
    host.config.register_choice = [](uintptr_t, pengvin_utf8_t k, pengvin_utf8_t l, pengvin_utf8_t, const pengvin_utf8_t*, size_t, uint32_t v, pengvin_config_choice_fn, uintptr_t) { defaults[str(k)] = v; return add(k, l); };
    host.config.register_button = [](uintptr_t, pengvin_utf8_t k, pengvin_utf8_t l, pengvin_utf8_t, pengvin_config_button_fn fn, uintptr_t) { assert(fn); ++headings; return add(k, l); };
    host.config.get_bool = [](uintptr_t, pengvin_config_id_t) { return true; };
    host.config.get_int = [](uintptr_t, pengvin_config_id_t) { return int64_t(20); };
    host.config.get_choice = [](uintptr_t, pengvin_config_id_t) { return uint32_t(1); };
    host.actions.register_action = [](uintptr_t, const pengvin_action_desc_t*) { return pengvin_action_id_t(1); };
    host.actions_ext.is_down = [](uintptr_t, pengvin_action_id_t) { return false; };
    host.input.is_key_down = [](uint8_t) { return false; };
    host.input.pad_state = [](uint32_t, pengvin_pad_t*) { return false; };
    host.hooks.stage_entry = [](uintptr_t, uintptr_t a, const uint8_t*, size_t, pengvin_hook_callback_fn, pengvin_hook_callback_fn, uintptr_t, const uint64_t*) { return hooks.insert(std::to_string(a)).second; };
    host.hooks.stage_call = [](uintptr_t, uintptr_t a, uintptr_t, pengvin_hook_callback_fn, pengvin_hook_callback_fn, uintptr_t, const uint64_t*, bool) { return hooks.insert(std::to_string(a)).second; };
    host.world.register_pre_upscale = [](uintptr_t, pengvin_pre_upscale_hook_fn, uintptr_t) { return uint64_t(1); };
    host.natives.invoke = [](uint64_t, const uint64_t*, size_t, uint64_t* r, size_t n) { for (size_t i = 0; r && i < n; ++i) r[i] = 0; return true; };
    host.memory.read = [](uintptr_t, uint8_t* out, size_t n) { for (size_t i = 0; i < n; ++i) out[i] = 0xCC; return true; };
    host.memory.write = [](uintptr_t, const uint8_t*, size_t) { assert(!"no writes on unknown code"); return false; };
    host.memory.call_win64 = [](uintptr_t, const uint64_t*, size_t, uint64_t*, uint32_t*) { assert(!"no title calls on unknown code"); return false; };
    assert(entry(&host, &cb) && !keys.count("bret_enabled") && keys.size() == 48 && logs.find("needs a newer PengVIn") != std::string::npos);  // the rest still works
    int radio = 0;
    for (const auto& [k, v] : defaults) if (!k.rfind("radio_", 0)) ++radio, assert(!v);  // experimental: off as installed
    assert(radio == 8);
    keys.clear(), labels.clear(), hooks.clear(), defaults.clear(), logs.clear(), headings = 0;
    host.size = sizeof host;
    static std::set<uint64_t> watched;
    host.native_watch.watch = [](uintptr_t, const pengvin_native_watch_desc_t* d) { assert(watched.insert(d->hash).second); return uint64_t(watched.size()); };
    assert(entry(&host, &cb) && cb.tick && !cb.overlay && cb.on_mouse && !cb.on_mouse(cb.user, PENGVIN_MOUSE_RIGHT, 0, 0, 0));
    assert(!hooks.count(std::to_string(host.title_base + 0x2772770)));  // other mods check that code
    for (const char* k : {"style", "full_speed", "radio_stay_on", "radio_put_on", "radio_on_exit", "food_buffs", "food_keep_focus", "bret_enabled", "bret_icons", "raids_enabled"}) assert(keys.count(k));
    for (const auto& [k, v] : defaults) std::printf("default %s = %ld\n", k.c_str(), v);
    assert(headings == 9 && keys.size() == 56 && watched.size() == 9);
    for (const char* p : {"Leonida Senses", "Seamless Radio", "Well Fed", "Bret Buys It All", "No Raid Cops"}) assert(logs.find(p) != std::string::npos);
    for (int f = 0; f < 90; ++f) cb.tick(cb.user, uint32_t(f), 1.0 / 30, f > 10);
    std::printf("%zu rows, pengvin_load_test: ok\n", keys.size());
}
