#include "radio_core.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace radio {
namespace {

// Title build 1.0.2.1 native ids (ragetools/vi-natives; argument cells in brackets).
constexpr uint64_t PLAYER_PED_ID = 0x6471F11FF69D8A77ull;                 // [0] -> Ped
constexpr uint64_t GET_PLAYER_INDEX = 0x26A8372BB81C7A4Full;              // [0] -> int
constexpr uint64_t IS_PLAYER_PLAYING = 0x93551A734004CA67ull;             // [1] -> BOOL
constexpr uint64_t IS_CUTSCENE_PLAYING = 0x5729033625EDA6F2ull;           // [0] -> BOOL
constexpr uint64_t IS_ANY_CONVERSATION_ONGOING = 0xF9B42C6F01A39E88ull;    // [1] BOOL this script's only -> BOOL
constexpr uint64_t IS_PLAYER_SWITCH_IN_PROGRESS = 0xAD6886E212DF34E0ull;  // [0] -> BOOL
constexpr uint64_t GET_VEHICLE_PED_IS_USING = 0xE5D157829F6B52FEull;      // [3] ped, BOOL -> Vehicle, from opening the door
constexpr uint64_t IS_PED_SITTING_IN_ANY_VEHICLE = 0x124601077D955A79ull; // [2] ped -> BOOL
constexpr uint64_t GET_IS_VEHICLE_ENGINE_RUNNING = 0xD33613CFE552CF8Aull; // [2] vehicle -> BOOL
constexpr uint64_t GET_DRIVER_OF_VEHICLE = 0x9C8175D8D69C4A3Eull;         // [2] vehicle -> Ped [2]
constexpr uint64_t IS_SCREEN_FADED_IN = 0x0430B50DC8065BD9ull;            // [0] -> BOOL
constexpr uint64_t GET_INTERIOR_FROM_ENTITY = 0xA89B909E4BE89767ull;      // [2] entity -> Interior, 0 outside
constexpr uint64_t REQUEST_OUTFIT_COLLECTION = 0xF3C87E2F9F2FF6B1ull;     // [0] -> handle, -1: none
constexpr uint64_t RELEASE_OUTFIT_COLLECTION = 0x8D7FC24751107432ull;     // [1]
constexpr uint64_t COPY_PED_OUTFIT_TO_COLLECTION = 0xB50C7619AE6B8700ull; // [3] ped, handle -> BOOL
constexpr uint64_t GET_ELEMENTS_OF_OUTFIT = 0x279EBA5C6B88DD2Full;        // [3] handle, array[3]*, all -> BOOL
constexpr uint64_t REMOVE_ITEMS_WITH_TAG = 0xE046A2B252AF148Full;         // [2] handle, tag -> BOOL
constexpr uint64_t GET_ENTITY_MODEL = 0x6DEF2C9A2589560Cull;              // [2] entity -> Hash
constexpr uint64_t GET_INVENTORY_ID_FROM_PED = 0x5C09919CEC2DCB5Dull;     // [2] ped -> id
constexpr uint64_t IS_INVENTORY_VALID = 0x966C9177B27F5C85ull;            // [1] id -> BOOL
constexpr uint64_t GET_ITEM_QUANTITY = 0x0368842118780FA2ull;             // [3] id, item, BOOL -> int
constexpr uint32_t kHeadphones = 0xBCC9A791;                              // their tag
constexpr uint64_t TURN_ENTITY_RADIO_ON = 0x31B01D2DA84EFE7Bull;          // [3] entity, BOOL -> BOOL
constexpr uint64_t TURN_ENTITY_RADIO_OFF = 0xE762788D92177600ull;         // [3] entity, BOOL -> BOOL

// Title functions (RVA, first bytes), checked once before any is used.
struct Fn { uintptr_t rva; uint8_t head[12]; };
constexpr Fn kHasRadio = {0x5123680, {}};  // (CVehicle*) -> bool; not checked: the front end hooks it, checked, before boot
constexpr Fn kWearing = {0x43DD7F0, {0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0x35, 0x3C, 0x96, 0x77, 0x06}};   // () -> bool
constexpr Fn kFlags = {0x19770A0, {0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCE, 0x83, 0xFA, 0x03, 0x74}};     // (uint32_t* out, source, bool)
constexpr Fn kRoute = {0x1977810, {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC}};     // (entity, route*) -> bool
constexpr Fn kBroadcast = {0x246FB50, {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC}}; // (route*, Retune*)
constexpr Fn kEmitter = {0x183B4C0, {0x48, 0x85, 0xC9, 0x74, 0x3F, 0x0F, 0xB6, 0x41, 0x30, 0x49, 0x89, 0xC8}};   // (entity) -> emitter
constexpr Fn kSend = {0x173BD90, {0x48, 0x83, 0xEC, 0x38, 0x4C, 0x8B, 0x4A, 0x10, 0x48, 0x8D, 0x44, 0x24}};      // (emitter, Retune*, bool)
constexpr Fn kMission = {0x3E95DE0, {0x38, 0x0D, 0x52, 0xB0, 0xFA, 0x05, 0x74, 0x06, 0x88, 0x0D, 0x4A, 0xB0}};   // (bool): sets kOnMission
constexpr Fn kAll[] = {kWearing, kFlags, kRoute, kBroadcast, kEmitter, kSend, kMission};

constexpr uintptr_t kPlayerPed = 0xAB56E38, kPlayerVehicle = 0xAB760C8, kManager = 0xAB5CDF8, kOnMission = 0x9E40E38;
constexpr uintptr_t kStations = 0x40, kStationCount = 0x840;                       // of the manager
constexpr uintptr_t kEmitterStation = 0x1C0, kEmitterOn = 0x3D7;                   // of an emitter
constexpr uintptr_t kStationSettings = 0x360, kSettingsHash = 0x08;
constexpr uint32_t kRadioOff = 0x077E9145u;
constexpr uint32_t kOnDemand = 0x48548C26u;  // a station like the others, but the title runs it on the earbuds when they are worn
constexpr double kSettle = 1.5;  // the title's handover shows its station within this
constexpr double kGuard = 6;  // after an engine start, On Demand on the earbuds is kept from the title's handover
constexpr int kSource = 8;  // the player's own choice, as the radio wheel's

struct Retune { uint64_t station; int32_t slot; uint32_t flags; int32_t source; uint8_t first, second, pad[2]; };
static_assert(sizeof(Retune) == 0x18, "layout");

}  // namespace

void Radio::say(const char* fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (h_.log) h_.log(buf);
}

uint64_t Radio::native(uint64_t id, const uint64_t* args, size_t argc) {
    uint64_t r[2] = {0, 0};
    return h_.call(id, args, argc, r, 2) ? r[0] : 0;
}

uint64_t Radio::win64(uintptr_t rva, const uint64_t* args, size_t argc, bool& ok) {
    uint64_t rax = 0;
    if (engine_ != 1) return ok = false;
    ok = h_.callWin64(h_.titleBase + rva, args, argc, &rax);
    if (!ok && ++faults_ >= 3) {
        engine_ = 0;
        say("Seamless Radio: title calls keep failing (+0x%zX): switched off for this session", size_t(rva));
    }
    return ok ? rax : 0;
}

bool Radio::verify() {
    if (!h_.titleBase) {
        say("Seamless Radio: this isn't game build 1.0.2.1: it stays off");
        return false;
    }
    for (const Fn& f : kAll) {
        uint8_t got[sizeof f.head];
        if (h_.read(h_.titleBase + f.rva, got, sizeof got) && !std::memcmp(got, f.head, sizeof got)) continue;
        say("Seamless Radio: title code at +0x%07zX isn't what it should be: it stays off", size_t(f.rva));
        return false;
    }
    say("Seamless Radio: game build 1.0.2.1 code found");
    return true;
}

// Cars and earbuds play the manager's own station objects, so the same object is the same moment of the same song.
bool Radio::shared(uintptr_t station) {
    uint64_t manager = 0, list[256];
    int32_t count = 0;
    if (!station || !h_.read(h_.titleBase + kManager, &manager, 8) || !manager ||
        !h_.read(uintptr_t(manager) + kStationCount, &count, 4) || count <= 0 || count > 256 ||
        !h_.read(uintptr_t(manager) + kStations, list, size_t(count) * 8))
        return false;
    for (int i = 0; i < count; ++i)
        if (list[i] == station) return true;
    return false;
}

Radio::Set Radio::look(uintptr_t entity) {
    Set s;
    const uint64_t a = entity;
    bool ok = true;
    s.emitter = entity ? uintptr_t(win64(kEmitter.rva, &a, 1, ok)) : 0;
    uint64_t station = 0, settings = 0;
    uint8_t on = 0;
    if (!s.emitter || !h_.read(s.emitter + kEmitterStation, &station, 8) || !h_.read(s.emitter + kEmitterOn, &on, 1)) return s;
    s.on = on != 0;
    if (station && h_.read(uintptr_t(station) + kStationSettings, &settings, 8) && settings)
        h_.read(uintptr_t(settings) + kSettingsHash, &s.hash, 4);
    if (s.hash && s.hash != kRadioOff && shared(uintptr_t(station))) s.station = uintptr_t(station);
    return s;
}

bool Radio::retune(uintptr_t entity, uintptr_t emitter, uintptr_t station) {
    alignas(16) uint64_t route[2] = {0, 0};
    uint32_t flags = 0;
    bool ok = true;
    const uint64_t f[3] = {reinterpret_cast<uintptr_t>(&flags), kSource, 0};
    win64(kFlags.rva, f, 3, ok);
    if (!ok) return false;
    Retune r{station, -1, flags, kSource, 0, 0, {0, 0}};
    const uint64_t q[2] = {entity, reinterpret_cast<uintptr_t>(route)};
    const bool routed = win64(kRoute.rva, q, 2, ok) & 0xFF;
    if (!ok) return false;
    if (routed) {
        const uint64_t b[2] = {reinterpret_cast<uintptr_t>(route), reinterpret_cast<uintptr_t>(&r)};
        win64(kBroadcast.rva, b, 2, ok);
    } else {
        r.first = 1;
        const uint64_t s[3] = {emitter, reinterpret_cast<uintptr_t>(&r), 0};
        win64(kSend.rva, s, 3, ok);
    }
    return ok;
}

void Radio::forget() {
    cut_ = cut_ || (passenger_ && ride_.station);
    ears_ = car_ = {};
    toCar_ = toEars_ = {};
    wasUsing_ = wasSeated_ = wasRunning_ = wearing_ = bridging_ = onDemand_ = false;
}

void Radio::begin(Handover& h, const Heard& what, double now, const char* where) {
    h = {};
    if (!what.station || now - what.at > kFresh) return;
    h.active = true;
    h.what = what;
    h.since = now;
    say("Seamless Radio: station %08X to %s", what.hash, where);
}

void Radio::work(Handover& h, uintptr_t entity, const uint64_t handle[2], bool mayPlay, double now, const char* where) {
    if (now - h.since > kGiveUp) {
        say("Seamless Radio: %s didn't take over within %.0f s: left as it is", where, kGiveUp);
        h.active = false;
        return;
    }
    const Set s = look(entity);
    if (!s.emitter) return;
    const bool right = s.station == h.what.station;
    if (right && s.on) {
        if (h.playing < 0) h.playing = now;
        if (h.good < 0 || !mayPlay) h.good = now;
        if (now - h.good < kSettled) return;
        say("Seamless Radio: %s took over after %.2f s (%.2f s since the last one stopped), tuned %d times", where,
            h.playing - h.since, h.playing - h.what.at, h.tunes);
        h.active = false;
        return;
    }
    if (h.good >= 0 && mayPlay && s.on) {  // it was playing, and now another station is: the player's choice
        h.active = false;
        return;
    }
    h.good = -1;
    if (now < h.next) return;
    h.next = now + kRetry;
    if (!right) {
        ++h.tunes;
        retune(entity, s.emitter, h.what.station);
    }
    if (mayPlay && !s.on) {
        const uint64_t a[3] = {handle[0], handle[1], 1};
        native(TURN_ENTITY_RADIO_ON, a, 3);
    }
}

// The pair worn now: what a copy of the player's outfit loses with the headphones' tag.
uint64_t Radio::whichPair() {
    const uint64_t set = uint32_t(native(REQUEST_OUTFIT_COLLECTION));
    if (uint16_t(set) == 0xFFFF) return 0;
    uint64_t items[2][128], found = 0;
    int count[2] = {0, 0};
    const auto list = [&](int k) {
        alignas(16) uint64_t out[4] = {0, 0, 0, 0};
        const uint64_t a[3] = {set, reinterpret_cast<uintptr_t>(out), 1};
        uint32_t n = 0, size = 0;
        if (!flag(GET_ELEMENTS_OF_OUTFIT, a, 3) || !out[0] || !h_.read(uintptr_t(out[0]) + 8, &n, 4) || !h_.read(uintptr_t(out[0]) + 0x10, &size, 4) ||
            size != 8 || n > 128 || !h_.read(uintptr_t(out[0]) + 0x28, items[k], size_t(n) * 8))
            return false;
        count[k] = int(n);
        return true;
    };
    const uint64_t copy[3] = {ped_[0], ped_[1], set}, tag[2] = {set, kHeadphones};
    if (flag(COPY_PED_OUTFIT_TO_COLLECTION, copy, 3) && list(0) && flag(REMOVE_ITEMS_WITH_TAG, tag, 2) && list(1))
        for (int i = 0; i < count[0] && !found; ++i) {
            bool kept = false;
            for (int j = 0; j < count[1]; ++j) kept = kept || items[1][j] == items[0][i];
            if (!kept) found = items[0][i];
        }
    native(RELEASE_OUTFIT_COLLECTION, &set, 1);
    return found;
}

void Radio::keep(uint64_t pair, bool on) {
    if (pair == pair_ && on == meant_) return;
    pair_ = pair, meant_ = on;
    if (h_.remember && who_ && pair_) h_.remember(who_, pair_, meant_);
}

// For the log: does the title still count the pair among what the character owns?
void Radio::tellOwned() {
    const uint64_t inventory = uint32_t(native(GET_INVENTORY_ID_FROM_PED, ped_, 2));
    if (!pair_ || !flag(IS_INVENTORY_VALID, &inventory, 1)) return;
    const uint64_t a[3] = {inventory, uint32_t(pair_), 0};
    say("Seamless Radio: headphones %08X: %d in the inventory", uint32_t(pair_), int(int32_t(native(GET_ITEM_QUANTITY, a, 3))));
}

bool Radio::putOnNow() {
    if (wearing_) return true;
    if (!pair_) return false;
    lost_ = asked_ = true, tries_ = 0, tryAt_ = 0;
    return true;
}

// Headphones that a building, a loaded save, a cutscene or a skipped ride took off go back on outside. Taken off
// outdoors, in play, it was the player.
void Radio::headphones(double now, bool shown, bool inVehicle, bool seated) {
    if (startAt_ < 0) startAt_ = now;
    const bool out = rode_ && !inVehicle;
    rode_ = inVehicle && (rode_ || seated);  // a door opened and left again is no ride
    const bool cut = now - tickAt_ > 1;  // the title had the player until now
    tickAt_ = now;
    if (now >= lookAt_) {
        lookAt_ = now + .5;
        const bool in = native(GET_INTERIOR_FROM_ENTITY, ped_, 2) & 0xFFFFFFFF;
        if (in && !inside_ && wearing_) again_ = true;  // look again at what is worn
        inside_ = in;
    }
    if (inside_) insideAt_ = now;
    if (inVehicle) usedAt_ = now, stopped_ = {};
    if (wearing_) {
        if (lost_ && tries_) {
            backAt_ = now, say("Seamless Radio: headphones are back on");
            if (set.putBack && stopped_.station && now - stopped_.at <= kResume && !toEars_.active) {
                stopped_.at = now;
                begin(toEars_, stopped_, now, "the earbuds again");
            }
        }
        stopped_ = {};
        if (worn_ && now >= pairAt_) again_ = true;  // another pair may have been put on
        if (!worn_ || (again_ && now >= tryAt_)) {
            const uint64_t p = whichPair();
            again_ = !p;
            keep(p ? p : pair_, true);
            tryAt_ = now + 5, pairAt_ = now + 10;
            if (!worn_) tellOwned();
        }
        worn_ = true, lost_ = asked_ = false, tries_ = 0;
        return;
    }
    if (worn_) {
        worn_ = false;
        const char* why = cut ? "while the game had the player" : now - insideAt_ < 5 ? "in a building" : now - startAt_ < 30 ? "after loading" : nullptr;
        // The title can change clothes twice in a row. Off again a third time is the player's answer.
        quick_ = now - backAt_ > 20 ? 0 : quick_ + 1;
        const bool game = h_.byGame && h_.byGame();  // surely not the player, however often
        if (quick_ >= 2) why = game ? "again by the game" : nullptr;
        else if (!why) why = now - usedAt_ < 5 ? "in a vehicle" : h_.reclothed && h_.reclothed() ? "by a change of clothes" : game ? "by the game" : nullptr;
        if (h_.byPlayer && h_.byPlayer()) why = nullptr;
        lost_ = pair_ && why;
        stopped_ = lost_ && !inVehicle && now - ears_.at <= kSwitchedOff ? ears_ : Heard{};
        keep(pair_, why != nullptr);
        tries_ = 0, tryAt_ = now + (quick_ >= 2 ? 10 : 1.5);
        tellOwned();
        if (lost_) say("Seamless Radio: headphones taken off %s", why);
    }
    if (meant_ && pair_ && !lost_ && now - startAt_ > 5 && set.putBack) {  // a save made while they were off
        lost_ = true, tries_ = 0;
        say("Seamless Radio: headphones were on last time");
    }
    if (out && pair_ && set.onExit) {
        lost_ = asked_ = true, tries_ = 0, tryAt_ = now;  // at once: the car's music waits for them
        say("Seamless Radio: out of a vehicle without headphones: putting them on");
    }
    if (!lost_ || !(set.putBack || asked_) || !h_.putOn || inside_ || !shown || inVehicle || now < tryAt_) return;
    const uint64_t anyone = 0;
    if (!asked_ && flag(IS_ANY_CONVERSATION_ONGOING, &anyone, 1)) return;  // not over what they say
    if (tries_ == 3) {
        say("Seamless Radio: the headphones won't go back on: left off");
        lost_ = asked_ = meant_ = false;  // for now: what is remembered stays
        return;
    }
    ++tries_;
    tryAt_ = now + 4;
    uint64_t at = 0;
    if (h_.read(h_.titleBase + kPlayerPed, &at, 8) && at && !h_.putOn(uintptr_t(at), pair_)) say("Seamless Radio: the title didn't put the headphones on (try %d)", tries_);
}

// In a car the title silences the earbuds when the car's radio takes over, but it didn't see that if they were kept on
// until then. Of two stations the one chosen last stays, in the car. On Demand stays on the earbuds: switched off there,
// the title shows the radio as off, and a car starting on its own station would replace it.
void Radio::onlyOne(uintptr_t carAt, uintptr_t pedAt, const uint64_t car[2], double now) {
    const Set s[2] = {look(carAt), look(pedAt)};
    for (int i = 0; i < 2; ++i)
        if (s[i].station != heard_[i]) heard_[i] = s[i].station, changed_[i] = now;
    if (!s[0].on || !s[1].on) {
        both_ = -1;
        return;
    }
    if (both_ < 0) both_ = now;
    if (!onDemand_ && now - both_ < .3) return;  // the title does it by itself, normally
    both_ = -1;
    if (wearing_ && s[1].hash == kOnDemand && (onDemand_ || s[0].hash == kOnDemand || changed_[1] > changed_[0])) {
        const uint64_t a[3] = {car[0], car[1], 1};
        native(TURN_ENTITY_RADIO_OFF, a, 3);
        if (!onDemand_) say("Seamless Radio: On Demand plays on the earbuds: the car's radio is off");
        onDemand_ = true;
        return;
    }
    if (s[1].station && s[1].station != s[0].station && changed_[1] > changed_[0]) retune(carAt, s[0].emitter, s[1].station);
    const uint64_t a[3] = {ped_[0], ped_[1], 1};
    native(TURN_ENTITY_RADIO_OFF, a, 3);
    say("Seamless Radio: car and earbuds both played: only the car now (station %08X, earbuds %08X)", s[0].hash, s[1].hash);
}

void Radio::tick(double now, bool ready) {
    if (!ready) return forget();
    if (engine_ < 0) engine_ = verify() ? 1 : 0;
    if (engine_ != 1) return;

    uint64_t ped[2] = {0, 0}, car[2] = {0, 0};
    h_.call(PLAYER_PED_ID, nullptr, 0, ped, 2);
    if (ped[0] != ped_[0] || ped[1] != ped_[1]) {
        forget();
        ride_ = stopped_ = {}, passenger_ = cut_ = false, outAt_ = -1;
        pair_ = 0, worn_ = lost_ = inside_ = rode_ = meant_ = asked_ = again_ = false, tries_ = 0, startAt_ = -1;
        ped_[0] = ped[0], ped_[1] = ped[1];
        who_ = ped[0] ? uint32_t(native(GET_ENTITY_MODEL, ped_, 2)) : 0;
        if (who_ && h_.recall && !h_.recall(who_, &pair_, &meant_)) pair_ = 0, meant_ = false;
    }
    const uint64_t player = uint32_t(native(GET_PLAYER_INDEX));
    if (!ped[0] || !flag(IS_PLAYER_PLAYING, &player, 1) || flag(IS_CUTSCENE_PLAYING) ||
        flag(IS_PLAYER_SWITCH_IN_PROGRESS))
        return forget();  // the story has the radio

    uint8_t mission = 0;
    h_.read(h_.titleBase + kOnMission, &mission, 1);
    if (const bool story = mission && !set.missions; story != story_) {
        story_ = story;
        say("Seamless Radio: %s", story ? "on a mission: the game has the radio and the headphones" : "the mission is over");
    }
    if (story_) {
        forget();
        ride_ = stopped_ = {}, passenger_ = cut_ = rode_ = false;
        if (h_.byPlayer && h_.byPlayer()) worn_ = lost_ = false, keep(pair_, false);  // they stay off afterwards too
        return;
    }

    const uint64_t u[3] = {ped[0], ped[1], 0};
    h_.call(GET_VEHICLE_PED_IS_USING, u, 3, car, 2);
    const bool using_ = car[0] != 0, seated = using_ && flag(IS_PED_SITTING_IN_ANY_VEHICLE, ped, 2);
    uint64_t pedAt = 0, carAt = 0;
    h_.read(h_.titleBase + kPlayerPed, &pedAt, 8);
    if (using_) h_.read(h_.titleBase + kPlayerVehicle, &carAt, 8);
    bool ok = true;
    wearing_ = win64(kWearing.rva, nullptr, 0, ok) & 0xFF;
    // Asked with a stand-in for the vehicle, of which the title only reads the id: the front end's own answer is for the
    // real one.
    alignas(16) uint8_t standIn[0xA0] = {};
    const uint64_t asked = reinterpret_cast<uintptr_t>(standIn);
    const bool hasRadio = carAt && h_.read(uintptr_t(carAt) + 0x9C, standIn + 0x9C, 4) && (win64(kHasRadio.rva, &asked, 1, ok) & 0xFF) &&
                          !(set.keepEars && wearing_);
    // Ready to play: its engine runs, or its radio is on already.
    const bool running = seated && (flag(GET_IS_VEHICLE_ENGINE_RUNNING, car, 2) || (hasRadio && look(uintptr_t(carAt)).on));
    if (engine_ != 1) return forget();
    const int state = using_ | seated << 1 | hasRadio << 2 | wearing_ << 3;
    if (state != state_) {
        state_ = state;
        say("Seamless Radio: %s, headphones %s", !using_ ? "on foot" : !seated ? "at the door" : hasRadio ? "in a car with a radio" : "in a vehicle without a radio",
            wearing_ ? "on" : "off");
    }

    if (set.keepEars && wearing_ && seated) {  // bikes work like this anyway: the title gives their radio's place to the earbuds
        const Set s = look(uintptr_t(carAt));
        const uint64_t a[3] = {car[0], car[1], 1};
        if (s.on) native(TURN_ENTITY_RADIO_OFF, a, 3);
    }

    const bool shown = flag(IS_SCREEN_FADED_IN);
    headphones(now, shown, using_, seated);
    if (seated) {
        uint64_t driver[2] = {0, 0};
        h_.call(GET_DRIVER_OF_VEHICLE, car, 2, driver, 2);
        passenger_ = driver[0] && driver[0] != ped[0];
        if (!passenger_ && shown) ride_ = {}, cut_ = false;
        if (passenger_ && !shown && ride_.station) cut_ = true;
        outAt_ = -1;
    }

    // What is playing, kept fresh for the moment of a handover.
    if (!using_ && wearing_ && !toEars_.active) {
        const Set s = look(uintptr_t(pedAt));
        if (s.on && s.station) ears_ = {s.station, s.hash, now};
        else if (now - ears_.at > kSwitchedOff) ears_ = {};
    }
    if (seated && hasRadio && !toCar_.active) {
        const Set s = look(uintptr_t(carAt));
        if (s.on && s.station) {
            car_ = {s.station, s.hash, now};
            if (passenger_ && shown) ride_ = car_;
        }
        else if (s.emitter && now - car_.at > kSwitchedOff) {
            car_ = {};  // switched off, not just the engine on the way out
            if (shown && !cut_) ride_ = {};
        }
    }

    if (using_ && !wasUsing_) {
        toEars_ = {};
        ride_ = wearing_ && now - ears_.at <= kFresh ? ears_ : Heard{};
        passenger_ = cut_ = false;
        onDemand_ = set.toCar && wearing_ && ears_.hash == kOnDemand && now - ears_.at <= kFresh;
        demand_ = onDemand_ ? ears_ : Heard{};
        guard_ = -1;
        if (onDemand_) say("Seamless Radio: On Demand stays on the earbuds");
        else if (set.toCar) begin(toCar_, ears_, now, "the car");
        ears_ = {};
    }
    if (!seated && wasSeated_) {
        toCar_ = {};
        if (set.toEars) begin(toEars_, onDemand_ ? demand_ : car_, now, "the earbuds");
        car_ = {};
    }
    if (!using_) toCar_ = {};
    if (!using_ && ride_.station) {  // out: handed over just now, or put down somewhere else after a skip
        if (outAt_ < 0) outAt_ = now;
        const bool playing = look(uintptr_t(pedAt)).on;
        if (!cut_ || playing || toEars_.active || !set.toEars || now - outAt_ > kGiveUp) ride_ = {}, passenger_ = cut_ = false;
        else if (shown && wearing_) {
            ride_.at = now;
            begin(toEars_, ride_, now, "the earbuds, after a skipped ride");
            ride_ = {}, passenger_ = cut_ = false;
        }
    }
    wasUsing_ = using_, wasSeated_ = seated;

    if (toCar_.active) {
        if (seated && !hasRadio) toCar_ = {};  // a bicycle, or the earbuds staying in: nothing changes hands
        else if (hasRadio) {
            if (running && !wasRunning_) toCar_.next = now;  // now, not at the next try
            if (wearing_ && !running) toCar_.since = now;  // the headphones play on for as long as it takes
            work(toCar_, uintptr_t(carAt), car, seated && (running || !wearing_), now, "the car");
        }
    }
    if (!using_) onDemand_ = false;
    if (onDemand_ && seated && !wearing_) {  // lost on the way: the car's radio goes on with it
        onDemand_ = false;
        if (set.toCar) begin(toCar_, demand_, now, "the car");
    }
    if (onDemand_ && !toCar_.active) {
        if (running && !wasRunning_ && now - demand_.at <= 1) guard_ = now, demandAt_ = 0, own_ = 0;  // the title's own handover comes now
        const Set s = look(uintptr_t(pedAt));
        const Set mine = look(uintptr_t(carAt));
        // The handover brings the car's own station, or silence at the start. Another station, or silence later, is the player.
        if (guard_ >= 0 && now - guard_ < kSettle) own_ = mine.station;
        const bool chosen = guard_ >= 0 && now - guard_ >= kSettle && (mine.on ? mine.station != own_ : hasRadio && !s.on);
        const bool guarded = guard_ >= 0 && now - guard_ < kGuard && !chosen;
        if (s.emitter && (!guarded || !hasRadio) && (s.on ? s.hash != kOnDemand : now - demand_.at > kSwitchedOff)) demand_ = {};  // over
        if (s.on && s.station) {
            if (passenger_ && shown) ride_ = {s.station, s.hash, now};
            if (s.hash == kOnDemand) demand_ = {s.station, s.hash, now};
            const Set c = look(uintptr_t(carAt));
            if (s.hash != kOnDemand && set.toCar && running && hasRadio && c.emitter) {  // onlyOne ends the earbuds' part
                onDemand_ = false;
                if (c.station != s.station) retune(uintptr_t(carAt), c.emitter, s.station);
                const uint64_t a[3] = {car[0], car[1], 1};
                native(TURN_ENTITY_RADIO_ON, a, 3);
                say("Seamless Radio: station %08X back to the car", s.hash);
            }
        } else if (guarded && s.emitter) {  // silenced by that handover: undone
            if (now >= demandAt_) {
                demandAt_ = now + kRetry;
                const uint64_t off[3] = {car[0], car[1], 1}, on[3] = {ped[0], ped[1], 1};
                if (look(uintptr_t(carAt)).on) native(TURN_ENTITY_RADIO_OFF, off, 3);
                if (s.station != demand_.station) retune(uintptr_t(pedAt), s.emitter, demand_.station);
                native(TURN_ENTITY_RADIO_ON, on, 3);
            }
        } else if (running && look(uintptr_t(carAt)).on) {
            onDemand_ = false;  // the car's radio was chosen
        }
    }
    wasRunning_ = running;
    if (set.toCar && running && hasRadio && !toCar_.active) onlyOne(uintptr_t(carAt), uintptr_t(pedAt), car, now);
    else both_ = -1;
    bridging_ = wearing_ && ((toCar_.active && hasRadio && !running) || (toEars_.active && using_ && !seated) ||
                              (onDemand_ && hasRadio && now - demand_.at <= 1 && (!running || (guard_ >= 0 && now - guard_ < kGuard / 2))));
    if (toEars_.active && wearing_) work(toEars_, uintptr_t(pedAt), ped, true, now, "the earbuds");
    else if (toEars_.active && now - toEars_.since > kGiveUp) toEars_ = {};  // no earbuds on
}

}  // namespace radio
