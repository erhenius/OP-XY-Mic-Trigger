#pragma once
#include "../core/mic_triggers.hpp"

namespace mic_triggers { namespace xy2 {
// GUI role. The collection supplies synchronized capture-frame/stock-position
// pairs for the owner, even while the player is looking at another track.
struct Pattern {
    u32 project, generation, scene, track, pattern, length, scale, input_epoch;
    bool accepts(i32 position) const {
        return project && pattern && input_epoch && length && length<=0x7fffffffu &&
               track<unsigned(destinations) && position<i32(length) && position> -i32(length);
    }
    bool operator==(const Pattern& b) const {
        return project == b.project && generation == b.generation && scene == b.scene &&
               track == b.track && pattern == b.pattern && length == b.length && scale == b.scale &&
               input_epoch == b.input_epoch;
    }
};
struct TakeNote { i32 position; u32 length; u8 key, velocity; };
struct Output {
    void* context;
    void (*preview)(void*, bool on, unsigned track, unsigned key, unsigned velocity);
    bool (*append)(void*, const Pattern&, const TakeNote&); // recheck current identity at write
};

class Sequencer {
public:
    explicit Sequencer(Output output) : output_(output) {}
    void reset() {
        for (auto& v : voices_) {
            if (v.preview) output_.preview(output_.context, false, v.track, v.key, 0);
            v = {};
        }
        count_ = cursor_ = 0;
        ready_ = false;
        ticks_ = 0;
    }
    // Called at each recorder tick and on Play/Stop/Record edges. A seek or
    // externally signalled discontinuity starts a fresh clock segment.
    bool clock(const Pattern& p, Frame frame, i32 position, bool rolling, bool arm, bool discontinuity=false) {
        if (!p.accepts(position)) { reset(); return false; }
        const u32 wrapped = position < 0 ? u32(i32(p.length) + position) : u32(position);
        if (ready_ && p==pattern_ && rolling_ && !rolling && !discontinuity)
            for (auto& v : voices_) if (v.writing) finish(v,ticks_);
        if (!ready_ || !(p == pattern_) || discontinuity || frame < last_frame_ || (rolling_ && !rolling))
            reset();
        else if (!rolling_ && rolling) {
            // Starting the sequencer changes its time origin. A mic note
            // already sounding in Live still owns its matching note-off.
            count_=cursor_=0;
            ready_=false;
        }
        if (ready_ && rolling) {
            const u32 step = wrapped >= last_ ? wrapped - last_ : p.length - last_ + wrapped;
            if (frame == last_frame_ && step) {
                // Stock advanced before the next mic timestamp arrived. Keep
                // the held notes and join both positions at the next fresh frame.
                if (!arm) for (auto& v:voices_) if (v.writing && !v.clipped) clip(v,ticks_);
                return true;
            }
            if (step > p.length / 2) reset();
            else ticks_ += step;
        }
        if (!ready_) ticks_ = wrapped;
        const bool same_frame = ready_ && frame == last_frame_;
        pattern_ = p; last_ = wrapped; last_frame_ = frame; rolling_ = rolling; ready_ = true;
        const bool armed=arm && rolling;
        // Keep the latest endpoint. Coalesce close samples within one arm
        // state so a fast GUI loop cannot age out a backdated release.
        const bool dense=count_>=2 && oldest(count_-2).armed==armed && oldest(count_-1).armed==armed &&
                         frame-oldest(count_-2).frame<192;
        if (same_frame || dense) cursor_ = (cursor_ + capacity - 1) % capacity;
        else if (count_ < capacity) ++count_;
        history_[cursor_] = {frame, ticks_, armed};
        cursor_ = (cursor_ + 1) % capacity;
        if (!arm && rolling) {
            for (auto& v : voices_) if (v.writing && !v.clipped) clip(v,ticks_);
        }
        return true;
    }
    void event(u32 epoch, const Event& e) {
        if (!ready_ || epoch != pattern_.input_epoch || int(pattern_.track) != e.target || e.key < 0 || e.key > 127 ||
            e.at > e.available || (e.type != Type::note_on && e.type != Type::note_off)) return;
        Voice* v = nullptr;
        for (auto& voice : voices_) if ((voice.preview || voice.writing) && voice.key == e.key) { v = &voice; break; }
        Point when{};
        const bool mapped = point(e.at, when);
        if (e.type == Type::note_off) {
            if (!v) return;
            if (v->preview && e.live) {
                output_.preview(output_.context, false, v->track, v->key, 0);
                v->preview = false;
            }
            if (v->writing && e.record) {
                if (mapped || v->clipped) finish(*v, mapped ? when.tick : v->limit);
                else { ++unwritten_; v->writing = false; }
            }
            return;
        }
        if (e.velocity < 1 || e.velocity > 127) return;
        if (!e.live && !e.record) return;
        if (e.record && !mapped && rolling_ && count_ && oldest(count_-1).armed) ++unwritten_;
        if (v) {
            if (v->preview) output_.preview(output_.context, false, v->track, v->key, 0);
            if (v->writing && mapped) finish(*v, when.tick);
            *v = {};
        } else {
            for (auto& voice : voices_) if (!voice.preview && !voice.writing) { v = &voice; break; }
        }
        if (!v) { ++unwritten_; return; }
        v->key = u8(e.key); v->track = u8(e.target); v->velocity = u8(e.velocity);
        if (e.live) {
            output_.preview(output_.context, true, v->track, v->key, v->velocity);
            v->preview = true;
        }
        if (e.record && mapped && when.armed) {
            v->start = when.tick; v->clipped = false;
            v->writing = true;
            // Record may have been released while the audio role was finding pitch.
            for (unsigned i=0; i<count_; ++i) {
                const Point& p = oldest(i);
                if (p.frame > e.at && !p.armed) { clip(*v, p.tick); break; }
            }
        }
    }
    unsigned unwritten() const { return unwritten_; }
    unsigned written() const { return written_; }
private:
    struct Point { Frame frame, tick; bool armed; };
    struct Voice { Frame start, limit; u8 key, velocity, track; bool writing, preview, clipped; };
    static constexpr unsigned capacity = 64;
    const Point& oldest(unsigned i) const {
        return history_[(cursor_ + capacity - count_ + i) % capacity];
    }
    bool point(Frame frame, Point& out) const {
        if (!count_ || frame < oldest(0).frame || frame > last_frame_) return false;
        for (unsigned i=count_; i>0; --i) {
            const Point& a = oldest(i-1);
            if (a.frame > frame) continue;
            out = a;
            if (a.frame != frame && i < count_) {
                const Point& b = oldest(i);
                const Frame span = b.frame-a.frame;
                if (span > sample_rate) return false;
                out.tick += ((b.tick-a.tick)*(frame-a.frame)+span/2)/span;
            }
            return true;
        }
        return false;
    }
    static void clip(Voice& v, Frame tick) { v.clipped = true; v.limit = tick; }
    void finish(Voice& v, Frame end) {
        v.writing = false;
        if (v.clipped && end > v.limit) end = v.limit;
        if (end < v.start) { ++unwritten_; return; }
        const Frame duration = end - v.start;
        const u32 length = duration ? (duration > pattern_.length ? pattern_.length : u32(duration)) : 1;
        i32 pos = i32(v.start % pattern_.length);
        if (pos > i32(pattern_.length) - 240 && pattern_.length >= 480) pos -= i32(pattern_.length);
        if (output_.append(output_.context, pattern_, {pos, length, v.key, v.velocity})) ++written_;
        else ++unwritten_;
    }
    Output output_;
    Pattern pattern_{};
    Point history_[capacity]{};
    Voice voices_[slots + 1]{};
    Frame last_frame_ = 0, ticks_ = 0;
    u32 last_ = 0;
    unsigned cursor_ = 0, count_ = 0, unwritten_ = 0, written_ = 0;
    bool ready_ = false, rolling_ = false;
};
}}
