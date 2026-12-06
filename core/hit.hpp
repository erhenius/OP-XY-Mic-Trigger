#pragma once
#include <opxy/types.hpp>

namespace mic_triggers {
using opxy::i32;
using opxy::i64;
using opxy::u8;
using opxy::u32;

// A learned sound consists of spectral and temporal proportions, independent of gain.
struct Fingerprint {
    u8 band[4], envelope[4];
};

// Compare a fresh attack with the recent tail. One delayed block lets an
// attack rise over several samples before it contributes to its own baseline.
struct HitEnvelope {
    unsigned peak=0, previous=0, tail=0, count=0;
    bool push(unsigned level,unsigned threshold) {
        const bool rise=level>=threshold && level>tail+tail*3/4+threshold/2;
        if (level>peak) peak=level;
        if (++count==64) {
            const unsigned decay=tail-(tail+7)/8;
            tail=previous>decay ? previous : decay;
            previous=peak; peak=count=0;
        }
        return rise;
    }
};

inline unsigned delta(int a, int b) { return static_cast<unsigned>(a > b ? a-b : b-a); }

struct HitWindow {
    static constexpr unsigned frames = 512;
    i32 low[3];
    u32 bands[4], envelope[4], count, peak;

    void start() { *this = HitWindow{}; }
    void push(i32 sample) {
        low[0] += (sample - low[0]) >> 5;
        low[1] += (sample - low[1]) >> 3;
        low[2] += (sample - low[2]) >> 1;
        const i32 part[4] = {low[0], low[1]-low[0], low[2]-low[1], sample-low[2]};
        for (unsigned i=0; i<4; ++i) bands[i] += delta(part[i],0);
        const unsigned level = delta(sample,0);
        envelope[count / (frames/4)] += level;
        if (level > peak) peak = level;
        ++count;
    }
    Fingerprint finish() const {
        Fingerprint result{};
        u32 total_band=0, total_time=0;
        for (unsigned i=0; i<4; ++i) { total_band+=bands[i]; total_time+=envelope[i]; }
        for (unsigned i=0; i<4; ++i) {
            result.band[i] = total_band ? u8((i64(bands[i])*255)/total_band) : 0;
            result.envelope[i] = total_time ? u8((i64(envelope[i])*255)/total_time) : 0;
        }
        return result;
    }
};

inline unsigned distance(const Fingerprint& a, const Fingerprint& b) {
    unsigned bands=0, time=0;
    for (unsigned i=0; i<4; ++i) {
        bands+=delta(a.band[i],b.band[i]);
        time+=delta(a.envelope[i],b.envelope[i]);
    }
    return 2*bands+time;
}

struct Binding { Fingerprint sound{}; u8 key=0; bool set=false; };
constexpr unsigned slots=8;

inline int match(const Binding (&bindings)[slots], const Fingerprint& sound) {
    unsigned best=2000, second=2000;
    int winner=-1;
    for (unsigned i=0; i<slots; ++i) {
        if (!bindings[i].set) continue;
        const unsigned score=distance(bindings[i].sound,sound);
        if (score<best) { second=best; best=score; winner=int(i); }
        else if (score<second) second=score;
    }
    return best<=146 && second-best>=20+best/5 ? winner : -1;
}
}
