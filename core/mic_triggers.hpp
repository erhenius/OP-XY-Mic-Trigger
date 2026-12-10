#pragma once
#include "hit.hpp"
#include "indicator.hpp"
#include "pitch_tracker.hpp"

namespace mic_triggers {
using Frame = __UINT64_TYPE__;
constexpr unsigned sample_rate=44100;
constexpr int destinations=16; // opaque slots; the device adapter resolves note-capable destinations
enum class Mode { hit, hum };
enum class Pitch { notes, bends };
enum class Hear { live, next_pass };
enum class Type { note_on, bend, note_off, learned, rejected };
constexpr int lock_steps=20, default_lock=12; // five percent per detent

struct Settings {
    Mode mode=Mode::hit;
    Pitch pitch=Pitch::notes;
    Hear hear=Hear::live;
    int transpose=0;
    int pitch_lock=default_lock;
    int harmony=0, progression_index=0;
    int scale=0, root=0; // 0 is chromatic (off), roots count from C
};
struct Destination { Settings settings{}; Binding bindings[slots]{}; };
struct Event {
    Type type;
    Frame at, available;  // original audio position, and end of block at which the decision was available
    int target, key, velocity, cents;
    bool live, record;    // independent delivery flags; neither is needed for visual recognition
};
using Emit = void (*)(void*, const Event&);

class Engine {
public:
    Engine(Emit emit, void* context) : emit_(emit), context_(context) {}
    bool configure(int target, Settings settings);
    bool activate(int target);
    void disable();
    void input_lost();
    void clear_project();
    void set_recording(bool enabled);
    bool learn(unsigned slot);
    void suppress_control_click();
    bool settling() const { return suppress_hit_; }
    bool bind(unsigned key);
    bool assign_note(int target, unsigned slot, unsigned key);
    void cancel_learn();
    unsigned save_settings(u8* out, unsigned capacity) const;
    bool load_settings(const u8* in, unsigned size);
    void process(const i32* interleaved);
    int owner() const { return owner_; }
    int learning_slot() const { return learning_; }
    bool waiting_for_key() const { return waiting_key_; }
    Frame now() const { return frame_; }
    Indicator indicator() const {
        if (owner_<0) return Indicator::off;
        return melody_.on || frame_<hit_flash_until_ ? Indicator::recognized : Indicator::listening;
    }
    const Destination* destination(int id) const { return id>=0 && id<destinations ? &dest_[id] : nullptr; }

private:
    struct Voice {
        bool on=false, live=false, record=false;
        int key=0, cents=0;
        Frame due=0;
    };
    struct HumArticulation {
        static constexpr unsigned window=256; // 5.8 ms at 44.1 kHz
        void push(i32 sample, unsigned level, unsigned noise, Frame when);
        Frame closure_at=0, attack_at=0;
        unsigned attack_peak=0;
    private:
        i32 previous_sample=0;
        unsigned count=0, level_sum=0, slope_sum=0, largest_slope=0, window_peak=0;
        unsigned vowel_level=0, vowel_brightness=0, previous_level=0;
        unsigned quiet_windows=0, lowest_level=0;
        bool consonant=false, fast_closure=false;
    };
    void reset_pitch_votes();
    void reset_input();
    void close_all();
    void send(Type, Frame at, int key, int vel, int cents, bool live, bool record);
    void attack(Voice&, Frame at, int key, int velocity, int cents);
    void release(Voice&, Frame at);
    void split_recording(Voice&);
    void onset(Frame when, unsigned level);
    void hit_ready();
    void pitch_ready(Frame end);
    void pitch_value(int cents, Frame evidence);
    void sample(i32 value, Frame when);
    static int period_cents(i32 period);

    Destination dest_[destinations]{};
    Emit emit_;
    void* context_;
    int owner_=-1;
    Frame frame_=0, available_=0, began_=0, last_above_=0, last_voiced_=0, last_expression_=0;
    Frame recording_since_=0;
    Frame hit_flash_until_=0;
    Frame click_at_=0;
    unsigned quiet_after_click_=0;
    bool suppress_hit_=false;
    bool recording_=false, onset_record_=false, gate_=false, collecting_=false;
    i32 noise_q8_=16*256;
    unsigned velocity_peak_=0;
    PitchTracker tracker_{};
    HitWindow hit_{};
    HitEnvelope hit_envelope_{};
    HumArticulation articulation_{};
    Voice melody_{}, drums_[slots]{};
    int learning_=-1;
    bool waiting_key_=false;
    Fingerprint lesson_{};
    int last_pitch_=-1, jump_pitch_=-1, jump_count_=0, step_key_=-1, step_count_=0;
    int pitch_history_[2]{};
    unsigned pitch_history_count_=0;
    Frame step_at_=0, jump_at_=0;
};
}
