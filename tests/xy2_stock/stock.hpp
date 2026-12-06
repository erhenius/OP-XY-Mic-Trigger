#pragma once
#include <opxy/types.hpp>
// Host declarations for the pinned AUX and native transport adapters.
namespace opxy { namespace platform {
constexpr u32 kPlaying=0x860c9b39;
u32 word(u32 address);
u32 byte(u32 address);
template<class T> T* at(u32);
template<class F> F* stock(u32);
}}
