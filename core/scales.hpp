#pragma once

namespace mic_triggers {
struct Scale { const char* name; unsigned mask; };
static const char* const root_names[12]={"C","C#","D","D#","E","F","F#","G","G#","A","Bb","B"};
#define D(n) (1u<<(n))
static const Scale scales[]={
    {"Off",0xfff},
    {"Major",0xab5},{"Natural Minor",0x5ad},{"Dorian",0x6ad},{"Phrygian",0x5ab},
    {"Lydian",0xad5},{"Mixolydian",0x6b5},{"Locrian",0x56b},
    {"Major Pentatonic",0x295},{"Minor Pentatonic",0x4a9},{"Minor Blues",0x4e9},
    {"Harmonic Minor",0x9ad},{"Melodic Minor (asc.)",0xaad},
    {"Phrygian Dominant",D(0)|D(1)|D(4)|D(5)|D(7)|D(8)|D(10)},
    {"Double Harmonic Major",D(0)|D(1)|D(4)|D(5)|D(7)|D(8)|D(11)},
    {"Hungarian Minor",D(0)|D(2)|D(3)|D(6)|D(7)|D(8)|D(11)},
    {"Whole Tone",0x555},{"Diminished Half-Whole",0x6db}};
#undef D
inline int snap(int pitch,int root,int scale) {
    for(int distance=0;distance<12;++distance){
        int up=pitch+distance,down=pitch-distance;
        if(up<128 && (scales[scale].mask & (1u<<((up+12-root)%12))))return up;
        if(down>=0 && (scales[scale].mask & (1u<<((down+12-root)%12))))return down;
    }
    return pitch;
}
constexpr int scale_count=sizeof(scales)/sizeof(scales[0]);
}
