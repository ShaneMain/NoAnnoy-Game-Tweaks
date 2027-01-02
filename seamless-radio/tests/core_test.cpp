// Offline check of Seamless Radio against a fake title image and a small model of the title's two radios.
#include <sys/mman.h>

#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>

#include "radio_core.h"

using namespace radio;

namespace {
uint8_t* img;
template <class T> T& at(uint8_t* p, size_t off) { return *reinterpret_cast<T*>(p + off); }
uint64_t addr(const void* p) { return reinterpret_cast<uintptr_t>(p); }

alignas(16) uint8_t manager[0x900], stations[4][0x400], settings[4][0x10], emitters[2][0x400];  // emitters: ears, car
uint8_t ped[0xC0], car[0xC0];
constexpr uint32_t kHash[4] = {0xF3992334, 0x5869FB39, 0x48548C26, 0x077E9145};  // two radio stations, On Demand, off
enum { EARS, CAR };

constexpr uint64_t kPair = 0x44E21C90ABCD1234ull;
struct { uint64_t pair; bool on; int writes; } kept;
struct World {
    bool talking = false;
    bool playing = true, cutscene = false, wearing = true, usingCar = false, seated = false, carRadio = true;
    bool inside = false, untagged = false, refuses = false;
    int sets = 0, puts = 0;
    bool clothes = false, player = false, script = false;
    bool engine = true, driven = false, faded = false;
    bool routed = false, fail = false, stuck = false;
    int tunes[2] = {0, 0}, ons[2] = {0, 0}, offs = 0;
} w;
double now = 0;

void tune(int e, int s) { at<uint64_t>(emitters[e], 0x1C0) = addr(stations[s]); }
int tuned(int e) { for (int i = 0; i < 4; ++i) if (at<uint64_t>(emitters[e], 0x1C0) == addr(stations[i])) return i; return -1; }
uint8_t& on(int e) { return emitters[e][0x3D7]; }

bool call(uint64_t id, const uint64_t* a, size_t n, uint64_t* r, size_t) {
    uint64_t v[2] = {0, 0};
    switch (id) {
        case 0x6471F11FF69D8A77ull: v[0] = 7; break;
        case 0x26A8372BB81C7A4Full: case 0xAD6886E212DF34E0ull: break;
        case 0x93551A734004CA67ull: v[0] = w.playing; break;
        case 0xF9B42C6F01A39E88ull: assert(n == 1 && a[0] == 0); v[0] = w.talking; break;
        case 0x5729033625EDA6F2ull: v[0] = w.cutscene; break;
        case 0xE5D157829F6B52FEull: assert(n == 3 && a[0] == 7); v[0] = w.usingCar ? 9 : 0; v[1] = 0x1FFFF; break;
        case 0x124601077D955A79ull: assert(n == 2); v[0] = w.seated; break;
        case 0x9C8175D8D69C4A3Eull: assert(n == 2 && a[0] == 9); v[0] = w.driven ? 8 : 7; break;
        case 0x0430B50DC8065BD9ull: assert(n == 0); v[0] = !w.faded; break;
        case 0xD33613CFE552CF8Aull: assert(n == 2 && a[0] == 9); v[0] = w.engine; break;
        case 0x31B01D2DA84EFE7Bull: assert(n == 3 && a[2] == 1); { const int e = a[0] == 9 ? CAR : EARS; ++w.ons[e]; if (!w.stuck) on(e) = 1; } break;
        case 0xE762788D92177600ull: assert(n == 3 && (a[0] == 9 || a[0] == 7)); ++w.offs; on(a[0] == 9 ? CAR : EARS) = 0; break;
        case 0x6DEF2C9A2589560Cull: assert(n == 2 && a[0] == 7); v[0] = 0x72B3FF4; break;
        case 0x5C09919CEC2DCB5Dull: assert(n == 2 && a[0] == 7); v[0] = 3; break;
        case 0x966C9177B27F5C85ull: assert(n == 1 && a[0] == 3); v[0] = 1; break;
        case 0x0368842118780FA2ull: assert(n == 3 && a[0] == 3 && a[1] == 0xABCD1234); v[0] = w.wearing; break;
        case 0xA89B909E4BE89767ull: assert(n == 2 && a[0] == 7); v[0] = w.inside ? 0x1234 : 0; break;
        case 0xF3C87E2F9F2FF6B1ull: assert(n == 0); ++w.sets; w.untagged = false; v[0] = 0x780042; break;
        case 0x8D7FC24751107432ull: assert(n == 1 && a[0] == 0x780042); --w.sets; break;
        case 0xB50C7619AE6B8700ull: assert(n == 3 && a[0] == 7 && a[2] == 0x780042); v[0] = 1; break;
        case 0xE046A2B252AF148Full: assert(n == 2 && a[1] == 0xBCC9A791); w.untagged = true; v[0] = w.wearing; break;
        case 0x279EBA5C6B88DD2Full: {
            assert(n == 3 && a[2] == 1);
            alignas(8) static uint8_t array[0x100];
            const uint64_t shirt = 0x44E21C9018CD978Dull;
            int count = 0;
            at<uint64_t>(array, 0x28 + 8 * size_t(count++)) = shirt;
            if (w.wearing && !w.untagged) at<uint64_t>(array, 0x28 + 8 * size_t(count++)) = kPair;
            at<uint32_t>(array, 8) = uint32_t(count), at<uint32_t>(array, 0x10) = 8;
            *reinterpret_cast<uint64_t*>(a[1]) = addr(array);
            v[0] = 1;
            break;
        }
        default: assert(!"unexpected native");
    }
    if (r) r[0] = v[0], r[1] = v[1];
    return true;
}
bool readMem(uintptr_t p, void* out, size_t n) { assert(p > 0x10000); std::memcpy(out, reinterpret_cast<void*>(p), n); return true; }
bool win64(uintptr_t f, const uint64_t* a, size_t n, uint64_t* rax) {
    if (w.fail) return false;
    *rax = 0;
    auto retune = [&](int e, uint64_t cmd, int first) {
        auto* c = reinterpret_cast<uint8_t*>(cmd);
        assert(at<int32_t>(c, 8) == -1 && at<uint32_t>(c, 12) == 0x77 && at<int32_t>(c, 16) == 8 && c[20] == first && c[21] == 0);
        ++w.tunes[e];
        if (!w.stuck) at<uint64_t>(emitters[e], 0x1C0) = at<uint64_t>(c, 0);
    };
    static int route = 0;
    switch (f - addr(img)) {
        case 0x5123680: assert(a[0] != addr(car) && at<uint32_t>(reinterpret_cast<uint8_t*>(a[0]), 0x9C) == 0x40007); *rax = 0x100 | w.carRadio; break;  // never the vehicle itself: that answer may be hooked
        case 0x43DD7F0: assert(n == 0); *rax = 0x100 | w.wearing; break;
        case 0x19770A0: assert(a[1] == 8 && a[2] == 0); *reinterpret_cast<uint32_t*>(a[0]) = 0x77; break;
        case 0x1977810: assert(a[1] % 16 == 0); route = a[0] == addr(car) ? CAR : EARS; *rax = 0x100 | w.routed; break;
        case 0x246FB50: assert(w.routed); retune(route, a[1], 0); break;
        case 0x183B4C0: *rax = a[0] == addr(car) ? addr(emitters[CAR]) : a[0] == addr(ped) ? addr(emitters[EARS]) : 0; break;
        case 0x173BD90: assert(!w.routed && a[2] == 0); retune(a[0] == addr(emitters[CAR]) ? CAR : EARS, a[1], 1); break;
        default: assert(!"unexpected title call");
    }
    return true;
}
void say(const char* t) { std::printf("  %s\n", t); }
bool putOn(uintptr_t p, uint64_t item) {
    assert(p == addr(ped) && item == kPair && !w.inside && !w.usingCar);
    ++w.puts;
    if (!w.refuses) w.wearing = true;
    return !w.refuses;
}
bool reclothed() { return w.clothes; }
bool byPlayer() { return w.player; }
bool byGame() { return w.script && !w.player; }
bool recall(uint32_t who, uint64_t* pair, bool* on) { assert(who == 0x72B3FF4); *pair = kept.pair, *on = kept.on; return kept.pair; }
void remember(uint32_t who, uint64_t pair, bool on) { assert(who == 0x72B3FF4 && pair == kPair); kept.pair = pair, kept.on = on, ++kept.writes; }
Host host() { return {call, readMem, win64, addr(img), say, putOn, recall, remember, byPlayer, reclothed, byGame}; }
void run(Radio& r, double s, bool ready = true) { for (double e = now + s; now < e; now += 1.0 / 30) r.tick(now, ready); }

void head(uintptr_t rva, std::initializer_list<int> b) { size_t i = 0; for (int v : b) img[rva + i++] = uint8_t(v); }
void setup() {
    img = static_cast<uint8_t*>(mmap(nullptr, 0xB06D000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
    assert(img != MAP_FAILED);
    head(0x43DD7F0, {0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0x35, 0x3C, 0x96, 0x77, 0x06});
    head(0x19770A0, {0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCE, 0x83, 0xFA, 0x03, 0x74});
    head(0x1977810, {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC});
    head(0x246FB50, {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC});
    head(0x183B4C0, {0x48, 0x85, 0xC9, 0x74, 0x3F, 0x0F, 0xB6, 0x41, 0x30, 0x49, 0x89, 0xC8});
    head(0x173BD90, {0x48, 0x83, 0xEC, 0x38, 0x4C, 0x8B, 0x4A, 0x10, 0x48, 0x8D, 0x44, 0x24});
    head(0x3E95DE0, {0x38, 0x0D, 0x52, 0xB0, 0xFA, 0x05, 0x74, 0x06, 0x88, 0x0D, 0x4A, 0xB0});
    at<uint32_t>(car, 0x9C) = 0x40007;
    at<uint64_t>(img, 0xAB56E38) = addr(ped);
    at<uint64_t>(img, 0xAB760C8) = addr(car);  // the last car used, also on foot
    at<uint64_t>(img, 0xAB5CDF8) = addr(manager);
    at<int32_t>(manager, 0x840) = 4;
    for (int i = 0; i < 4; ++i) {
        at<uint64_t>(manager, 0x40 + 8 * size_t(i)) = addr(stations[i]);
        at<uint64_t>(stations[i], 0x360) = addr(settings[i]);
        at<uint32_t>(settings[i], 8) = kHash[i];
    }
}
void reset() { img[0x9E40E38] = 0; w = {}; kept = {}; tune(EARS, 0); on(EARS) = 1; tune(CAR, 1); on(CAR) = 0; }

// The title's part: the earbuds come out at the door and go back in once outside.
void getIn(Radio& r) {
    w.usingCar = true; run(r, .8);
    if (w.carRadio) on(EARS) = 0;  // muted by the title, but still on Jason's head
    run(r, .7);
    w.seated = true; run(r, .5);
}
void getOut(Radio& r, bool engineFirst = false) {
    if (engineFirst) { on(CAR) = 0; run(r, .6); }
    w.seated = false; run(r, 1);
    w.usingCar = false; run(r, .3);
    run(r, 1);
}
struct Switched : Radio {  // everything that is off until asked for, but for the last two
    explicit Switched(const Host& h) : Radio(h) { set.holdOn = set.putBack = set.onExit = set.toCar = set.toEars = set.stayOn = true; }
};
}  // namespace

int main() {
    setup();
    {   // as installed: the game does as it does without the mod
        reset();
        Radio r(host());
        run(r, 40); getIn(r); on(CAR) = 1; run(r, 3); w.wearing = false; getOut(r); run(r, 20);
        w.wearing = true, on(EARS) = 1; run(r, 40);
        w.inside = true; run(r, 1); w.wearing = false, on(EARS) = 0; run(r, 2); w.inside = false; run(r, 30);
        assert(!w.puts && !w.tunes[CAR] && !w.tunes[EARS] && !w.ons[CAR] && !w.ons[EARS] && !w.offs && !r.bridging() && !r.onDemand());
    }
    for (bool routed : {false, true}) {  // there and back, whichever way the title wants its radios told
        reset(); w.routed = routed;
        Switched r(host());
        run(r, 1);
        w.usingCar = true; run(r, .1);
        assert(tuned(CAR) == 0 && !on(CAR));  // tuned at the door, silent until seated
        getIn(r); run(r, 1);
        assert(tuned(CAR) == 0 && on(CAR) && w.tunes[CAR] == 1 && w.ons[CAR] == 1);
        tune(CAR, 1); run(r, 5);  // the player picks another station: theirs to keep
        assert(tuned(CAR) == 1 && w.tunes[CAR] == 1);
        getOut(r, routed);  // the second time, the engine takes the radio with it first
        assert(tuned(EARS) == 1 && on(EARS) && w.tunes[EARS] == 1);
        tune(EARS, 0); on(EARS) = 0; run(r, 5);
        assert(!on(EARS) && w.tunes[EARS] == 1);
    }
    {   // nothing playing: nothing switched on, either way
        reset(); on(EARS) = 0;
        Switched r(host());
        run(r, 3); getIn(r); run(r, 2);
        assert(!on(CAR) && w.tunes[CAR] == 0);
        getOut(r); run(r, 2);
        assert(!on(EARS) && w.tunes[EARS] == 0);
    }
    {   // switched off in the car: stays off outside
        reset();
        Switched r(host());
        run(r, 1); getIn(r); run(r, 2); on(CAR) = 0; run(r, 3); getOut(r);
        assert(!on(EARS));
    }
    {   // no earbuds owned; a bicycle; both directions off
        reset(); w.wearing = false; on(EARS) = 0;
        Switched r(host());
        run(r, 1); getIn(r); on(CAR) = 1; run(r, 1); getOut(r); run(r, 20);
        assert(w.tunes[EARS] == 0 && w.ons[EARS] == 0);
        w.wearing = true; run(r, 2); assert(w.tunes[EARS] == 0);  // put on much later: not our business
        reset(); w.carRadio = false;
        run(r, 1); getIn(r); run(r, 2); getOut(r); run(r, 2);
        assert(!w.tunes[CAR] && !w.tunes[EARS] && on(EARS) && tuned(EARS) == 0);
        reset(); r.set.toCar = r.set.toEars = false;
        run(r, 1); getIn(r); on(CAR) = 1; run(r, 2); getOut(r);
        assert(!w.tunes[CAR] && !w.tunes[EARS] && !w.ons[CAR] && !w.ons[EARS] && !w.offs);
    }
    {   // the story's radio, cutscenes and loading: hands off, and nothing remembered across them
        reset();
        Switched r(host());
        run(r, 1); w.cutscene = true; getIn(r); run(r, 2);
        assert(!w.tunes[CAR] && !w.ons[CAR]);
        reset(); run(r, 1); run(r, 1, false); getIn(r);
        reset(); run(r, 1); w.cutscene = true; run(r, .2); w.usingCar = w.seated = true; w.wearing = false; on(EARS) = 0; w.cutscene = false; run(r, 2);
        assert(!w.tunes[CAR]);
    }
    {   // the title switches the car's radio off just after getting in: on again
        reset();
        Switched r(host());
        run(r, 1); getIn(r); run(r, .7);
        assert(on(CAR)); on(CAR) = 0; run(r, 1);
        assert(on(CAR));
        run(r, 4); on(CAR) = 0; run(r, 2);  // later it is the player's doing
        assert(!on(CAR));
    }
    for (int how = 0; how < 6; ++how) {  // On Demand stays on the earbuds, whatever the car does when it starts
        reset(); tune(EARS, 2); w.engine = false;
        Switched r(host());
        run(r, 1); w.usingCar = true; run(r, .8); w.seated = true; run(r, 5);
        assert(r.bridging() && on(EARS) && !on(CAR) && !w.tunes[CAR]);
        w.engine = true;
        if (how != 1) tune(CAR, 0), on(CAR) = 1;          // its own station
        if (how == 2) on(EARS) = 0;                       // and the title silences the earbuds
        if (how == 3) run(r, 4), on(EARS) = 0, on(CAR) = 1;  // or does so late
        run(r, 1); assert(on(EARS) && !on(CAR) && tuned(EARS) == 2);
        run(r, 10); assert(!r.bridging() && on(EARS) && !on(CAR));
        if (how == 0) w.engine = false, run(r, 5), w.engine = true, tune(CAR, 1), on(CAR) = 1, on(EARS) = 0, run(r, 1), assert(on(EARS) && !on(CAR));  // stalled, started again
        if (how == 4) {  // lost in the car: its radio goes on with it, and hands it back outside
            w.wearing = false; on(EARS) = 0; run(r, 1); assert(on(CAR) && tuned(CAR) == 2); run(r, 5);
            w.wearing = true;
        }
        if (how == 5) {  // switched off by the player: off
            on(EARS) = 0; run(r, 10); assert(!on(EARS) && !on(CAR));
        }
        w.seated = false; run(r, .5); w.usingCar = false; run(r, 2);
        assert(on(EARS) == (how != 5) && tuned(EARS) == 2);
    }
    {   // the radio's off position doesn't go along
        reset(); tune(EARS, 3);
        Radio off(host());
        run(off, 1); w.usingCar = true; run(off, .8); assert(tuned(CAR) == 1);
    }
    for (int how = 0; how < 5; ++how) {  // a taxi ride, skipped by a fade or a cutscene: the headphones pick it up again
        reset(); w.driven = how != 2;  // 2: the player's own car
        Switched r(host());
        run(r, 1); getIn(r); run(r, 5);
        assert(on(CAR) && tuned(CAR) == 0);
        if (how == 3) on(CAR) = 0, run(r, 5);  // switched off during the ride: stays off
        w.faded = true; w.cutscene = how == 1; run(r, .5);
        on(CAR) = 0; run(r, 6);
        w.usingCar = w.seated = false; run(r, 5);  // still dark
        assert(!on(EARS) || how != 1);
        w.cutscene = false; w.faded = false;
        if (how == 4) on(EARS) = 1, tune(EARS, 1);  // the title did it: left alone
        run(r, 3);
        if (how < 2) assert(on(EARS) && tuned(EARS) == 0);
        if (how == 2 || how == 3) assert(!on(EARS));
        if (how == 4) assert(tuned(EARS) == 1);
    }
    for (int how = 0; how < 8; ++how) {  // headphones taken off: by a building, a load or a cutscene they go back on outside, by the player not
        reset();
        Switched r(host());
        r.set.putBack = how != 6;
        if (how == 7) w.wearing = false;
        run(r, how == 1 ? 5 : 60);
        assert(!w.sets);
        if (how == 0 || how == 5 || how == 6) w.inside = true, run(r, 5), w.wearing = false, w.refuses = how == 5, run(r, 60);
        if (how == 1) w.wearing = false;
        if (how == 2) w.wearing = false;
        if (how == 3) w.cutscene = true, run(r, 5), w.wearing = false, run(r, 5), w.cutscene = false;
        if (how == 4) w.inside = true, run(r, 5), w.inside = false, w.usingCar = w.seated = true, w.wearing = false, run(r, 20), assert(!w.puts), w.usingCar = w.seated = false;
        if (how == 7) w.inside = true, run(r, 5);
        assert(!w.puts);
        w.inside = false; run(r, 30);
        const bool back = how == 0 || how == 1 || how == 3 || how == 4;
        assert(w.puts == (back ? 1 : how == 5 ? 3 : 0) && w.wearing == back && !w.sets);
        if (back) w.wearing = false, run(r, 60), assert(w.puts == 1);  // then the player does
    }
    for (int how = 0; how < 3; ++how) {  // a change of clothes outdoors, or lost in a vehicle: back on, on foot; off again at once: the player
        reset();
        Switched r(host());
        run(r, 60);
        if (how) w.usingCar = w.seated = true, run(r, 10);
        w.clothes = how != 1; w.wearing = false; run(r, 10);
        assert(w.puts == (how ? 0 : 1));
        w.usingCar = w.seated = false; run(r, 8);
        assert(w.puts == 1 && w.wearing);
        w.clothes = true; w.wearing = false; run(r, 5); assert(w.puts == 2 && w.wearing && kept.on);  // twice in a row: still the game
        w.wearing = false; run(r, 60); assert(w.puts == 2 && !w.wearing && !kept.on);
        w.wearing = true; run(r, 30); w.wearing = false; run(r, 10); assert(w.puts == 3 && w.wearing);  // later, the game's doing again
    }
    for (int how = 0; how < 4; ++how) {  // taken off by the game with music on: back on, and the music goes on. Not if the player did it, nor much later, nor if it was off
        reset(); on(EARS) = how != 3; tune(EARS, 1);
        Switched r(host());
        w.inside = how == 2; run(r, 60);
        w.clothes = true; w.player = how == 1; w.wearing = false; on(EARS) = 0; run(r, how == 2 ? 70 : 10);
        w.inside = false; run(r, 10);
        assert(w.wearing == (how != 1) && on(EARS) == (how == 0) && tuned(EARS) == 1);
    }
    {   // a script takes them off time and again: always back on, later each time after the second; the player's word still counts
        reset();
        Switched r(host());
        run(r, 60); w.script = true;
        for (int i = 1; i <= 5; ++i) {
            w.wearing = false; run(r, 5); assert(w.puts == (i < 3 ? i : i - 1));
            run(r, 8); assert(w.puts == i && w.wearing && kept.on);
        }
        w.player = true; w.wearing = false; run(r, 60); assert(w.puts == 5 && !w.wearing && !kept.on);
    }
    {   // a script asks for them: refused outside in play, but not for the player, and not to one that never stops asking
        reset();
        Switched r(host());
        assert(!r.held()); run(r, 60); assert(r.held());
        w.inside = true; run(r, 2); assert(!r.held()); w.inside = false; run(r, 2); assert(r.held());
        w.cutscene = true; run(r, 1); assert(!r.held());
        Grip g;
        assert(!g.refuse(90000, false, false) && !g.refuse(90000, true, true));
        for (uint64_t t = 100000; t < 200000; t += 1000) assert(g.refuse(t, true, false));
        int n = 0;
        for (uint64_t t = 300000; t < 304000; t += 33) n += g.refuse(t, true, false);
        assert(n == Grip::kMost && g.refuse(306000, true, false));
    }
    for (const bool inside : {false, true}) {  // taken off in the items wheel: off for good, wherever that was
        reset();
        Switched r(host());
        w.inside = inside; run(r, 60);
        w.clothes = w.player = true; w.wearing = false; run(r, 10);
        w.player = w.inside = false; run(r, 60);
        assert(!w.puts && !w.wearing && !kept.on);
    }
    for (int how = 0; how < 6; ++how) {  // remembered from the last session: back on if they were on; the button puts them on in any case
        reset(); w.wearing = false;
        kept = {how == 5 ? 0 : kPair, how < 3, 0};
        w.inside = how == 1;
        Switched r(host());
        r.set.putBack = how != 2;
        run(r, 60);
        assert(w.puts == (how == 0) && w.wearing == (how == 0) && !w.sets);
        if (how == 1) w.inside = false, run(r, 5), assert(w.wearing);
        if (how == 3) w.wearing = true, run(r, 1), assert(kept.on && kept.writes == 1), run(r, 60), assert(kept.writes == 1);
        if (how == 2 || how == 4) assert(r.putOnNow()), run(r, 2), assert(w.wearing && w.puts == 1 && kept.on);
        if (how == 5) assert(!r.putOnNow()), run(r, 5), assert(!w.puts);
    }
    for (int how = 0; how < 5; ++how) {  // out of a car without them: on at once, and the car's music carries on
        reset(); w.wearing = false; on(EARS) = 0; w.usingCar = w.seated = true; on(CAR) = 1; tune(CAR, 1);
        kept = {how == 1 ? 0 : kPair, false, 0};  // the player had taken them off
        Switched r(host());
        r.set.onExit = how != 2; r.set.putBack = false;
        run(r, 60); assert(!w.puts);
        if (how == 3) on(CAR) = 0, run(r, 5);
        if (how == 4) w.cutscene = true, run(r, 2), w.cutscene = false, run(r, 5), assert(!w.puts);  // still in the car
        w.seated = false; run(r, 1); assert(!w.puts);
        w.usingCar = false; run(r, .5);
        const bool worn = how != 1 && how != 2;
        assert(w.puts == worn && w.wearing == worn);
        run(r, 1); assert(on(EARS) == (worn && how != 3) && (!on(EARS) || tuned(EARS) == 1));
        w.wearing = false; run(r, 30); assert(w.puts == worn);  // taken off on foot: off until the next ride
    }
    {   // refused by the title: given up, but not forgotten
        reset(); w.wearing = false; w.refuses = true; kept = {kPair, true, 0};
        Switched r(host());
        run(r, 60); assert(w.puts == 3 && kept.on && !kept.writes);
        w.refuses = false; assert(r.putOnNow()); run(r, 2); assert(w.wearing);
    }
    {   // never both: the car's radio on before its engine counts as ready, and earbuds the title forgot are switched off
        reset(); w.engine = false;
        Switched r(host());
        run(r, 1); w.usingCar = w.seated = true; run(r, 1); assert(r.bridging());
        on(CAR) = 1; run(r, .1); assert(!r.bridging());
        w.engine = true; run(r, 4); assert(on(CAR) && !on(EARS) && tuned(CAR) == 0);
        tune(EARS, 2); on(EARS) = 1; run(r, 1);  // On Demand chosen in the car: it runs on the earbuds
        assert(!on(CAR) && on(EARS) && tuned(EARS) == 2);
        on(CAR) = 1; run(r, 1); assert(!on(CAR) && on(EARS));  // the engine started again
        run(r, 10); tune(EARS, 0); run(r, 2);  // another station: the car's again
        assert(on(CAR) && !on(EARS) && tuned(CAR) == 0);
        tune(EARS, 2); on(EARS) = 1; run(r, 1); tune(CAR, 0); on(CAR) = 1; run(r, 2);
        assert(!on(CAR) != !on(EARS));  // never both
        on(EARS) = 0; on(CAR) = 1;
        tune(CAR, 1); run(r, .1); on(EARS) = 1; run(r, 1); assert(tuned(CAR) == 1 && !on(EARS));  // the car's was chosen last
        w.seated = false; run(r, .2); w.usingCar = false; run(r, 1); assert(on(EARS) && tuned(EARS) == 1);
    }
    {   // On Demand from door to door: on the earbuds all along, and left off when switched off
        reset(); tune(EARS, 2);
        Switched r(host());
        run(r, 1); getIn(r); run(r, 10);
        assert(on(EARS) && !on(CAR));
        const int ons = w.ons[EARS];
        getOut(r); run(r, 3); assert(on(EARS) && tuned(EARS) == 2 && w.ons[EARS] == ons);
        getIn(r); run(r, 8); on(EARS) = 0; run(r, 5); assert(!on(CAR) && !on(EARS));
        getOut(r); run(r, 3); assert(!on(EARS));
    }
    for (int how = 0; how < 3; ++how) {  // On Demand on the earbuds, and the player chooses in the seconds after the engine start
        reset(); tune(EARS, 2); w.engine = false;
        Switched r(host());
        run(r, 1); w.usingCar = true; run(r, .8); w.seated = true; run(r, 2);
        w.engine = true; tune(CAR, 0); on(CAR) = 1; on(EARS) = 0; run(r, 2.5);
        assert(on(EARS) && !on(CAR));  // the title's handover: undone
        if (how == 0) on(EARS) = 0, tune(CAR, 1), on(CAR) = 1;  // a car station
        if (how == 1) on(EARS) = 0;                             // off
        if (how == 2) tune(EARS, 1);                            // a station on the earbuds: the car's
        run(r, 2);
        assert(!on(EARS) && on(CAR) == (how != 1) && (how == 1 || tuned(CAR) == 1));
        if (how == 1) w.seated = false, run(r, .2), w.usingCar = false, run(r, 2), assert(!on(EARS));
    }
    {   // another station on a bike: On Demand doesn't come back at the end of the ride
        reset(); tune(EARS, 2); w.carRadio = false;
        Switched r(host());
        run(r, 1); getIn(r); run(r, 10); tune(EARS, 0); run(r, 1); getOut(r);
        assert(on(EARS) && tuned(EARS) == 0);
    }
    {   // a door opened and left again is no ride
        reset(); w.wearing = false; kept = {kPair, false, 0};
        Switched r(host());
        run(r, 60); w.usingCar = true; run(r, 1); w.usingCar = false; run(r, 10);
        assert(!w.puts);
    }
    {   // gone three times right after coming back in a cutscene is an answer too
        reset();
        Switched r(host());
        run(r, 60);
        for (int i = 0; i < 3; ++i) w.cutscene = true, run(r, 2), w.wearing = false, w.cutscene = false, run(r, 10);
        assert(w.puts == 2 && !w.wearing);
    }
    {   // no silence on the way in: the headphones play on until the engine runs, however long that takes
        reset(); w.engine = false;
        Switched r(host());
        run(r, 1); assert(!r.bridging());
        w.usingCar = true; run(r, .8); assert(r.bridging() && tuned(CAR) == 0);
        w.seated = true; run(r, 30); assert(r.bridging() && !on(CAR) && on(EARS));
        w.engine = true; run(r, .05); assert(!r.bridging() && on(CAR));
        on(EARS) = 0; run(r, 5); assert(!r.bridging());
        w.seated = false; run(r, .05); assert(r.bridging() && on(EARS));  // and on the way out, from the door
        w.usingCar = false; run(r, 1); assert(!r.bridging());
        reset(); w.engine = false; w.wearing = false; on(EARS) = 0;
        Radio bare(host());
        run(bare, 1); w.usingCar = w.seated = true; run(bare, 1); assert(!bare.bridging());
    }
    {   // a car that won't take it is left alone after a while
        reset(); w.stuck = true;
        Switched r(host());
        run(r, 1); getIn(r); run(r, 20);
        const int tunes = w.tunes[CAR];
        assert(tunes > 5 && tunes < 80);
        run(r, 20); assert(w.tunes[CAR] == tunes);
    }
    {   // earbuds stay in: the car's own radio is kept off
        reset(); w.carRadio = false; on(CAR) = 1;
        Switched r(host());
        r.set.keepEars = true;
        run(r, 1); getIn(r); run(r, 1);
        assert(w.offs == 1 && !on(CAR) && on(EARS) && tuned(EARS) == 0);
    }
    for (bool also : {false, true}) {  // a mission takes the headphones off in a building: no music over the dialogue
        reset();
        uint8_t& mission = img[0x9E40E38];
        Switched r(host());
        r.set.missions = also;
        run(r, 40); assert(r.held());
        mission = 1; run(r, 1); assert(r.held() == also && r.story() == !also && on(EARS));  // what plays is the game's business
        w.inside = true; run(r, 1); w.wearing = false, w.script = true, on(EARS) = 0; run(r, 2); w.script = false;
        w.inside = false; run(r, 20);
        assert(w.puts == also && on(EARS) == also);
        mission = 0; run(r, 20);
        assert(w.puts == 1 && w.wearing && on(EARS) == also && !r.story());  // back on afterwards, in silence
    }
    {   // on a mission the car's station isn't carried out of the car
        reset();
        Switched r(host());
        run(r, 1); getIn(r); run(r, 3); assert(on(CAR));
        img[0x9E40E38] = 1; getOut(r); run(r, 5);
        assert(!on(EARS) && w.tunes[EARS] == 0);
        img[0x9E40E38] = 0; run(r, 5); assert(!on(EARS));
    }
    {   // taken off by the player on a mission: they stay off
        reset();
        Switched r(host());
        run(r, 40); img[0x9E40E38] = 1; run(r, 5); w.wearing = false, w.player = true, on(EARS) = 0; run(r, 2); w.player = false; run(r, 60);
        img[0x9E40E38] = 0; run(r, 30); assert(!w.puts && !kept.on);
    }
    {   // off a mission, but someone is talking: after that
        reset();
        Switched r(host());
        run(r, 40); w.inside = true; run(r, 1); w.wearing = false, on(EARS) = 0; run(r, 1); w.inside = false, w.talking = true; run(r, 20); assert(!w.puts && !on(EARS));
        w.talking = false; run(r, 5); assert(w.puts == 1 && on(EARS));
    }
    {   // unknown build, changed code, failing calls
        reset();
        Host none = host(); none.titleBase = 0;
        Radio a(none); run(a, 1); getIn(a);
        reset(); img[0x173BD90] ^= 1; Radio b(host()); run(b, 1); getIn(b); img[0x173BD90] ^= 1;
        assert(!w.tunes[CAR]);
        reset(); w.fail = true; Radio c(host()); run(c, 1); w.fail = false; getIn(c);
        assert(!w.tunes[CAR]);
    }
    std::puts("core_test: ok");
}
