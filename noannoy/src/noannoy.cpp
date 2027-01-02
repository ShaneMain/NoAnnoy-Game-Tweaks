// NoAnnoy for PengVIn: the five parts as one mod (ABI v1). Settings: Pause > PengVIn > Mods > NoAnnoy.
// Each part is the mod in its own folder; here they get one settings page, with their keys kept apart.
#include <cstddef>
#include <cstdio>
#include <cstring>

#include "pengvin_mod.h"

extern "C" {
bool senses_entry(const pengvin_host_api_t* host, pengvin_mod_callbacks_t* callbacks);
bool radio_entry(const pengvin_host_api_t* host, pengvin_mod_callbacks_t* callbacks);
bool food_entry(const pengvin_host_api_t* host, pengvin_mod_callbacks_t* callbacks);
bool raids_entry(const pengvin_host_api_t* host, pengvin_mod_callbacks_t* callbacks);
bool bret_entry(const pengvin_host_api_t* host, pengvin_mod_callbacks_t* callbacks);
}

namespace {

struct Part { bool (*entry)(const pengvin_host_api_t*, pengvin_mod_callbacks_t*); const char* key; bool optional; };  // optional: needs a newer PengVIn (ABI v1.6)
constexpr Part kParts[] = {{senses_entry, "", false}, {food_entry, "food_", false}, {radio_entry, "radio_", false}, {bret_entry, "bret_", true}, {raids_entry, "raids_", false}};
constexpr size_t kCount = sizeof kParts / sizeof *kParts;

// PengVIn gives a mod one flat page, in the order things are registered. Rows that do nothing head the groups.
struct Heading { const char *before, *key, *label, *text; };
constexpr Heading kHeadings[] = {
    {"outlines", "h_look", "- - -  HIGHLIGHTS  - - -", "Nearby loot, doors and usable things stand out without Focus. Never in a fight, a cutscene or a vehicle."},
    {"range", "h_what", "- - -  WHAT TO HIGHLIGHT  - - -", "Which things, and how far away."},
    {"dots", "h_dots", "- - -  MINIMAP BLIPS  - - -", "Loot on the minimap."},
    {"full_speed", "h_focus", "- - -  FOCUS  - - -", "How Focus works outside fights."},
    {"food_buffs", "h_food", "- - -  FOOD  - - -", "Eating and drinking."},
    {"radio_to_car", "h_radio", "- - -  RADIO (EXPERIMENTAL)  - - -", "One station for your car and your headphones. Experimental, so all of it is off until you switch it on."},
    {"bret_enabled", "h_bret", "- - -  HUNTING  - - -", "Selling animals to Bret."},
    {"raids_enabled", "h_raids", "- - -  HIDEOUT RAIDS  - - -", "Police during gang hideout raids."},
};
constexpr const char* kLabels[][2] = {
    {"outlines", "Show highlights"}, {"style", "Style"}, {"line_colour", "Outline colour"}, {"thickness", "Outline thickness"},
    {"sweep_colour", "Sweep colour"}, {"brightness", "Sweep brightness"},
    {"range", "Range (metres)"}, {"usable", "Doors and usable things"}, {"cash", "Cash"}, {"drugs", "Drugs"}, {"valuables", "Valuables"}, {"weapons", "Weapons"},
    {"dots", "Show loot on the minimap"}, {"blip_size", "Blip size"}, {"blip_colour", "Blip colour"}, {"blip_most", "Most blips at once"},
    {"markers", "Also a dot on the loot itself"},
    {"full_speed", "No slow motion"}, {"slow_driving", "But slow while driving"}, {"slow_aiming", "And slow while aiming"}, {"no_limit", "No time limit"}, {"hold", "Hold L3 + R3 to use"}, {"sprint", "Sprint without ending it"},
    {"focus_music", "Keep the music on"}, {"slow_music", "Also in slow motion"}, {"no_tint", "No grey screen"},
    {"food_keep_focus", "Drains only in combat"},
    {"food_buffs", "Buffs always on"}, {"food_no_hunger", "No hunger"},
    {"radio_to_car", "Headphones to car"}, {"radio_to_earbuds", "Car to headphones"}, {"radio_stay_on", "Headphones stay on in cars"},
    {"radio_put_back", "Put headphones back on"}, {"radio_on_exit", "Put them on when getting out"}, {"radio_missions", "Also on missions"}, {"radio_keep_earbuds", "Headphones replace the car radio"},
    {"bret_enabled", "Bret buys it all"}, {"bret_no_wait", "No wait between photos"}, {"bret_full_price", "Full price at his counter"}, {"bret_small", "Small animals by photo"},
    {"bret_keep_unpaid", "Never lose an unpaid animal"}, {"bret_no_phone", "Photo button never opens the phone"}, {"bret_icons", "Camera icons"},
    {"raids_enabled", "No police"}, {"raids_notify", "Notify when a raid starts"},
};
bool same(pengvin_utf8_t a, const char* b) { return std::strlen(b) == a.len && !std::memcmp(b, a.data, a.len); }
pengvin_utf8_t utf8(const char* s) { return {reinterpret_cast<const uint8_t*>(s), std::strlen(s)}; }
void onHeading(uintptr_t, pengvin_config_id_t) noexcept {}
pengvin_utf8_t labelFor(pengvin_utf8_t key, pengvin_utf8_t own) {
    for (const auto& l : kLabels)
        if (same(key, l[0])) return utf8(l[1]);
    return own;
}

const pengvin_host_api_t* g_real = nullptr;
pengvin_host_api_t g_host;  // the real one, but for registering settings
const Part* g_part = nullptr;  // whose entry is running
pengvin_mod_callbacks_t g_parts[kCount];

// PREFIX + TEXT, for the length of a call. PengVIn copies what it is given.
struct Joined {
    char buf[96];
    pengvin_utf8_t text;
    Joined(const char* prefix, pengvin_utf8_t t) {
        const int n = std::snprintf(buf, sizeof buf, "%s%.*s", prefix, int(t.len), reinterpret_cast<const char*>(t.data));
        text = {reinterpret_cast<const uint8_t*>(buf), size_t(n) < sizeof buf ? size_t(n) : sizeof buf - 1};
    }
};

void heading(pengvin_utf8_t key) {
    for (const Heading& h : kHeadings)
        if (same(key, h.before)) g_real->config.register_button(g_real->config.ctx, utf8(h.key), utf8(h.label), utf8(h.text), onHeading, 0);
}

pengvin_config_id_t regBool(uintptr_t ctx, pengvin_utf8_t key, pengvin_utf8_t label, pengvin_utf8_t text, bool def, pengvin_config_bool_fn fn, uintptr_t user) {
    const Joined k(g_part->key, key);
    heading(k.text);
    return g_real->config.register_bool(ctx, k.text, labelFor(k.text, label), text, def, fn, user);
}
pengvin_config_id_t regInt(uintptr_t ctx, pengvin_utf8_t key, pengvin_utf8_t label, pengvin_utf8_t text, int64_t def, int64_t lo, int64_t hi, int64_t step, pengvin_config_int_fn fn, uintptr_t user) {
    const Joined k(g_part->key, key);
    heading(k.text);
    return g_real->config.register_int(ctx, k.text, labelFor(k.text, label), text, def, lo, hi, step, fn, user);
}
pengvin_config_id_t regChoice(uintptr_t ctx, pengvin_utf8_t key, pengvin_utf8_t label, pengvin_utf8_t text, const pengvin_utf8_t* options, size_t n, uint32_t def, pengvin_config_choice_fn fn, uintptr_t user) {
    const Joined k(g_part->key, key);
    heading(k.text);
    return g_real->config.register_choice(ctx, k.text, labelFor(k.text, label), text, options, n, def, fn, user);
}

pengvin_config_id_t regButton(uintptr_t ctx, pengvin_utf8_t key, pengvin_utf8_t label, pengvin_utf8_t text, pengvin_config_button_fn fn, uintptr_t user) {
    const Joined k(g_part->key, key);
    heading(k.text);
    return g_real->config.register_button(ctx, k.text, labelFor(k.text, label), text, fn, user);
}

void onTick(uintptr_t, uint32_t frame, double dt, bool ready) noexcept {
    for (const auto& p : g_parts)
        if (p.tick) p.tick(p.user, frame, dt, ready);
}

bool onMouse(uintptr_t, uint8_t buttons, int32_t dx, int32_t dy, int32_t wheel) noexcept {
    bool taken = false;
    for (const auto& p : g_parts)
        if (p.on_mouse) taken = p.on_mouse(p.user, buttons, dx, dy, wheel) || taken;
    return taken;
}

}  // namespace

// Called by the exported pengvin_mod_entry (lib.rs).
extern "C" bool mod_entry(const pengvin_host_api_t* host, pengvin_mod_callbacks_t* callbacks) {
    if (!host || !callbacks || host->abi_version != PENGVIN_MOD_ABI_VERSION || host->size < offsetof(pengvin_host_api_t, memory_ext) + sizeof(pengvin_memory_ext_api_t) ||
        callbacks->size < sizeof(pengvin_mod_callbacks_t))
        return false;
    g_real = host;
    g_host = {};
    const size_t size = host->size < sizeof g_host ? host->size : sizeof g_host;  // an older host has fewer parts
    std::memcpy(&g_host, host, size);
    g_host.size = uint32_t(size);
    g_host.config.register_bool = regBool;
    g_host.config.register_int = regInt;
    g_host.config.register_choice = regChoice;
    g_host.config.register_button = regButton;
    for (size_t i = 0; i < kCount; ++i) {
        g_part = &kParts[i];
        g_parts[i] = {};
        g_parts[i].size = sizeof g_parts[i];
        if (g_part->entry(&g_host, &g_parts[i])) continue;
        if (!g_part->optional) return false;
        g_parts[i] = {};
        host->log(host->ctx, PENGVIN_LOG_INFO, utf8("NoAnnoy: the hunting part needs a newer PengVIn: it stays off"));
    }
    callbacks->tick = onTick;
    for (const auto& p : g_parts)
        if (p.on_mouse) callbacks->on_mouse = onMouse;
    return true;
}
