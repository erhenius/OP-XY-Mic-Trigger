#pragma once
#include "../core/mic_triggers.hpp"

namespace mic_triggers { namespace xy2 {
// GUI-side clock fit. The registered service echoes a probe with the end frame
// of the latest audio input block. Microseconds come exclusively from the GUI.
// Audio and GUI processor cycle counts are never treated as a shared clock.
class FrameClock {
public:
    void start(u32 epoch) { epoch_=epoch; pending_=false; anchors_=0; sequence_=0; }
    u32 probe(Frame gui_us) {
        if (!epoch_) return 0;
        if (++sequence_==0) ++sequence_;
        sent_=gui_us; pending_=true; return sequence_;
    }
    bool echo(u32 epoch,u32 sequence,Frame audio_frame,Frame gui_us) {
        if (!pending_ || epoch!=epoch_ || sequence!=sequence_) return false;
        pending_=false;
        if (gui_us<sent_ || gui_us-sent_>8000) return false;
        const Frame mid=sent_+(gui_us-sent_)/2;
        if (anchors_) {
            if (mid<=anchor_us_) return false;
            const Frame elapsed=mid-anchor_us_;
            if (elapsed<15000) return false;
            const Frame advance=audio_frame>=anchor_frame_?audio_frame-anchor_frame_:0;
            const Frame expected=elapsed<=200000 ? samples(elapsed) : 0;
            const Frame error=advance>expected ? advance-expected : expected-advance;
            // Includes block phase and different forward/return service times.
            if (elapsed>200000 || audio_frame<=anchor_frame_ || error>256) anchors_=0;
        }
        anchor_us_=mid; anchor_frame_=audio_frame;
        if (anchors_<2) ++anchors_;
        return anchors_==2;
    }
    bool frame_at(Frame gui_us,Frame& result) const {
        if (anchors_<2) return false;
        if (gui_us>=anchor_us_) {
            const Frame delta=gui_us-anchor_us_;
            if (delta>100000) return false;
            result=anchor_frame_+samples(delta);
        } else {
            const Frame delta=anchor_us_-gui_us;
            if (delta>100000 || samples(delta)>anchor_frame_) return false;
            result=anchor_frame_-samples(delta);
        }
        return true;
    }
private:
    static Frame samples(Frame microseconds) { return (microseconds*sample_rate+500000)/1000000; }
    Frame sent_=0, anchor_us_=0, anchor_frame_=0;
    u32 epoch_=0,sequence_=0;
    unsigned anchors_=0;
    bool pending_=false;
};
}}
