#pragma once
#include "scales.hpp"

namespace mic_triggers {
enum HarmonyMode { single_note, sung_roots, progression };
struct Progression { const char* name; int scale, length, degrees[4]; };
constexpr Progression progressions[]={
    {"I-V-vi-IV",1,4,{1,5,6,4}},
    {"ii-V-I",1,3,{2,5,1}},
    {"I-vi-ii-V",1,4,{1,6,2,5}},
    {"i-VI-III-VII",2,4,{1,6,3,7}},
    {"i-IV",3,2,{1,4}},
    {"I-IV-V",1,3,{1,4,5}}
};
constexpr int progression_count=sizeof(progressions)/sizeof(progressions[0]);
inline int scale_step(int key,int root,int scale,int steps) {
    while (steps) {
        ++key;
        if (scales[scale].mask & (1u<<((key+12-root)%12))) --steps;
    }
    return key;
}
struct Triad { int low, middle, high; };
class Harmony {
public:
    Triad attack(int pitch,int mode,int root,int scale,int preset) {
        if (mode==sung_roots) {
            if (!scale) scale=1;
            return stack(snap(pitch,root,scale),root,scale);
        }
        const Progression& p=progressions[preset];
        if (!started_) {
            tonic_=12*(pitch/12)+root;
            if (tonic_-pitch>6) tonic_-=12;
            if (pitch-tonic_>6) tonic_+=12;
            if (tonic_<0) tonic_+=12;
        }
        int key=scale_step(tonic_,root,p.scale,p.degrees[step_]-1);
        step_=(step_+1)%p.length;
        Triad chord=stack(key,root,p.scale);
        if (started_) chord=nearest(chord);
        previous_=chord; started_=true;
        return chord;
    }
private:
    static Triad stack(int key,int root,int scale) {
        int third=scale_step(key,root,scale,2);
        int fifth=scale_step(third,root,scale,2);
        while (fifth>127) { key-=12; third-=12; fifth-=12; }
        return {key,third,fifth};
    }
    static int distance(int a,int b) { return a>b ? a-b : b-a; }
    Triad nearest(Triad chord) const {
        Triad best=chord; int score=400;
        for (int inversion=0;inversion<3;++inversion) {
            int low=chord.low%12;
            for (;low+chord.high-chord.low<=127;low+=12) {
                Triad v={low,low+chord.middle-chord.low,low+chord.high-chord.low};
                int cost=distance(v.low,previous_.low)+distance(v.middle,previous_.middle)+distance(v.high,previous_.high);
                if (cost<score) { score=cost; best=v; }
            }
            chord={chord.middle,chord.high,chord.low+12};
        }
        return best;
    }
    int step_=0, tonic_=0;
    bool started_=false;
    Triad previous_{};
};
}
