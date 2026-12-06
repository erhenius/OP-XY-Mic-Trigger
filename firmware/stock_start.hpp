#pragma once
#include <stock.hpp>

namespace mic_triggers { namespace firmware { namespace stock_start {
using opxy::u32;
constexpr u32 transport=0x86bd0064; // stock OP-XY 1.2.1
inline bool waiting() {
    using namespace opxy::platform;
    return byte(kPlaying+2) && !byte(kPlaying) && !byte(kPlaying+1) && !byte(transport+0x31);
}
inline bool first_note() {
    using namespace opxy::platform;
    if (!waiting()) return false;
    // Stock's live-note path requests transport at 0x8d594464. Play uses
    // the same request with the count-in selector set (Open-XY PR #414).
    // Keep the accepted record lock and start on the sound without a count-in.
    *at<volatile opxy::u8>(kPlaying+4)=0;
    stock<void(u32,u32)>(0x8d5aa9ee)(transport,1);
    return true;
}
}}}
