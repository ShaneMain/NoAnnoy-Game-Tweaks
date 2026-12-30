// Seamless Radio for PengVIn: a native mod (ABI v1). Settings: Pause > PengVIn > Mods > Seamless Radio.
#include <cstddef>
#include <ctime>
#include <cstdio>
#include <cstring>

#include "pengvin_mod.h"
#include "radio_core.h"

namespace {

constexpr uint32_t kTitleTimestamp = 0x6AF783D4u, kTitleImageSize = 0x0B06D000u;  // title build 1.0.2.1
constexpr uintptr_t kHasRadio = 0x5123680, kPlayerVehicle = 0xAB760C8;
// The same question from the title itself, getting in, which takes the headphones off when the answer is yes, and from the
// radio wheel, which then controls the car's radio, not the headphones'.
constexpr uintptr_t kAsks[] = {0x1CF475A, 0x4C0C374};
// What the story script calls while the items wheel shows, and to take one item off. Pickups and scenes do the latter too.
constexpr uint64_t GET_HASH_OF_THIS_SCRIPT_NAME = 0xA3D9B69F43D36D80, DOES_OUTFIT_EXIST = 0x28E82D6395957260, REMOVE_OUTFIT_COLLECTION_ITEM = 0x015459341C6A1F83;
// The title's own way of taking them off (ped, vehicle). Put straight into a vehicle, as when a save loads, it is called with
// no vehicle, and then doesn't ask about a radio.
constexpr uintptr_t kTakeOff = 0x1CF4740;
constexpr uint8_t kTakeOffHead[] = {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53};
constexpr uint8_t kHasRadioHead[] = {0x48, 0x83, 0xEC, 0x28, 0x48, 0x85, 0xC9};

const pengvin_host_api_t* g_host = nullptr;
radio::Radio* g_mod = nullptr;
double g_now = 0;
uint64_t g_keep = 0;  // gate: earbuds in, and playing on in the car, by option or until it takes over
uint64_t g_worn = 0;  // gate: the option to leave them on. Not whether they are: loading a save in a car takes them off at once

bool callNative(uint64_t id, const uint64_t* args, size_t argc, uint64_t* ret, size_t retc) {
    uint64_t scratch[2];
    return g_host->natives.invoke(id, args, argc, ret ? ret : scratch, ret ? retc : 0);
}
bool readTitle(uintptr_t addr, void* out, size_t len) { return g_host->memory.read(addr, static_cast<uint8_t*>(out), len); }
bool callTitle(uintptr_t func, const uint64_t* args, size_t argc, uint64_t* rax) {
    uint32_t signal = 0;
    return g_host->memory.call_win64(func, args, argc, rax, &signal) && signal == 0;
}
pengvin_utf8_t utf8(const char* s) { return {reinterpret_cast<const uint8_t*>(s), std::strlen(s)}; }
void log(const char* text) { g_host->log(g_host->ctx, PENGVIN_LOG_INFO, utf8(text)); }

// "Does this vehicle have a radio?" With no vehicle the title answers no, and then treats the car as it does a bicycle.
void beforeHasRadio(uintptr_t, pengvin_regs_t* r) noexcept {
    if (r->rcx && r->rcx == *reinterpret_cast<const volatile uint64_t*>(g_host->title_base + kPlayerVehicle)) r->rcx = 0;
}

// Told there is no radio, the title leaves the headphones on, though it still mutes them for the car's radio, and the
// radio wheel controls them: only while they have the music.
uint64_t g_earsPlay = 0;  // gate
void afterAsks(uintptr_t, pengvin_regs_t* r) noexcept { r->rax &= ~uint64_t(0xFF); }

// With no vehicle, one that doesn't exist: the title then asks, and is told there is no radio.
alignas(16) uint8_t g_noVehicle[0x100];
bool puttingOn();
void beforeTakeOff(uintptr_t, pengvin_regs_t* r) noexcept {
    if (!r->rdx && !puttingOn()) r->rdx = reinterpret_cast<uintptr_t>(g_noVehicle);
}

// Who took the headphones out of what the character wears. Gone without either of these, they went with a whole outfit.
// Putting one on (+0x2772770) is not hooked: other mods check that code and do without it if it was changed.
constexpr uint32_t kHeadphones = 0xBCC9A791;  // their tag
struct Watched { uintptr_t rva; uint8_t head[6]; size_t size; const char* what; };
constexpr Watched kWatched[] = {{0x27AB6C0, {0x41, 0x56, 0x56, 0x57, 0x55, 0x53}, 6, "taken off"},
                                {0x1AD8AB0, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55}, 6, "left out of an outfit"}};
struct Change { uint64_t from, at; };
Change g_changes[2];
bool g_watching = false;  // both hooked
const uint64_t g_always = 1;
uint64_t milliseconds() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return uint64_t(t.tv_sec) * 1000 + uint64_t(t.tv_nsec) / 1000000;
}
void beforeChange(uintptr_t which, pengvin_regs_t* r) noexcept {
    if (puttingOn() || uint32_t(r->rdx) != kHeadphones) return;
    __atomic_store_n(&g_changes[which].from, r->ret, __ATOMIC_RELAXED);
    __atomic_store_n(&g_changes[which].at, milliseconds(), __ATOMIC_RELAXED);
}
bool reclothed() {
    const auto lately = [](int i) {
        const uint64_t at = __atomic_load_n(&g_changes[i].at, __ATOMIC_RELAXED);  // before the clock: never later than it
        return __atomic_load_n(&g_changes[i].from, __ATOMIC_RELAXED) && milliseconds() - at < 2000;
    };
    return g_watching && !lately(0) && !lately(1);
}
// Taken off in the items wheel: they stay off. Taken off by the same script without the wheel: the game's doing.
constexpr uint64_t kWheelShown = 15000;
uint32_t g_pair = 0, g_asker = 0;  // g_asker: the script that last asked for them
bool g_held = false;
unsigned g_refused = 0;
radio::Grip g_grip;
uint64_t g_wheelAt = 0, g_scriptOff = 0, g_wheelOff = 0;  // the wheel last seen; the pair last taken off by a script, and by the player
bool beforeOutfitAsked(uintptr_t, uint64_t, const uint64_t*, uint32_t, uint64_t*) noexcept {
    __atomic_store_n(&g_wheelAt, milliseconds(), __ATOMIC_RELAXED);
    return false;
}
bool beforeRemoveItem(uintptr_t, uint64_t, const uint64_t* args, uint32_t argc, uint64_t* results) noexcept {
    const uint32_t pair = __atomic_load_n(&g_pair, __ATOMIC_RELAXED);
    if (argc < 2 || !pair || uint32_t(args[1]) != pair) return false;
    const uint64_t t = milliseconds(), wheel = __atomic_load_n(&g_wheelAt, __ATOMIC_RELAXED);
    __atomic_store_n(&g_scriptOff, t, __ATOMIC_RELAXED);
    const bool player = wheel && t - wheel < kWheelShown;
    if (player) __atomic_store_n(&g_wheelOff, t, __ATOMIC_RELAXED);
    uint64_t script[2] = {0, 0};
    callNative(GET_HASH_OF_THIS_SCRIPT_NAME, nullptr, 0, script, 2);
    __atomic_store_n(&g_asker, uint32_t(script[0]), __ATOMIC_RELAXED);
    if (!results || !g_grip.refuse(t, __atomic_load_n(&g_held, __ATOMIC_RELAXED), player)) return false;
    results[0] = 1;  // as if done: they stay in the outfit
    __atomic_fetch_add(&g_refused, 1u, __ATOMIC_RELAXED);
    return true;
}
bool byPlayer() {
    const uint64_t at = __atomic_load_n(&g_wheelOff, __ATOMIC_RELAXED);
    return at && milliseconds() - at < 3000;
}
bool byGame() {
    const uint64_t at = __atomic_load_n(&g_scriptOff, __ATOMIC_RELAXED);
    return at && milliseconds() - at < 3000 && !byPlayer();
}
void tellChanges() {
    const uint64_t off = __atomic_load_n(&g_scriptOff, __ATOMIC_RELAXED), wheel = __atomic_load_n(&g_wheelAt, __ATOMIC_RELAXED);
    if (off && milliseconds() - off < 3000) {
        char text[128];
        if (byPlayer()) std::snprintf(text, sizeof text, "Seamless Radio: headphones taken off in the items wheel (seen %.1f s before): they stay off", double(off - wheel) / 1000);
        else std::snprintf(text, sizeof text, "Seamless Radio: headphones taken off by a script, not in the items wheel (last seen %.0f s before)", wheel ? double(off - wheel) / 1000 : -1.0);
        log(text);
        std::snprintf(text, sizeof text, "Seamless Radio: it was script %08X", __atomic_load_n(&g_asker, __ATOMIC_RELAXED));
        return log(text);
    }
    if (reclothed()) log("Seamless Radio: headphones gone: with a change of clothes");
    for (size_t i = 0; i < 2; ++i) {
        const uint64_t from = __atomic_load_n(&g_changes[i].from, __ATOMIC_RELAXED), at = __atomic_load_n(&g_changes[i].at, __ATOMIC_RELAXED), ago = milliseconds() - at;
        if (!from || ago > 5000) continue;
        char text[128];
        std::snprintf(text, sizeof text, "Seamless Radio: headphones gone: %s %u ms before, by +0x%zX", kWatched[i].what, unsigned(ago), size_t(from - g_host->title_base));
        log(text);
    }
}

// Putting them on: the title's own way of taking them off copies the outfit, takes them out, and puts it on. With this
// call of it, the pair goes into the copy instead, and the title does the rest.
constexpr uintptr_t kTakeOut = 0x1CF481F, kTakeOutOf = 0x1AD8AB0, kAddItem = 0x3EB9560;
constexpr uint8_t kAddItemHead[] = {0x48, 0x83, 0xEC, 0x28, 0x41, 0x89, 0xC8, 0x31};
uint64_t g_putting = 0;  // gate
bool g_canPut = false;
thread_local uint64_t t_pair = 0;
thread_local uint32_t t_outfit = 0;
thread_local bool t_added = false;
void beforeTakeOut(uintptr_t, pengvin_regs_t* r) noexcept { t_outfit = uint32_t(r->rcx); }
void afterTakeOut(uintptr_t, pengvin_regs_t* r) noexcept {
    if (!t_pair) return;
    using Add = uint8_t(__attribute__((ms_abi)) *)(uint32_t, uint64_t);
    t_added = reinterpret_cast<Add>(g_host->title_base + kAddItem)(t_outfit, t_pair) != 0;
    r->rax = (r->rax & ~uint64_t(0xFF)) | t_added;  // "changed": put it on
}
bool puttingOn() { return t_pair != 0; }
bool putOn(uintptr_t ped, uint64_t pair) {
    uint8_t head[sizeof kAddItemHead];
    if (!g_canPut || !readTitle(g_host->title_base + kAddItem, head, sizeof head) || std::memcmp(head, kAddItemHead, sizeof head)) return false;
    const uint64_t a[2] = {ped, 0};
    uint64_t rax = 0;
    t_pair = pair, t_added = false;
    __atomic_store_n(&g_putting, uint64_t(1), __ATOMIC_SEQ_CST);
    const bool ok = callTitle(g_host->title_base + kTakeOff, a, 2, &rax);
    __atomic_store_n(&g_putting, uint64_t(0), __ATOMIC_SEQ_CST);
    t_pair = 0;
    return ok && t_added;
}

// Which headphones each character wore last: "model pair on" lines in the mod's data folder.
struct Kept { uint32_t who; uint64_t pair; bool on; };
Kept g_kept[8];
size_t g_keptCount = 0;
char g_keptFile[1024] = "", g_keptNext[1032];
void loadKept() {
    if (!g_host->data_dir.data || !g_host->data_dir.len) return;
    const int n = std::snprintf(g_keptFile, sizeof g_keptFile, "%.*s/headphones.txt", int(g_host->data_dir.len), reinterpret_cast<const char*>(g_host->data_dir.data));
    if (size_t(n) >= sizeof g_keptFile) {
        g_keptFile[0] = 0;
        return;
    }
    std::snprintf(g_keptNext, sizeof g_keptNext, "%s.new", g_keptFile);
    if (FILE* f = std::fopen(g_keptFile, "r")) {
        unsigned who, on;
        unsigned long long pair;
        while (g_keptCount < 8 && std::fscanf(f, "%x %llx %u", &who, &pair, &on) == 3)
            if (who && pair) g_kept[g_keptCount++] = {who, pair, on != 0};
        std::fclose(f);
    }
}
bool recall(uint32_t who, uint64_t* pair, bool* on) {
    for (size_t i = 0; i < g_keptCount; ++i)
        if (g_kept[i].who == who) return *pair = g_kept[i].pair, *on = g_kept[i].on, true;
    return false;
}
void remember(uint32_t who, uint64_t pair, bool on) {
    size_t i = 0;
    while (i < g_keptCount && g_kept[i].who != who) ++i;
    if (i == 8) return;
    if (i == g_keptCount) ++g_keptCount;
    g_kept[i] = {who, pair, on};
    if (!g_keptFile[0]) return;
    FILE* f = std::fopen(g_keptNext, "w");
    if (!f) return;
    for (size_t k = 0; k < g_keptCount; ++k) std::fprintf(f, "%08x %016llx %u\n", g_kept[k].who, static_cast<unsigned long long>(g_kept[k].pair), unsigned(g_kept[k].on));
    if (std::fclose(f) == 0) std::rename(g_keptNext, g_keptFile);
}

bool g_asked = false;
void onPutOn(uintptr_t, pengvin_config_id_t) noexcept { __atomic_store_n(&g_asked, true, __ATOMIC_RELAXED); }

void onBool(uintptr_t user, pengvin_config_id_t, bool value) noexcept { *reinterpret_cast<bool*>(user) = value; }

void onTick(uintptr_t, uint32_t, double dt, bool ready) noexcept {
    g_now += dt;
    const bool had = g_mod->wearing();
    g_mod->tick(g_now, ready);
    if (ready && had && !g_mod->wearing()) tellChanges();
    if (ready && __atomic_exchange_n(&g_asked, false, __ATOMIC_RELAXED) && !g_mod->putOnNow())
        g_host->toast(g_host->ctx, utf8("Wear headphones once first: this puts the last pair back on"), 5000);
    const auto& s = g_mod->set;
    if (const unsigned n = __atomic_exchange_n(&g_refused, 0u, __ATOMIC_RELAXED)) {
        char text[128];
        std::snprintf(text, sizeof text, "Seamless Radio: script %08X wanted the headphones off: refused (%u)", __atomic_load_n(&g_asker, __ATOMIC_RELAXED), n);
        log(text);
    }
    __atomic_store_n(&g_held, ready && s.holdOn && g_mod->held(), __ATOMIC_RELAXED);
    __atomic_store_n(&g_pair, uint32_t(g_mod->pair()), __ATOMIC_RELAXED);
    __atomic_store_n(&g_earsPlay, uint64_t((s.keepEars && !g_mod->story()) || (s.stayOn && g_mod->onDemand())), __ATOMIC_RELAXED);
    __atomic_store_n(&g_worn, uint64_t((s.stayOn || s.keepEars) && !g_mod->story()), __ATOMIC_RELAXED);
    __atomic_store_n(&g_keep, uint64_t(ready && g_mod->wearing() && (s.keepEars || g_mod->bridging())), __ATOMIC_RELAXED);
}

void addBool(const char* key, const char* label, const char* text, bool& value) {
    const auto& c = g_host->config;
    const auto id = c.register_bool(c.ctx, utf8(key), utf8(label), utf8(text), value, onBool, reinterpret_cast<uintptr_t>(&value));
    if (id) value = c.get_bool(c.ctx, id);
}

}  // namespace

// Called by the exported pengvin_mod_entry (lib.rs).
extern "C" bool mod_entry(const pengvin_host_api_t* host, pengvin_mod_callbacks_t* callbacks) {
    if (!host || !callbacks || host->abi_version != PENGVIN_MOD_ABI_VERSION ||
        host->size < offsetof(pengvin_host_api_t, hooks) + sizeof(pengvin_hooks_api_t) ||
        callbacks->size < sizeof(pengvin_mod_callbacks_t))
        return false;
    g_host = host;
    const bool build = host->title_timestamp == kTitleTimestamp && host->title_image_size == kTitleImageSize;
    static radio::Radio mod({callNative, readTitle, callTitle, build ? host->title_base : 0, log, putOn, recall, remember, byPlayer, reclothed, byGame});
    loadKept();
    g_mod = &mod;
    addBool("to_car", "Earbuds to car", "Getting in, the car's radio takes over the station your earbuds were playing.", mod.set.toCar);
    addBool("to_earbuds", "Car to earbuds", "Getting out, your earbuds take over the car's station. Needs earbuds or headphones on your character.", mod.set.toEars);
    addBool("stay_on", "Headphones stay on", "Your character no longer takes headphones off in cars. The car's radio still plays.", mod.set.stayOn);
    addBool("put_back", "Put headphones back on", "Taken off by the game (buildings, outfits, vehicles, cutscenes) or missing from a save, they go back on outside.", mod.set.putBack);
    addBool("hold_on", "Game can't take headphones off", "Outside and in play, only you take them off, in the items wheel. Off: the game may, and they go back on afterwards.", mod.set.holdOn);
    addBool("on_exit", "Put headphones on when getting out", "Getting out of a vehicle without headphones, your character puts the last pair on and the music carries on.", mod.set.onExit);
    const auto& c = host->config;
    c.register_button(c.ctx, utf8("put_on"), utf8("Put headphones on now"), utf8("The last pair your character wore, even if it is gone from the inventory. They go on outside, on foot."), onPutOn, 0);
    addBool("missions", "Also on missions", "Off: on a mission the game decides about the radio and your headphones, so no music plays over the dialogue. They go back on afterwards.", mod.set.missions);
    addBool("keep_earbuds", "Keep earbuds in", "Your earbuds stay in and keep playing in cars, and the car's radio stays off.", mod.set.keepEars);
    g_earsPlay = uint64_t(mod.set.keepEars);
    g_worn = uint64_t(mod.set.stayOn || mod.set.keepEars);  // before the first tick: a save may load in a car
    if (build && !host->hooks.stage_entry(host->hooks.ctx, host->title_base + kHasRadio, kHasRadioHead, sizeof kHasRadioHead,
                                          beforeHasRadio, nullptr, 0, &g_keep))
        log("Seamless Radio: another mod has the title's radio check: \"Keep earbuds in\" won't work");
    *reinterpret_cast<uint32_t*>(g_noVehicle + 0x9C) = 0x1FFFF;
    if (build && !host->hooks.stage_entry(host->hooks.ctx, host->title_base + kTakeOff, kTakeOffHead, sizeof kTakeOffHead, beforeTakeOff, nullptr, 0, &g_worn))
        log("Seamless Radio: another mod has the way headphones come off: they may when a save loads in a car");
    g_canPut = build && host->hooks.stage_call(host->hooks.ctx, host->title_base + kTakeOut, host->title_base + kTakeOutOf, beforeTakeOut, afterTakeOut, 0, &g_putting, false);
    if (build && !g_canPut) log("Seamless Radio: another mod has the way headphones come off: they aren't put back on");
    g_watching = build;
    for (size_t i = 0; build && i < 2; ++i)
        g_watching = host->hooks.stage_entry(host->hooks.ctx, host->title_base + kWatched[i].rva, kWatched[i].head, kWatched[i].size, beforeChange, nullptr, i, &g_always) && g_watching;
    for (uintptr_t site : kAsks)
        if (build && !host->hooks.stage_call(host->hooks.ctx, host->title_base + site, host->title_base + kHasRadio, nullptr, afterAsks, 0, site == kAsks[0] ? &g_worn : &g_earsPlay, false))
            log("Seamless Radio: another mod has a check for the car's radio: headphones may come off in cars, as usual");
    if (build && host->size >= offsetof(pengvin_host_api_t, native_watch) + sizeof(pengvin_native_watch_api_t) && host->native_watch.watch) {
        const auto& n = host->native_watch;
        const pengvin_native_watch_desc_t asked{sizeof asked, DOES_OUTFIT_EXIST, beforeOutfitAsked, nullptr, 0};
        const pengvin_native_watch_desc_t removes{sizeof removes, REMOVE_OUTFIT_COLLECTION_ITEM, beforeRemoveItem, nullptr, 0};
        if (!n.watch(n.ctx, &asked) || !n.watch(n.ctx, &removes)) log("Seamless Radio: the items wheel can't be watched: headphones taken off there may go back on once");
    }
    callbacks->tick = onTick;
    log(build ? "Seamless Radio " MOD_VERSION " loaded (game build 1.0.2.1)"
              : "Seamless Radio " MOD_VERSION " loaded, but this isn't game build 1.0.2.1: it stays off");
    return true;
}
