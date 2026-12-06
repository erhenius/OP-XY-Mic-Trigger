#include "collection.hpp"
#include "element_stock.hpp"
#include <cstdio>

namespace {
using namespace opxy;
u32 input,stamp,forwarded;
const i32* last_input;
u32 select_input() { return input; }
void stock_copy(u32,const i32* pairs) { ++forwarded; last_input=pairs; }
}
namespace opxy { namespace platform {
u32 word(u32 address) {
    // Both AUX destinations and active monitoring return zero throughout the test.
    return address==0x08034f68 ? stamp : 0;
}
template<> auto stock<u32()>(u32) -> u32(*)() { return select_input; }
template<> auto stock<void(u32,const i32*)>(u32) -> void(*)(u32,const i32*) { return stock_copy; }
}}
int main() {
    using namespace mic_triggers;
    Engine engine([](void*,const Event&){},nullptr);
    xy2::Capture input_role(engine);
    xy2::audio_capture=&input_role;
    engine.activate(5);
    i32 pairs[128], before[128];
    for (int i=0;i<128;++i) before[i]=pairs[i]=(i+1)*12500;
    for (unsigned i=0;i<7;++i) {
        input=i==2?1:0;
        if (aux_lfo_mic_input_lane()!=input) return 1;
        stamp=i==1 ? 0 : i;
        const auto* expected=i==5 ? nullptr : pairs;
        aux_lfo_observe_mic(i==4 ? 12 : 14,expected);
        if (forwarded!=i+1 || last_input!=expected) return 2;
        if (aux_lfo::mic_q31_from_stock()!=0) return 3;
    }
    if (engine.now()!=3*64 || __builtin_memcmp(before,pairs,sizeof(pairs))) return 4;
    std::puts("PASS public AUX input callback, 7 stock forwards, no AUX mic destination selected, input samples unchanged");
}
