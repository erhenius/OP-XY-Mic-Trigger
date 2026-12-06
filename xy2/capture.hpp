#pragma once
#include "../core/mic_triggers.hpp"

namespace mic_triggers { namespace xy2 {
// Audio role only. AUX's source selector and the DMA stamp come from the same
// capture callback. Other lanes may be visited with the same stamp.
class Capture {
public:
    explicit Capture(Engine& engine) : engine_(engine) {}
    bool receiving() const { return receiving_; }

    void observe(u32 source, bool internal, const i32* pairs, u32 low, u32 high) {
        if (source != 14) return;
        if (!internal || !pairs) { lose_input(); return; }
        const Frame stamp = (Frame(high) << 32) | low;
        if (seen_ && stamp == stamp_) return;
        if (seen_ && stamp < stamp_) lose_input();
        stamp_ = stamp;
        seen_ = true;
        if (engine_.owner() < 0) { receiving_ = false; return; }
        receiving_ = true;
        engine_.process(pairs);
    }

    // Called in the serialized audio service loop. A stopped ADC can produce
    // no callback at all. Time is the role-local millisecond clock (wrap safe).
    void service(u32 milliseconds) {
        if (!receiving_ || !watching_ || observed_ != stamp_) {
            observed_ = stamp_;
            last_change_ = milliseconds;
            watching_ = receiving_;
            return;
        }
        if (milliseconds - last_change_ >= 40) lose_input();
    }
private:
    void lose_input() {
        if (receiving_) engine_.input_lost();
        receiving_ = watching_ = false;
        // Keep the last stamp so a repeated ADC buffer cannot start a second note.
    }
    Engine& engine_;
    Frame stamp_ = 0, observed_ = 0;
    u32 last_change_ = 0;
    bool seen_ = false, receiving_ = false, watching_ = false;
};
}}
