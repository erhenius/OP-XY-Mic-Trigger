#pragma once
#include "../core/mic_triggers.hpp"
#include "../core/harmony.hpp"

namespace mic_triggers { namespace xy2 {
enum class Control : u8 { arm, mode, hear, pitch, transpose, learn, bind, rebind, cancel, click_guard, pitch_lock, scale, root, harmony, progression_index };
struct Command { Control control; int target, slot, value; };
enum class Lesson : u8 { idle, sound, key, settling };
struct View {
    int owner = -1;
    Settings settings{};
    int keys[slots]{};
    bool learned[slots]{};
    Lesson lesson = Lesson::idle;
    unsigned learning_slot = 0;
    Indicator indicator = Indicator::off;
    bool input_seen = false, write_failed = false, record_ready = false, note_saved = false, playing = false;
    bool waiting_first = false;
};
// Applied on the audio role at a serialized block boundary. Successful learn
// events change the lesson prompt; a stale key cannot bind on a new owner.
class Controls {
public:
    explicit Controls(Engine& engine) : engine_(engine) {}
    View view(int target) const {
        View v;
        const Destination* d = engine_.destination(target);
        if (!d) return v;
        v.owner = engine_.owner(); v.settings = d->settings;
        v.indicator = engine_.indicator();
        if (target == v.owner && engine_.learning_slot() >= 0) {
            v.lesson = engine_.waiting_for_key() ? Lesson::key : engine_.settling() ? Lesson::settling : Lesson::sound;
            v.learning_slot = unsigned(engine_.learning_slot());
        }
        for (unsigned i=0; i<slots; ++i) { v.keys[i] = d->bindings[i].key; v.learned[i] = d->bindings[i].set; }
        return v;
    }
    bool apply(Command c) {
        const Destination* d = engine_.destination(c.target);
        if (!d || c.slot < 0 || c.slot >= int(slots)) return false;
        const bool owner = c.target == engine_.owner();
        Settings s = d->settings;
        switch (c.control) {
        case Control::arm:
            if (c.value != 0 && c.value != 1) return false;
            if (c.value && !owner) return engine_.activate(c.target);
            if (!c.value && owner) engine_.disable();
            return true;
        case Control::learn:
            if (!owner || !engine_.learn(unsigned(c.slot))) return false;
            engine_.suppress_control_click();
            return true;
        case Control::click_guard:
            if (owner) engine_.suppress_control_click();
            return true;
        case Control::bind:
            return owner && engine_.learning_slot() == c.slot && engine_.bind(unsigned(c.value));
        case Control::rebind: return engine_.assign_note(c.target, unsigned(c.slot), unsigned(c.value));
        case Control::cancel: if (owner) engine_.cancel_learn(); return true;
        case Control::transpose:
            if (c.value < -48 || c.value > 48) return false;
            s.transpose = c.value; break;
        case Control::scale: s.scale=c.value; break;
        case Control::harmony: s.harmony=c.value; break;
        case Control::progression_index: s.progression_index=c.value; break;
        case Control::root: s.root=c.value; break;
        case Control::pitch_lock:
            s.pitch_lock=c.value; break;
        case Control::mode:
        case Control::hear:
        case Control::pitch:
            if (c.value != 0 && c.value != 1) return false;
            if (c.control == Control::mode) s.mode = c.value ? Mode::hum : Mode::hit;
            if (c.control == Control::hear) s.hear = c.value ? Hear::next_pass : Hear::live;
            if (c.control == Control::pitch) s.pitch = c.value ? Pitch::bends : Pitch::notes;
            break;
        default: return false;
        }
        return engine_.configure(c.target, s);
    }
private:
    Engine& engine_;
};

struct Sender { void* context; bool (*send)(void*, Command); };
class Panel {
public:
    explicit Panel(Sender sender) : sender_(sender) {}
    // Called only for the explicit entry in the existing preset settings menu.
    bool enter(int target, bool note_capable) {
        if (!note_capable || target < 0 || target >= destinations) return false;
        leave(); target_ = target; return true;
    }
    void leave() {
        if (target_ >= 0) send(Control::cancel, 0);
        target_ = -1; map_ = false; row_ = slot_ = 0;
    }
    int target() const { return target_; }
    int row() const { return row_; }
    int slot() const { return slot_; }
    bool map() const { return map_; }
    bool turn(unsigned knob, int steps, const View& v, bool bends_supported) {
        if (target_ < 0 || knob < 1 || knob > 3) return false;
        if (!steps) return true;
        if (v.lesson != Lesson::idle) return true;
        if (map_) {
            if (knob == 1) slot_ = adjust(slot_, steps, 0, int(slots)-1);
            else if (v.learned[slot_]) send(Control::rebind, adjust(v.keys[slot_], steps, 0, 127));
        } else if (knob == 1) row_ = adjust(row_, steps, 0, rows(v)-1);
        else {
            const int direction = steps > 0;
            if (row_ == 0) send(Control::arm, direction);
            if (row_ == 1) send(Control::mode, direction);
            if (row_ == 2 && v.settings.mode == Mode::hit) map_ = direction != 0;
            if (row_ == 2 && v.settings.mode == Mode::hum) {
                if (bends_supported) send(Control::pitch, direction);
                else send(Control::pitch_lock, adjust(v.settings.pitch_lock, steps, 0, lock_steps));
            }
            if (row_ == 3 && v.settings.mode == Mode::hum)
                send(Control::transpose, adjust(v.settings.transpose, steps, -48, 48));
            if (row_ == (v.settings.mode == Mode::hum ? 4 : 3)) send(Control::hear, direction);
            if (v.settings.mode == Mode::hum && v.settings.harmony!=progression && row_ == 5) {
                const int minimum=v.settings.harmony==sung_roots?1:0;
                const int scale=v.settings.scale<minimum?minimum:v.settings.scale;
                send(Control::scale,adjust(scale,steps,minimum,scale_count-1));
            }
            if (v.settings.mode == Mode::hum && row_ == 6)
                send(Control::root, adjust(v.settings.root, steps, 0, 11));
            if (v.settings.mode==Mode::hum && row_==7)
                send(Control::harmony,adjust(v.settings.harmony,steps,single_note,progression));
            if (v.settings.mode==Mode::hum && row_==8 && v.settings.harmony==progression)
                send(Control::progression_index,adjust(v.settings.progression_index,steps,0,progression_count-1));
        }
        return true;
    }
    bool click(unsigned knob, const View& v) {
        if (target_ < 0) return false;
        if (knob == 1) {
            if (v.lesson != Lesson::idle) send(Control::cancel, 0);
            else if (map_) map_ = false;
        } else if ((knob == 2 || knob == 3) && v.settings.mode == Mode::hit) {
            if (!map_ && row_ == 2) { map_ = true; slot_ = 0; }
            else if (map_ && v.owner == target_ && v.lesson == Lesson::idle) send(Control::learn, 0);
        }
        return true;
    }
    bool keyboard(unsigned key, bool physical, const View& v) {
        if (target_ < 0 || !map_ || !physical || key > 127 ||
            v.owner != target_ || v.lesson != Lesson::key || int(v.learning_slot) != slot_) return false;
        return send(Control::bind, int(key));
    }
    static int rows(const View& v) { return v.settings.mode == Mode::hum ? (v.settings.harmony==progression?9:8) : 4; }
private:
    static int adjust(int value, int delta, int lo, int hi) {
        return delta < lo-value ? lo : delta > hi-value ? hi : value+delta;
    }
    bool send(Control c, int value) { return sender_.send(sender_.context, {c, target_, slot_, value}); }
    Sender sender_;
    int target_ = -1, row_ = 0, slot_ = 0;
    bool map_ = false;
};
}}
