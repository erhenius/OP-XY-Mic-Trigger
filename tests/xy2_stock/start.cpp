#include "stock.hpp"
#include <cstdio>
#include <cstdlib>

namespace {
using opxy::u8;
using opxy::u32;
u8 sequencer[5]{}, counting=0;
unsigned requests=0;
void verify(bool ok,const char* why) {
    if (!ok) { std::fprintf(stderr,"%s\n",why); std::exit(1); }
}
void request(u32 transport,u32 play) {
    verify(transport==0x86bd0064 && play==1 && sequencer[2] && !sequencer[4],"native first-note call");
    ++requests;
}
}
namespace opxy { namespace platform {
u32 byte(u32 address) {
    if (address==0x86bd0064+0x31) return counting;
    verify(address>=kPlaying && address<kPlaying+5,"unexpected transport byte");
    return sequencer[address-kPlaying];
}
template<> volatile u8* at<volatile u8>(u32 address) {
    verify(address==kPlaying+4,"attempted to write outside the count-in selector");
    return &sequencer[4];
}
template<> auto stock<void(u32,u32)>(u32 address) -> void(*)(u32,u32) {
    verify(address==0x8d5aa9ee,"unexpected stock transport function");
    return request;
}
}}
#include "../../firmware/stock_start.hpp"

int main() {
    using namespace mic_triggers::firmware::stock_start;
    sequencer[3]=1;
    verify(!waiting() && !first_note(),"holding Record by itself started transport");
    sequencer[2]=1; sequencer[3]=0; sequencer[4]=1;
    verify(waiting() && first_note() && requests==1 && sequencer[2],"accepted arm failed to start on a note");
    counting=1;
    verify(!first_note(),"interrupted an existing count-in");
    counting=0;
    for (unsigned i=0;i<2;++i) {
        sequencer[i]=1;
        verify(!first_note(),"restarted a rolling transport");
        sequencer[i]=0;
    }
    sequencer[2]=0;
    verify(!first_note() && requests==1,"a cancelled arm started playback");
    std::puts("PASS stock first-note request, record latch, count-in and both play flags");
}
