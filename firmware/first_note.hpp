#pragma once
#include "../xy2/sequencer.hpp"

namespace mic_triggers { namespace firmware {
using xy2::Pattern;
using xy2::TakeNote;

// Observe the arm stock actually accepted. Physical Play, Stop and keyboard
// starts retain ownership while stock is processing their queued transitions.
class RecordStandby {
public:
    Frame observe(bool stopped_armed, const Pattern* target, Frame now) {
        if (!stopped_armed) { since_=0; manual_=false; }
        else if (since_ && (!target || !(pattern_==*target))) yield_to_stock();
        else if (!since_ && !manual_ && target) { pattern_=*target; since_=now; }
        return since_;
    }
    void yield_to_stock() { since_=0; manual_=true; }
    bool matches(const Pattern& p) const { return since_ && pattern_==p; }
private:
    Pattern pattern_{};
    Frame since_=0;
    bool manual_=false;
};

// The pattern editor uses 1920 ticks per quarter and the selected track's
// speed ratio. This conversion is needed only until stock's playhead moves.
struct StartRate {
    u32 bpm_x10, numerator, denominator;
    bool valid() const {
        return bpm_x10>=200 && bpm_x10<=3000 && numerator && numerator<=1024 &&
               denominator && denominator<=1024;
    }
};

class FirstNoteTake {
public:
    bool active() const { return phase_!=idle; }
    bool pending() const { return phase_==starting; }
    void clear() { phase_=idle; count_=0; observed_=false; }
    bool matches(const Pattern& p) const { return pattern_==p; }
    void begin(const Pattern& p, Frame onset, StartRate rate) {
        clear();
        pattern_=p; origin_=onset; rate_=rate; phase_=starting;
    }
    bool expired(Frame frame) const {
        // A normal start takes a few controller ticks. Never retain a take
        // for an unrelated count-in or publish a bar of hidden notes later.
        return pending() && frame>origin_+sample_rate/3;
    }
    i32 position(Frame frame,i32 native,bool playing) {
        const u32 length=pattern_.length;
        const u32 stock=native<0 ? u32(i32(length)+native) : u32(native);
        if (phase_==following) return i32((stock+offset_)%length);
        const Frame elapsed=frame>=origin_ ? frame-origin_ : 0;
        const Frame divisor=Frame(600)*sample_rate*rate_.denominator;
        const Frame ticks=(elapsed*rate_.bpm_x10*1920*rate_.numerator+divisor/2)/divisor;
        const u32 relative=u32(ticks%length);
        if (playing && observed_ && native!=previous_) {
            // Carry the first attack's timing into the measured stock clock.
            // Subsequent tempo changes, swing and loop wraps use that clock.
            offset_=(relative+length-stock)%length;
            phase_=following;
        }
        previous_=native; observed_=playing;
        return i32(relative);
    }
    bool keep(const TakeNote& n) {
        if (count_==capacity) return false;
        notes_[count_++]=n;
        return true;
    }
    template<class Write> void publish(Write write) {
        for (unsigned i=0;i<count_;++i) write(pattern_,notes_[i]);
        count_=0;
    }
private:
    enum { idle, starting, following } phase_=idle;
    static constexpr unsigned capacity=120; // stock pattern note limit
    Pattern pattern_{};
    Frame origin_=0;
    StartRate rate_{};
    u32 offset_=0;
    i32 previous_=0;
    TakeNote notes_[capacity]{};
    unsigned count_=0;
    bool observed_=false;
};
}}
