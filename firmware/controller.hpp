#pragma once
#include "music_link.hpp"
#include "first_note.hpp"

namespace mic_triggers { namespace firmware {
struct Transport {
    u32 project, generation, scene, ticks;
    bool playing, armed;
    Frame wait_since_us; // stock Record + Play from stop; zero outside that gesture
};
struct Platform {
    void* context;
    bool (*preset)(void*,int&);
    bool (*pattern)(void*,int,u32,Pattern&,i32&);
    Output output;
    bool (*start_on_sound)(void*,const Pattern&,StartRate&);
};

class PulseClock {
public:
    void reset() { seen_=false; last_frame_=0; }
    void observe(u32 tick, Frame us) {
        if (!seen_ || tick!=tick_) { tick_=tick; edge_=us; seen_=true; }
    }
    bool position(const Snapshot& s,const Transport& t,Frame now,Frame arrival,Frame& frame) {
        if (!seen_ || now<arrival || now-arrival>250000) return false;
        const Pulse p=s.pulse();
        if (!t.playing) frame=s.now()+(now-arrival)*sample_rate/1000000;
        else {
            if (!p.playing || p.bpm<200 || p.bpm>3000) return false;
            const i32 elapsed_ticks=i32(t.ticks-p.number);
            if (elapsed_ticks < -16 || elapsed_ticks > 120 || now<edge_) return false;
            const Frame period=(Frame(600000000)+48*p.bpm)/(96*p.bpm);
            const Frame since=now-edge_;
            const i64 relative_us=i64(elapsed_ticks)*i64(period)+i64(since<period?since:period-1);
            const i64 pos=i64(p.frame)+relative_us*sample_rate/1000000;
            if (pos<0) return false;
            frame=Frame(pos);
        }
        const Frame capture=s.now()+(now-arrival)*sample_rate/1000000;
        if ((frame>capture?frame-capture:capture-frame)>1323) return false;
        if (frame<last_frame_) frame=last_frame_;
        last_frame_=frame; return true;
    }
private:
    u32 tick_=0; Frame edge_=0,last_frame_=0; bool seen_=false;
};

class Controller {
public:
    explicit Controller(Platform platform) : platform_(platform), endpoint_(timing()),
            recorder_({this,preview,append}), panel_({this,post}) {
        ui.panel=&panel_; ui.context=this; ui.preset=preset; ui.read=view; ui.bends=false;
        ui.click_edge=control_edge;
    }
    Gui ui{};
    int owner() const { return online_ ? state_.owner() : -1; }
    // A monitor attack runs synchronously inside recorder_.event(), before
    // service advances delivered_. Read the mode recorded with that onset.
    bool previewing_hit() const { return state_.hit_event(delivered_+1); }
    u32 epoch() const { return epoch_; }
    bool receive(const wire::Packet& packet,Frame us) {
        if (!endpoint_.receive(packet.bytes,packet.size)) return false;
        Snapshot updated;
        if (endpoint_.take(updated.data,words)==words && updated.data[5]==epoch_) {
            if (last_snapshot_!=endpoint_.sequence()) {
                state_=updated; arrival_=us; last_snapshot_=endpoint_.sequence(); online_=true;
            }
        }
        return true;
    }
    void service(const Transport& t,Frame us,wire::Send send,void* context) {
        time_=us;
        record_ready_=t.playing && t.armed;
        waiting_first_=t.wait_since_us && !t.playing;
        const bool changed=t.project!=project_ || t.generation!=generation_;
        if (!t.project) {
            if (project_) { ui.sync_track(-1); renew(true); endpoint_.deselect(); project_=0; }
            return;
        }
        const bool same_scene=!changed && t.scene==scene_;
        const bool started=same_scene && !playing_ && t.playing;
        if (!same_scene) {
            if (changed) ui.sync_track(-1);
            renew(changed);
            project_=t.project; generation_=t.generation; scene_=t.scene;
        } else if (t.playing!=playing_) {
            if (playing_ && have_pattern_) {
                if (first_take_.pending()) recorder_.reset();
                else recorder_.clock(last_pattern_,last_frame_,last_position_,false,false);
                first_take_.clear();
            }
            // Play/Stop changes the recorder's clock, not the identity of the
            // live microphone. Reopening its link used to erase the first hit.
            clock_.reset();
        }
        playing_=t.playing;
        clock_.observe(t.ticks,us);
        if (online_ && us>=arrival_ && us-arrival_>250000) {
            reset_take(); online_=false; clock_.reset();
        }
        if (in_flight_ && endpoint_.applied_command()==in_flight_) {
            in_flight_=0; if (queued_) { first_=(first_+1)%queue_size; --queued_; }
        }
        if (!in_flight_ && queued_) in_flight_=endpoint_.request_reset(commands_[first_]);
        int selected=-1;
        const bool visible=platform_.preset(platform_.context,selected);
        ui.sync_track(visible ? selected : -1);
        // The default unarmed instrument has no periodic transport traffic. A
        // pending owner change, the menu, or an armed mic renews its lease.
        if (visible || queued_ || (online_&&state_.owner()>=0) || listening_) {
            endpoint_.service(u32(us/1000),send,context);
        }
        if (!online_) return;
        listening_=state_.owner()>=0;
        if (!listening_) { if (have_pattern_) reset_take(); delivered_=state_.newest(); return; }
        Pattern pattern{}; i32 position=0; Frame frame=0;
        if (!platform_.pattern(platform_.context,state_.owner(),epoch_,pattern,position) || !pattern.accepts(position)) {
            if (t.armed && state_.newest()!=delivered_) failure_until_=us+1800000;
            reset_take(); delivered_=state_.newest(); return;
        }
        if (!clock_.position(state_,t,us,arrival_,frame)) {
            // The audio tempo is advisory, including while clocked externally.
            // Pair the fresh mic sample counter with the stock pattern position
            // even when a shared musical pulse is temporarily unavailable.
            if (us<arrival_ || us-arrival_>250000) return;
            frame=state_.now()+(us-arrival_)*sample_rate/1000000;
        }
        if (have_pattern_ && frame<last_frame_) frame=last_frame_;
        if (first_take_.active() && !first_take_.matches(pattern)) reset_take();
        if (first_take_.pending() && (!(t.wait_since_us || (t.playing && t.armed)) || first_take_.expired(frame))) {
            if (first_take_.expired(frame)) failure_until_=us+1800000;
            reset_take();
        }
        if (started && have_pattern_ && last_pattern_==pattern && !first_take_.active())
            recorder_.clock(pattern,last_frame_,position,true,t.armed);
        i32 take_position=position;
        if (first_take_.active()) {
            const bool pending=first_take_.pending();
            take_position=first_take_.position(frame,position,t.playing && t.armed);
            if (pending && !first_take_.pending())
                first_take_.publish([this](const Pattern& p,const TakeNote& n){ write(p,n); });
        }
        recorder_.clock(pattern,frame,take_position,t.playing || first_take_.active(),t.armed || first_take_.pending());
        have_pattern_=true; last_pattern_=pattern; last_frame_=frame; last_position_=take_position;
        const u32 pending=state_.newest()-delivered_;
        if (pending>retained) {
            reset_take(); delivered_=state_.newest(); return;
        }
        while (delivered_!=state_.newest()) {
            const Event e=state_.event(delivered_+1);
            if (e.at>frame) break;
            // A switch can sound just before it closes electrically. The GUI
            // can still veto that onset if the asynchronous audio guard was late.
            if (e.type!=Type::note_on || !state_.hit_event(delivered_+1) || !from_click(e)) {
                if (waiting_first_ && e.type==Type::note_on && e.record && e.target==int(pattern.track))
                    start_take(t.wait_since_us,e.at,frame,pattern,position);
                recorder_.event(epoch_,e);
                const unsigned chord=state_.intervals(delivered_+1);
                if (chord) {
                    Event tone=e;
                    tone.key=e.key+int(chord&15); recorder_.event(epoch_,tone);
                    tone.key=e.key+int(chord>>4); recorder_.event(epoch_,tone);
                }
            }
            ++delivered_;
        }
        if (recorder_.unwritten()!=failures_) { failures_=recorder_.unwritten(); failure_until_=us+1800000; }
    }
    void forget() { ui.sync_track(-1); renew(true); project_=0; listening_=false; }
private:
    void start_take(Frame armed_at,Frame onset,Frame frame,const Pattern& p,i32 position) {
        if (first_take_.active() || attempted_arm_==armed_at || time_<armed_at) return;
        // A pitch reported after arming can belong to a sound that began before it.
        if (frame-onset>(time_-armed_at)*sample_rate/1000000) return;
        StartRate rate{};
        if (!platform_.start_on_sound || !platform_.start_on_sound(platform_.context,p,rate) || !rate.valid()) {
            failure_until_=time_+1800000; return;
        }
        attempted_arm_=armed_at;
        first_take_.begin(p,onset,rate);
        recorder_.clock(p,onset,0,true,true,true);
        last_position_=first_take_.position(frame,position,false);
        recorder_.clock(p,frame,last_position_,true,true);
        waiting_first_=false;
    }
    void reset_take() { recorder_.reset(); first_take_.clear(); have_pattern_=false; }
    static void preview(void* ctx,bool on,unsigned track,unsigned key,unsigned velocity) {
        const auto& out=static_cast<Controller*>(ctx)->platform_.output;
        out.preview(out.context,on,track,key,velocity);
    }
    bool write(const Pattern& p,const TakeNote& n) {
        const auto& out=platform_.output;
        if (!out.append(out.context,p,n)) { failure_until_=time_+1800000; return false; }
        saved_until_=time_+1200000; return true;
    }
    static bool append(void* ctx,const Pattern& p,const TakeNote& n) {
        auto& self=*static_cast<Controller*>(ctx);
        if (self.first_take_.pending()) return self.first_take_.keep(n);
        return self.write(p,n);
    }
    void renew(bool new_project) {
        epoch_=next_epoch(epoch_); reset_take(); clock_.reset();
        delivered_=last_snapshot_=0; online_=false; in_flight_=0; failure_until_=0;
        saved_until_=0;
        for (auto& window:clicks_) window={};
        endpoint_.select({service_id,0,epoch_},words,bank_mode,true);
        if (new_project) { first_=0; queued_=0; listening_=false; enqueue(reset_project); }
    }
    static bool preset(void* c,int& track) {
        Controller& s=*static_cast<Controller*>(c); return s.platform_.preset(s.platform_.context,track);
    }
    static bool view(void* c,int t,View& v,int& key,int& velocity) {
        Controller& s=*static_cast<Controller*>(c);
        if (!s.online_) return false;
        const bool last=t>=0 && t==s.state_.last_track();
        key=last?s.state_.last_key():-1; velocity=last?s.state_.velocity():0;
        if (!s.state_.view(t,v)) return false;
        v.write_failed=s.time_<s.failure_until_ && v.owner==t;
        v.record_ready=s.record_ready_ && v.owner==t;
        v.waiting_first=s.waiting_first_ && !s.first_take_.active() && v.owner==t;
        v.note_saved=s.time_<s.saved_until_ && v.owner==t;
        v.playing=s.playing_;
        // Turns arriving before the audio acknowledgement build on the last
        // requested value. A rejected request disappears with its acknowledgement.
        for (unsigned i=0;i<s.queued_;++i) {
            Command cmd{}; if (!decode_command(s.commands_[(s.first_+i)%queue_size],cmd) || cmd.target!=t) continue;
            switch (cmd.control) {
            case Control::mode: v.settings.mode=cmd.value?Mode::hum:Mode::hit; break;
            case Control::hear: v.settings.hear=cmd.value?Hear::next_pass:Hear::live; break;
            case Control::transpose: v.settings.transpose=cmd.value; break;
            case Control::scale: v.settings.scale=cmd.value; break;
            case Control::harmony: v.settings.harmony=cmd.value; break;
            case Control::progression_index: v.settings.progression_index=cmd.value; break;
            case Control::root: v.settings.root=cmd.value; break;
            case Control::pitch_lock: v.settings.pitch_lock=cmd.value; break;
            case Control::rebind: v.keys[cmd.slot]=cmd.value; break;
            default: break;
            }
        }
        return true;
    }
    bool enqueue(u32 value) {
        if (!value || queued_==queue_size) return false;
        commands_[(first_+queued_)%queue_size]=value; ++queued_; return true;
    }
    struct ClickWindow { Frame start=0, end=0; int owner=-1; };
    bool from_click(const Event& e) const {
        for (const auto& w:clicks_) if (e.target==w.owner && e.at>=w.start && e.at<=w.end) return true;
        return false;
    }
    static void control_edge(void* ctx) {
        auto& self=*static_cast<Controller*>(ctx);
        const int owner=self.state_.owner();
        if (!self.online_ || owner<0 || self.time_<self.arrival_ || self.time_-self.arrival_>250000) return;
        View v;
        if (!self.state_.view(owner,v) || v.settings.mode!=Mode::hit) return;
        const Frame now=self.state_.now()+(self.time_-self.arrival_)*sample_rate/1000000;
        auto& w=self.clicks_[self.next_click_++%4];
        w.owner=owner; w.start=now>640?now-640:0; w.end=now+1588;
        const u32 command=encode_command({Control::click_guard,owner,0,0});
        // Keep space for the actual Learn/Bind command when an encoder bounces.
        if (self.queued_<queue_size-2 &&
            (!self.queued_ || self.commands_[(self.first_+self.queued_-1)%queue_size]!=command || self.queued_==1))
            self.enqueue(command);
    }
    static bool post(void* c,Command cmd) {
        auto& self=*static_cast<Controller*>(c);
        if (!self.enqueue(encode_command(cmd))) return false;
        if (cmd.control==Control::arm && ((cmd.value!=0)!=(self.state_.owner()==cmd.target))) self.renew(false);
        return true;
    }
    static constexpr unsigned queue_size=12;
    Platform platform_;
    wire::GuiEndpoint endpoint_;
    Sequencer recorder_;
    FirstNoteTake first_take_;
    Panel panel_;
    Snapshot state_{};
    PulseClock clock_;
    Pattern last_pattern_{};
    u32 commands_[queue_size]{},first_=0,queued_=0,in_flight_=0;
    u32 epoch_=0,delivered_=0,last_snapshot_=0,project_=0,generation_=0,scene_=0;
    Frame arrival_=0,last_frame_=0;
    Frame time_=0,failure_until_=0,saved_until_=0,attempted_arm_=0;
    ClickWindow clicks_[4]{};
    unsigned failures_=0,next_click_=0;
    i32 last_position_=0;
    bool online_=false,playing_=false,have_pattern_=false,listening_=false,record_ready_=false,waiting_first_=false;
};
}}
