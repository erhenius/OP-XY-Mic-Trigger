#include <cassert>
#include <cstdio>
#include <stock.hpp>

namespace {
using opxy::u32;
constexpr u32 controller = 0x860c6adc, track = 3;
constexpr __UINT64_TYPE__ stock_time = 0x1234567887654321ull;
u32 player, enabled, takes_keys, special_route, generation, loading, count, attacks, releases;
u32 pending_release_flags, expected_key=58;
bool sounding;
u32 is_enabled(u32 t) { assert(t==track); return enabled; }
u32 takes_input(u32 t) { assert(t==track); return takes_keys; }
u32 routing_mode(u32 t) { assert(t==track); return special_route; }
__UINT64_TYPE__ now(u32 c) { assert(c==controller); return stock_time; }
void attack(u32 c,u32 t,u32 k,u32 gate1,u32 gate2,u32 v,u32 a6,u32 src,
            u32 lo,u32 hi,u32 flags,const void* event) {
    assert(c==controller && t==track && k==expected_key && v==79);
    // Verified from the normalized keyboard call at 8d594376 in stock 1.2.1.
    assert(gate1==0xffffffffu && gate2==0xffffffffu && !a6 && src==1 && !event);
    assert(flags == ((takes_keys ? 2u : 0u) | (special_route ? 8u : 0u)));
    assert(lo==u32(stock_time) && hi==u32(stock_time >> 32));
    pending_release_flags=flags & 2;
    sounding=true;
    ++attacks;
}
void release(u32 c,u32 t,u32 k,u32 src,u32 flags,const void* event) {
    assert(c==controller && t==track && k==expected_key && src==1 && !event);
    assert(sounding && flags==pending_release_flags);
    sounding=false;
    ++releases;
}
}
namespace opxy { namespace platform {
u32 word(u32 address) {
    switch (address) {
    case 0x840a0524: return 1;
    case 0x840a0538: return generation;
    case 0x840a0528: return loading;
    case controller + 0x3048: return count;
    case 0x84efc768 + 4 * track: return player;
    default: assert(false); return 0;
    }
}
template<> decltype(now)* stock<decltype(now)>(u32 a) { assert(a==0x8d59357c); return now; }
template<> decltype(attack)* stock<decltype(attack)>(u32 a) { assert(a==0x8d595738); return attack; }
template<> decltype(release)* stock<decltype(release)>(u32 a) { assert(a==0x8d595420); return release; }
template<> decltype(is_enabled)* stock<decltype(is_enabled)>(u32 a) {
    switch (a) {
    case 0x8d586150: return is_enabled;
    case 0x8d57f29c: return takes_input;
    case 0x8d57f260: return routing_mode;
    default: assert(false); return nullptr;
    }
}
}}
#include "../firmware/player_input.hpp"

int main() {
    mic_triggers::firmware::PlayerInput input;
    auto press = [&]() { return input.deliver(true,track,58,79); };
    auto lift = [&]() { return input.deliver(false,track,58,0); };
    assert(!press() && !lift());
    player=1;
    assert(!press() && !lift());  // bypassed with its object still present
    enabled=1;
    for (unsigned mode=0;mode<4;++mode) {
        takes_keys=mode & 1;
        special_route=mode >> 1;
        assert(press() && press() && sounding && attacks==mode+1);
        takes_keys=!takes_keys; // release must match the note stock actually accepted
        enabled=0;
        assert(lift() && !sounding && !lift() && releases==attacks);
        enabled=1;
    }
    count=32;
    assert(press() && attacks==4 && !lift());
    count=0; assert(press() && attacks==5);
    ++generation; sounding=false;
    assert(!lift() && releases==4);
    loading=1; assert(press() && attacks==5);
    loading=0; assert(press() && attacks==6 && lift() && releases==5);
    player=enabled=takes_keys=special_route=0;
    const unsigned keys[]={61,53,61};
    for (unsigned key:keys) {
        expected_key=key;
        assert(input.deliver(true,track,key,79,true) && sounding);
        assert(input.deliver(false,track,key,0) && !sounding);
    }
    puts("PASS F3 and Db4 use native pad setup without a player");
    puts("PASS held-key arguments, active and bypassed player routing, matched release after mode change");
}
