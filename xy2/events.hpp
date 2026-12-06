#pragma once
#include "sequencer.hpp"

namespace mic_triggers { namespace xy2 {
// Application payload for a collection-registered transport. It contains only
// musical events. All fields are fixed-width words, with no native pointers.
struct Message { u32 word[8]; };
class EventSender {
public:
    void start(u32 epoch) { epoch_=epoch; first_=next_=1; }
    void publish(const Event& e) {
        if (!epoch_ || (e.type!=Type::note_on && e.type!=Type::note_off)) return;
        if (e.target<0 || e.target>=destinations || e.key<0 || e.key>127 || e.at>e.available ||
            e.velocity<0 || e.velocity>127 || (e.type==Type::note_on && !e.velocity)) return;
        if (next_-first_ >= capacity) {
            // Supersede unacknowledged gates with an explicit release-all.
            first_=next_;
            push({{epoch_,next_,reset_code,0,0,0,0,0}});
        }
        const u32 route=u32(e.target) | (u32(e.key)<<8) | (u32(e.velocity)<<16) |
                        (u32(e.live)<<24) | (u32(e.record)<<25);
        push({{epoch_,next_,e.type==Type::note_on?1u:2u,route,u32(e.at),u32(e.at>>32),
               u32(e.available),u32(e.available>>32)}});
    }
    const Message* pending() const { return first_!=next_ ? &events_[first_%capacity] : nullptr; }
    void acknowledge(u32 epoch,u32 sequence) {
        if (epoch==epoch_ && first_!=next_ && sequence==first_) ++first_;
    }
    static constexpr u32 reset_code=3;
private:
    void push(const Message& m) { events_[next_%capacity]=m; ++next_; }
    static constexpr unsigned capacity=32;
    Message events_[capacity]{};
    u32 epoch_=0,first_=1,next_=1;
};

enum class Receipt { ignore, retry, acknowledge };
class EventReceiver {
public:
    explicit EventReceiver(Sequencer& s) : seq_(s) {}
    void start(u32 epoch) { seq_.reset(); epoch_=epoch; next_=1; }
    // The GUI services clock samples before delivering an event. Defer a note
    // that still needs a right-hand time sample instead of losing its onset.
    Receipt receive(const Message& m, Frame clock_through) {
        const u32* w=m.word;
        if (!epoch_ || w[0]!=epoch_) return Receipt::ignore;
        const u32 distance=w[1]-next_;
        if (distance>0x7fffffffu) return Receipt::acknowledge;
        if (w[2]==EventSender::reset_code) {
            for (int i=3;i<8;++i) if (w[i]) return Receipt::ignore;
            seq_.reset(); next_=w[1]+1; return Receipt::acknowledge;
        }
        if (distance) return Receipt::retry;
        const u32 route=w[3];
        const Frame at=(Frame(w[5])<<32)|w[4], ready=(Frame(w[7])<<32)|w[6];
        const int target=int(route&255),key=int((route>>8)&255),vel=int((route>>16)&255);
        if ((w[2]!=1 && w[2]!=2) || (route>>26) || target>=destinations || key>127 ||
            vel>127 || (w[2]==1 && !vel) || at>ready) return Receipt::ignore;
        if (at>clock_through) return Receipt::retry;
        seq_.event(epoch_,{w[2]==1?Type::note_on:Type::note_off,at,ready,target,key,vel,0,
                           (route&(1u<<24))!=0,(route&(1u<<25))!=0});
        ++next_; return Receipt::acknowledge;
    }
private:
    Sequencer& seq_;
    u32 epoch_=0,next_=1;
};
}}
