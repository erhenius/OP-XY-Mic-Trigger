#pragma once
#include "../xy2/collection.hpp"
#include "../xy2/sequencer.hpp"
#include "sdk/telemetry/protocol.hpp"

namespace mic_triggers { namespace firmware {
namespace wire = opxy_transport::telemetry;
using namespace xy2;
// This collection owns one audio telemetry bank independently of the visible
// synth. No other key or packet reaches this service. One snapshot is one packet.
constexpr unsigned service_id=0x4d54, voice_tracks=8, retained=8, chord_words=(retained+3)/4, words=32+2*retained+chord_words;
constexpr wire::Mode bank_mode=wire::Mode::Packed16AndSnapshot;
static_assert(words<=wire::fragment_words,"single stock telemetry packet");
inline wire::Timing timing() {
    wire::Timing t; t.frame=4; t.heartbeat=45; t.retry=20; t.lease=400; return t;
}
inline bool ours(const wire::Header& h) {
    return h.key.engine==service_id && h.key.track==0 && h.mode==bank_mode && h.total==words;
}
inline u32 encode_command(Command c) {
    if (c.target<0 || c.target>=int(voice_tracks) || c.slot<0 || c.slot>=int(slots) ||
        c.value < -48 || c.value>127 || unsigned(c.control)>unsigned(Control::progression_index)) return 0;
    return (unsigned(c.control)+1u)<<16 | unsigned(c.target)<<12 |
           unsigned(c.slot)<<8 | unsigned(c.value+48);
}
inline bool decode_command(u32 word,Command& c) {
    const unsigned verb=word>>16, dest=(word>>12)&15, slot=(word>>8)&15;
    if (!verb || verb>unsigned(Control::progression_index)+1 || dest>=voice_tracks || slot>=slots || (word&255)>175) return false;
    c={Control(verb-1),int(dest),int(slot),int(word&255)-48};
    // This hardware cut publishes discrete notes. All command fields are checked
    // again by the recognition engine, including whether the lesson is active.
    return c.control!=Control::pitch || c.value==0;
}
constexpr u32 reset_project=0x4d540001u;
inline u32 next_epoch(u32 e) { return e==0xffffffffu?1:e+1; }
struct Pulse { u32 number=0, bpm=0; Frame frame=0; bool playing=false; };

struct Snapshot {
    u32 data[words]{};
    u32 newest() const { return data[7]; }
    Frame now() const { return (Frame(data[3])<<32)|data[2]; }
    Pulse pulse() const {
        Pulse p; p.number=data[4]; p.bpm=(data[6]>>16)&0x7fff; p.playing=(data[6]>>31)!=0;
        const u32 age=data[6]&65535; p.frame=now()>=age ? now()-age : 0; return p;
    }
    int last_key() const { return int((data[1]>>10)&255)-1; }
    int velocity() const { return int((data[1]>>18)&127); }
    int last_track() const { return int((data[1]>>25)&15)-1; }
    int owner() const { return int(data[1]&15)-1; }
    bool view(int t, View& v) const {
        if (t<0) t=owner()<0?0:owner();
        if (t>=int(voice_tracks)) return false;
        v=View{}; v.owner=owner(); const unsigned i=8+3*unsigned(t); const u32 s=data[i];
        v.settings.mode=s&1?Mode::hum:Mode::hit; v.settings.hear=s&2?Hear::next_pass:Hear::live;
        v.settings.transpose=int((s>>2)&127)-48;
        v.settings.pitch_lock=int((s>>9)&31);
        v.settings.scale=int((s>>14)&31);
        v.settings.root=int((s>>19)&15);
        v.settings.harmony=(s>>23)&3; v.settings.progression_index=(s>>25)&7;
        if (v.settings.harmony>progression || v.settings.progression_index>=progression_count) return false;
        if (v.settings.scale>=scale_count || v.settings.root>=12) return false;
        v.indicator=v.owner<0?Indicator::off:(data[1]&(1u<<9)?Indicator::recognized:Indicator::listening);
        v.input_seen=(data[1]&(1u<<30))!=0;
        if (v.owner==t) { v.lesson=Lesson((data[1]>>4)&3); v.learning_slot=(data[1]>>6)&7; }
        for (unsigned j=0;j<slots;++j) {
            const u32 key=(data[i+1+j/4]>>(8*(j%4)))&255;
            v.learned[j]=key!=0; v.keys[j]=key?int(key-1):0;
        }
        return true;
    }
    Event event(u32 serial) const {
        const u32* e=data+32+(serial%retained)*2;
        const u32 info=e[1];
        const Frame current=now(), at=current-u32(u32(current)-e[0]);
        const unsigned blocks=info>>21;
        const Frame available=blocks==2047 ? current : (at/block_frames+blocks)*block_frames;
        return {info&(1u<<19)?Type::note_off:Type::note_on,at,available,int(info&7),
                int((info>>3)&127),int((info>>10)&127),0,bool(info&(1u<<17)),bool(info&(1u<<18))};
    }
    unsigned intervals(u32 serial) const {
        const unsigned slot=serial%retained;
        return (data[32+2*retained+slot/4]>>(8*(slot%4)))&255;
    }
    bool hit_event(u32 serial) const { return (data[33+(serial%retained)*2]&(1u<<20))!=0; }
};

class AudioMusic {
public:
    AudioMusic() : engine(emit,this), controls(engine), capture(engine), bank(bank_mode,true) {
        engine.set_recording(true); // the GUI applies the actual Record gate at the original onset
    }
    Engine engine;
    Controls controls;
    Capture capture;
    wire::Producer<words> bank;
    void selection(u32 epoch) {
        if (epoch_==epoch) return;
        epoch_=epoch; engine.input_lost(); harmony_=Harmony{}; recent_=0; last_key_=-1; velocity_=0; last_track_=-1;
    }
    void tick(u32 tick96,u32 bpm,bool playing) {
        if (playing && (!pulse_.playing || pulse_.number!=tick96)) pulse_.frame=engine.now();
        pulse_.playing=playing; pulse_.number=tick96; pulse_.bpm=bpm;
    }
    void service(u32 ms) {
        capture.service(ms);
        const u32 pending=bank.bank.pending_command();
        if (pending) {
            const u32 value=bank.bank.pending_target(); Command c{};
            if (value==reset_project) { engine.clear_project(); harmony_=Harmony{}; recent_=0; last_key_=last_track_=-1; velocity_=0; }
            else if (decode_command(value,c)) {
                const int owner=engine.owner();
                if (controls.apply(c) && (engine.owner()!=owner || (c.target==owner &&
                    (c.control==Control::mode || c.control==Control::harmony || c.control==Control::root ||
                     c.control==Control::progression_index || c.control==Control::transpose)))) harmony_=Harmony{};
            }
            bank.bank.command_applied(pending);
        }
        const int owner=engine.owner();
        const View active=controls.view(owner<0?0:owner);
        const Frame f=engine.now();
        const Frame age=pulse_.playing && pulse_.frame<=f ? f-pulse_.frame : 0;
        u32 status=u32(owner+1)|(u32(active.lesson)<<4)|(active.learning_slot<<6);
        if (engine.indicator()==Indicator::recognized) status|=1u<<9;
        if (capture.receiving()) status|=1u<<30;
        status|=u32(last_key_+1)<<10 | u32(velocity_)<<18 | u32(last_track_+1)<<25;
        auto& b=bank.bank; b.begin_update();
        b.publish(1,status); b.publish(2,u32(f)); b.publish(3,u32(f>>32));
        b.publish(4,pulse_.number); b.publish(5,epoch_);
        b.publish(6,(pulse_.playing?1u<<31:0)|(pulse_.bpm<<16)|u32(age>65535?65535:age)); b.publish(7,recent_);
        for (unsigned t=0;t<voice_tracks;++t) {
            const Destination& d=*engine.destination(int(t));
            const unsigned i=8+3*t;
            b.publish(i,u32(d.settings.mode==Mode::hum)|(u32(d.settings.hear==Hear::next_pass)<<1)|
                        (u32(d.settings.transpose+48)<<2)|(u32(d.settings.pitch_lock)<<9)|
                        (u32(d.settings.scale)<<14)|(u32(d.settings.root)<<19)|
                        (u32(d.settings.harmony)<<23)|(u32(d.settings.progression_index)<<25));
            for (unsigned group=0;group<2;++group) {
                u32 keys=0;
                for (unsigned j=0;j<4;++j) {
                    const Binding& bind=d.bindings[4*group+j];
                    if (bind.set) keys|=u32(bind.key+1)<<(8*j);
                }
                b.publish(i+1+group,keys);
            }
        }
        for (unsigned i=0;i<retained*2;++i) b.publish(32+i,ring_[i]);
        for (unsigned i=0;i<chord_words;++i) b.publish(32+2*retained+i,chord_ring_[i]);
        b.end_update();
    }
private:
    static void emit(void* c,const Event& e) { static_cast<AudioMusic*>(c)->event(e); }
    void event(const Event& e) {
        if (e.type!=Type::note_on && e.type!=Type::note_off) return;
        if (e.type==Type::note_on) { last_key_=e.key; last_track_=e.target; velocity_=e.velocity; }
        const Settings& settings=engine.destination(e.target)->settings;
        int key=e.key;
        unsigned intervals=0;
        if (settings.mode==Mode::hum && settings.harmony!=single_note) {
            if (e.type==Type::note_on)
                held_=harmony_.attack(key,settings.harmony,settings.root,settings.scale,settings.progression_index);
            key=held_.low;
            intervals=unsigned(held_.middle-key) | (unsigned(held_.high-key)<<4);
        }
        const unsigned slot=(++recent_)%retained, shift=8*(slot%4);
        chord_ring_[slot/4]=(chord_ring_[slot/4]&~(255u<<shift))|(intervals<<shift);
        u32* out=ring_+slot*2;
        // Every decision is made on a 64-frame boundary. Share the capture's
        // high word and pack the block delay so a busy GUI can catch up on rolls.
        const Frame blocks=e.available/block_frames-e.at/block_frames;
        out[0]=u32(e.at);
        out[1]=u32(e.target)|u32(key)<<3|u32(e.velocity)<<10|u32(e.live)<<17|
               u32(e.record)<<18|u32(e.type==Type::note_off)<<19|u32(blocks<2047?blocks:2047)<<21;
        if (engine.destination(e.target)->settings.mode==Mode::hit) out[1]|=1u<<20;
    }
    Harmony harmony_{};
    Triad held_{};
    u32 chord_ring_[chord_words]{};
    Pulse pulse_{};
    int last_key_=-1,last_track_=-1,velocity_=0;
    u32 recent_=0,epoch_=0,ring_[retained*2]{};
};
}}
