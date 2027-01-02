// Seamless Radio: hands the station that is playing from the earbuds to the car's radio and back. Host-agnostic.
#pragma once
#include <cstddef>
#include <cstdint>

namespace radio {

struct Host {
    bool (*call)(uint64_t id, const uint64_t* args, size_t argc, uint64_t* ret, size_t retc);
    bool (*read)(uintptr_t addr, void* out, size_t len);
    bool (*callWin64)(uintptr_t func, const uint64_t* args, size_t argc, uint64_t* rax);
    uintptr_t titleBase;  // 0: unknown build, everything stays off
    void (*log)(const char* text);
    bool (*putOn)(uintptr_t ped, uint64_t item) = nullptr;  // adds an item (kit | state << 32) to what the player's ped wears
    // The headphones a character (by model) wore last, and whether they should be on; kept between sessions.
    bool (*recall)(uint32_t who, uint64_t* pair, bool* on) = nullptr;
    void (*remember)(uint32_t who, uint64_t pair, bool on) = nullptr;
    bool (*byPlayer)() = nullptr;   // the player took them off just now, in the items wheel
    bool (*reclothed)() = nullptr;  // the headphones went with a whole outfit: nothing took them out as such
    bool (*byGame)() = nullptr;     // a script took them off just now, and not in the items wheel
};

// Whether a script may take the headphones off. One that keeps asking gets its way: it may be waiting for that.
class Grip {
public:
    static constexpr int kMost = 20;  // refused within kSpan, in milliseconds
    static constexpr uint64_t kSpan = 5000;
    bool refuse(uint64_t now, bool held, bool byPlayer) {
        if (!held || byPlayer) return false;
        if (now - since_ >= kSpan) since_ = now, count_ = 0;
        return ++count_ <= kMost;
    }

private:
    uint64_t since_ = 0;
    int count_ = 0;
};

struct Settings {  // experimental: all off until the player switches them on
    bool holdOn = false;    // scripts can't take the headphones off in play
    bool putBack = false;   // headphones lost to a building, a loaded save or a cutscene are put back on
    bool onExit = false;    // getting out of a vehicle without headphones puts the last pair on, whoever took them off
    bool toCar = false, toEars = false;
    bool stayOn = false;    // headphones stay on the character's head in cars (the front end's too)
    bool missions = false;  // carry on during missions too; off, the title has the radio and the headphones then
    bool keepEars = false;  // earbuds stay in, the car's radio stays off (the front end hooks the title for it)
};

class Radio {
public:
    explicit Radio(const Host& host) : h_(host) {}
    Settings set;
    void tick(double now, bool ready);
    bool wearing() const { return wearing_; }  // headphones or earbuds
    bool held() const { return wearing_ && !inside_; }  // in play and outside: only the player takes them off
    bool story() const { return story_; }  // on a mission that is left alone
    bool putOnNow();  // asked for by the player: the pair worn last. False: none known
    // The headphones have to play on although the player's vehicle has a radio: its engine isn't running yet, or the
    // player is on the way out. The front end hides the radio from the title meanwhile.
    bool bridging() const { return bridging_; }
    uint64_t pair() const { return pair_; }       // the headphones last worn, 0: none known
    bool onDemand() const { return onDemand_; }   // in this car the earbuds have the music

    static constexpr double kFresh = 4.0;    // what was playing this long ago still counts as playing at the door
    static constexpr double kResume = 60.0;  // music stopped by headphones taken off goes on if they are back within this
    static constexpr double kSwitchedOff = 1.5;  // silent this long: the player turned it off, so nothing is carried
    static constexpr double kGiveUp = 15.0;  // no earbuds, no engine: leave it
    static constexpr double kRetry = 0.25;
    static constexpr double kSettled = 2.0;  // right station and on for this long, seated: handed over. The title may switch a car's radio off just after

private:
    struct Set { uintptr_t emitter = 0, station = 0; uint32_t hash = 0; bool on = false; };
    struct Heard { uintptr_t station = 0; uint32_t hash = 0; double at = -1e9; };
    struct Handover { Heard what; double since = 0, next = 0, good = -1, playing = -1; int tunes = 0; bool active = false; };

    bool verify();
    uint64_t win64(uintptr_t rva, const uint64_t* args, size_t argc, bool& ok);
    uint64_t native(uint64_t id, const uint64_t* args = nullptr, size_t argc = 0);
    bool flag(uint64_t id, const uint64_t* args = nullptr, size_t argc = 0) { return native(id, args, argc) & 0xFF; }
    Set look(uintptr_t entity);
    bool shared(uintptr_t station);
    bool retune(uintptr_t entity, uintptr_t emitter, uintptr_t station);
    void begin(Handover& h, const Heard& what, double now, const char* where);
    void work(Handover& h, uintptr_t entity, const uint64_t handle[2], bool mayPlay, double now, const char* where);
    void headphones(double now, bool shown, bool inVehicle, bool seated);
    uint64_t whichPair();
    void keep(uint64_t pair, bool on);
    void tellOwned();
    void onlyOne(uintptr_t carAt, uintptr_t pedAt, const uint64_t car[2], double now);
    void forget();
    void say(const char* fmt, ...);

    Host h_;
    int engine_ = -1;
    unsigned faults_ = 0;
    int state_ = -1;
    bool bridging_ = false, story_ = false;
    bool wearing_ = false, wasUsing_ = false, wasSeated_ = false, wasRunning_ = false;
    uint64_t ped_[2] = {0, 0};
    uint64_t pair_ = 0;  // the headphones last worn
    bool worn_ = false, lost_ = false, inside_ = false;
    bool meant_ = false;    // they were on last time, and not taken off by the player
    bool rode_ = false;     // in a vehicle until now
    bool again_ = false;    // look again at what is worn
    bool asked_ = false;    // by the player, now
    uint32_t who_ = 0;
    int tries_ = 0, quick_ = 0;  // quick_: times in a row they went right after they were put back on
    double tryAt_ = 0, pairAt_ = 0, lookAt_ = 0, insideAt_ = -1e9, startAt_ = -1, tickAt_ = -1e9;
    double usedAt_ = -100, backAt_ = -100;  // last in a vehicle; headphones last put back on
    Heard ears_, car_;
    Heard stopped_;         // what played when the headphones were taken off
    Heard ride_;            // what the player hears on a ride someone else drives: a skipped one ends without a handover
    bool passenger_ = false, cut_ = false;
    uintptr_t heard_[2] = {0, 0};   // the last station of the car and of the earbuds, and since when
    double changed_[2] = {0, 0}, both_ = -1;  // both_: since when they play at once
    bool onDemand_ = false; // in this car the earbuds have the music, not its radio
    Heard demand_;          // that music, and when it was last heard
    uintptr_t own_ = 0;     // the car's station when its engine started
    double guard_ = -1, demandAt_ = 0;  // the last engine start; the next try to bring it back
    double outAt_ = -1;     // on foot again after a skipped ride
    Handover toCar_, toEars_;
};

}  // namespace radio
