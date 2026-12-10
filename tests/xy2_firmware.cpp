#include "../firmware/controller.hpp"
#include "hum_syllable.hpp"
#include <cmath>
#include <cstdio>
#include <deque>
#include <stdexcept>
#include <vector>

namespace {
using namespace mic_triggers;
using namespace mic_triggers::firmware;
void check(bool yes,const char* why) { if (!yes) throw std::runtime_error(why); }
struct Touched { bool on; unsigned track,key; bool hit; };
struct Rig {
    AudioMusic audio;
    wire::AudioEndpoint endpoint;
    Controller gui;
    std::deque<wire::Packet> to_gui,to_audio;
    std::vector<TakeNote> pattern;
    std::vector<Touched> live;
    Frame at=0, target_on=0, target_off=0;
    Frame wait_since=0,roll_at=0,start_delay=0;
    unsigned starts=0;
    bool start_pending=false, refuse_start=false, room_tone=false;
    int displayed=3, native=0;
    unsigned tap_hz=240, decay=100;
    bool menu=true, play=false, arm=false, tap=false, hum=false, lose_ack=false, writable=true, audio_clock=true;
    unsigned project=7,scene=0,stamp=0,gui_period=3,last_audio_service=0;
    unsigned syllable_spacing=0;
    Rig() : endpoint({nullptr,wire::serialized_enter,wire::serialized_leave},resolve,this,timing()),
            gui({this,visible,stock_pattern,{this,preview,append},start}) {
        gui.ui.native={this,[](void* c){ return static_cast<Rig*>(c)->native; },
                            [](void* c,int delta){ static_cast<Rig*>(c)->native+=delta; }};
    }
    static bool start(void* ctx,const Pattern& p,StartRate& rate) {
        Rig& r=*static_cast<Rig*>(ctx);
        ++r.starts;
        if (r.refuse_start || !r.wait_since || r.play || p.project!=r.project ||
            int(p.track)!=r.audio.engine.owner()) return false;
        r.roll_at=r.at+r.start_delay; r.start_pending=true;
        rate={1200,1,1};
        return true;
    }
    static wire::Bank* resolve(void* ctx,wire::u16 eng,wire::u8 track) {
        return eng==service_id && track==0 ? &static_cast<Rig*>(ctx)->audio.bank.bank : nullptr;
    }
    static bool visible(void* ctx,int& track) {
        Rig& r=*static_cast<Rig*>(ctx); track=r.displayed; return r.menu;
    }
    static bool stock_pattern(void* ctx,int owner,u32 epoch,Pattern& p,i32& position) {
        Rig& r=*static_cast<Rig*>(ctx);
        p={r.project,4,r.scene,u32(owner),100+u32(owner),7680,0,epoch};
        const Frame elapsed=r.play && r.at>=r.roll_at ? r.at-r.roll_at : 0;
        position=i32((elapsed*3840/44100)%p.length); return true;
    }
    static bool append(void* ctx,const Pattern& p,const TakeNote& n) {
        Rig& r=*static_cast<Rig*>(ctx);
        if (!r.writable || p.project!=r.project || p.scene!=r.scene || p.track>=8) return false;
        r.pattern.push_back(n); return true;
    }
    static void preview(void* ctx,bool on,unsigned track,unsigned key,unsigned) {
        auto& r=*static_cast<Rig*>(ctx);
        r.live.push_back({on,track,key,on && r.gui.previewing_hit()});
    }
    static bool send_audio(void* ctx,const wire::Packet& p) {
        auto& r=*static_cast<Rig*>(ctx); wire::Header h{};
        if (!wire::decode(p.bytes,p.size,h) || !ours(h)) return false;
        if (r.lose_ack && h.kind==wire::Kind::Ack) { r.lose_ack=false; return true; }
        r.to_audio.push_back(p); return true;
    }
    static bool send_gui(void* ctx,const wire::Packet& p) {
        static_cast<Rig*>(ctx)->to_gui.push_back(p); return true;
    }
    void step() {
        if (start_pending && at>=roll_at) {
            start_pending=false; wait_since=0; play=arm=true;
        }
        const u32 ticks=u32(at*192/44100);
        const Frame us=at*1000000/44100;
        const u32 ms=u32(us/1000);
        for (auto& p:to_audio) {
            wire::Header h{}; check(wire::decode(p.bytes,p.size,h),"request decode");
            if (endpoint.receive(p.bytes,p.size,ms)) audio.selection(h.key.generation);
        }
        to_audio.clear();
        if (audio.engine.owner()>=0 && audio_clock) audio.tick(ticks,1200,play);
        i32 pcm[128]{};
        for (unsigned j=0;j<64;++j) {
            const Frame f=at+j;
            if (room_tone) pcm[2*j]=pcm[2*j+1]=i32(std::sin(f*6.28318530718*137/44100)*40000000);
            if (f<target_on || f>=target_off) continue;
            const double n=double(f-target_on);
            if (hum) {
                const double voice=syllable_spacing ? hum_fixture::syllable(unsigned(n),syllable_spacing,196.,false)
                                                     : std::sin(n*6.28318530718*220/44100);
                pcm[2*j]=pcm[2*j+1]=i32(voice*800000000);
            }
            if (tap) {
                pcm[2*j]+=i32(std::cos(n*6.28318530718*tap_hz/44100)*std::exp(-n/decay)*850000000);
                pcm[2*j+1]=pcm[2*j];
            }
        }
        audio.capture.observe(14,true,pcm,++stamp,0);
        if (ms-last_audio_service>=4 || audio.bank.bank.pending_command()) {
            audio.service(ms); last_audio_service=ms;
        }
        endpoint.service(ms,send_gui,this);
        if ((at/64)%gui_period==0) {
            for (auto& p:to_gui) gui.receive(p,us);
            to_gui.clear(); gui.service({project,4,scene,ticks,play,arm,wait_since},us,send_audio,this);
        }
        at+=64;
    }
    void advance(int blocks) { while (blocks-->0) step(); }
    void button(unsigned index) {
        check(gui.ui.key(index,true,false),"button down"); check(gui.ui.key(index,false,false),"button up");
        advance(3*gui_period+6);
    }
    void turn(unsigned index,int amount) { check(gui.ui.turn(index,amount,false),"knob"); advance(3*gui_period+6); }
    void select_mic() {
        check(gui.ui.turn(0,4,false) && gui.ui.panel->target()==displayed,"open Mic with K1");
    }
    void sound(Frame start,Frame duration) { target_on=start; target_off=start+duration; }
};
void run(unsigned gui_period,bool pulse=true) {
    Rig r; r.gui_period=gui_period; r.audio_clock=pulse; r.advance(70); r.select_mic(); r.turn(2,1);
    check(r.audio.engine.owner()==3,"target owner command did not traverse the SDK link");
    r.turn(1,2); r.button(12); r.button(12); r.advance(90); r.tap=true; r.sound(r.at+64,700); r.advance(52);
    check(r.gui.ui.bind_key(3,36,true),"physical keyboard assignment"); r.advance(40);
    check(r.audio.engine.destination(3)->bindings[0].set,"learned binding missing on the audio processor");
    r.play=r.arm=true; r.menu=false; r.advance(80);
    // The sound from the switch starts a few blocks before its down or up event.
    for (bool press:{true,false}) {
        r.sound(r.at,700); r.advance(3);
        check(!r.gui.ui.key(12,press,false),"stock K3 click outside the menu must pass");
        r.advance(85);
    }
    check(r.pattern.empty() && r.live.empty(),"a K3 press or release played or recorded a drum");
    r.sound(r.at+256,700); r.lose_ack=true; r.advance(105);
    check(!r.lose_ack && r.pattern.size()==1 && r.pattern.back().key==36 && r.live.size()==2,"live Hit or double delivery");
    View saved; int saved_key=-1,saved_velocity=0;
    check(r.gui.ui.read(r.gui.ui.context,r.displayed,saved,saved_key,saved_velocity) && saved.note_saved && saved.record_ready,
          "successful pattern write did not reach the status line");
    r.menu=true; r.advance(20); r.select_mic(); r.turn(1,1); r.turn(2,1);
    r.turn(1,3); r.turn(2,1);
    check(r.audio.engine.destination(3)->settings.hear==Hear::next_pass &&
          r.audio.engine.destination(3)->settings.mode==Mode::hum,"Hum / Next Pass commands");
    r.menu=false; r.tap=false; r.hum=true; r.advance(60);
    const Frame wrap=(r.at/88200+1)*88200;
    r.sound(wrap-576,5000);
    while (r.at<wrap+8500) r.step();
    check(r.pattern.size()==2 && r.pattern.back().key==57 && r.live.size()==2,"silent Hum did not commit exactly once");
    const auto& n=r.pattern.back(); check(n.position<0 && n.position>=-82,"late pitch moved onset into the next loop");
    check(n.length>=400 && n.length<=470,"Hum gate drift");
    std::printf("PASS firmware roles (GUI %.1f ms), learned live Hit and silent Hum, stock pickup %d ticks, gate %u\n",
                gui_period*64000./44100,n.position,n.length);
    r.arm=false; r.advance(2*gui_period); r.sound(r.at+64,4800); r.advance(120);
    check(r.pattern.size()==2&&r.live.size()==2,"disarmed recorder wrote or sounded in Next Pass");
    r.arm=true; r.writable=false; r.advance(15); r.sound(r.at+64,4800); r.advance(120+2*gui_period);
    int key=-1,velocity=0; View status;
    check(r.gui.ui.read(r.gui.ui.context,r.displayed,status,key,velocity) && status.input_seen && status.write_failed,
          "refused write or missing mic input was not reported");
    check(r.pattern.size()==2 && r.live.size()==2,"refused write affected existing music");
    ++r.project; r.advance(100); check(r.audio.engine.owner()<0,"new project retained armed microphone");
    check(!r.audio.engine.destination(3)->bindings[0].set,"previous project's learned sound leaked");
}
void first_hit_at_play() {
    Rig r; r.gui_period=7; r.advance(70); r.select_mic(); r.turn(2,1); r.turn(1,2);
    r.button(12); r.button(12); r.advance(85);
    r.tap=true; r.sound(r.at+64,700); r.advance(52);
    check(r.gui.ui.bind_key(3,36,true),"first-hit fixture assignment");
    r.advance(80); r.menu=false; r.advance(20);
    r.play=r.arm=true;
    r.sound(r.at+64,700); r.advance(120);
    check(r.pattern.size()==1 && r.pattern[0].key==36 && r.live.size()==2,
          "transport start erased the first recognized hit");
    r.play=r.arm=false; r.advance(60);
    r.sound(r.at+64,700); r.advance(100);
    check(r.pattern.size()==1 && r.live.size()==4,"a stopped preview leaked into the previous take");
}
void stopped_live_hum() {
    Rig r; r.advance(70); r.select_mic(); r.turn(2,1); r.turn(1,1); r.turn(2,1);
    r.menu=false; r.hum=true; r.advance(40);
    const Frame begin=r.at+512;
    r.sound(begin,3*sample_rate);
    while (r.at<begin+3*sample_rate) r.step();
    check(!r.play && r.live.size()==1 && r.live[0].on && !r.live[0].hit && r.live[0].key==57 && r.pattern.empty(),
          "stopped live Hum released or retriggered during the sustained note");
    r.advance(100);
    check(r.live.size()==2 && !r.live[1].on && r.pattern.empty(),"stopped live Hum failed to release once");
}
void two_hit_slots() {
    Rig r; r.advance(70); r.select_mic(); r.turn(2,1); r.turn(1,2); r.button(12);
    r.tap=true;
    const unsigned keys[]={53,61}, tones[]={210,3900}, decays[]={210,410};
    auto play_hit=[&](unsigned slot) {
        r.tap_hz=tones[slot]; r.decay=decays[slot];
        r.sound(r.at+64,2200); r.advance(100);
    };
    for (unsigned slot=0;slot<2;++slot) {
        if (slot) r.turn(1,1);
        r.button(12); r.advance(85); play_hit(slot);
        check(r.gui.ui.bind_key(3,keys[slot],true),"bind physical key on selected Sound Map row");
        r.advance(60);
    }
    View v; int last=-1,velocity=0;
    check(r.gui.ui.read(r.gui.ui.context,3,v,last,velocity) && v.learned[0] && v.keys[0]==53 &&
          v.learned[1] && v.keys[1]==61,"F3 and Db4 assignments appear on their respective rows");
    r.menu=false; r.play=r.arm=true; r.advance(70);
    const unsigned order[]={1,0,1};
    for (unsigned slot:order) play_hit(slot);
    check(r.pattern.size()==3 && r.live.size()==6,"two trained sounds produce three paired gates");
    for (unsigned i=0;i<3;++i) {
        const unsigned key=keys[order[i]];
        check(r.live[2*i].on && r.live[2*i].hit && r.live[2*i].key==key && !r.live[2*i+1].on &&
              r.live[2*i+1].key==key && r.pattern[i].key==key,"each sound previews and records its assigned note");
    }
    puts("PASS two Hit slots, Db4 / F3 / Db4 through live output and pattern recording");
}
void record_linked_syllables(bool next_pass) {
    Rig r;
    r.gui_period=7; r.advance(70); r.select_mic(); r.turn(2,1); r.turn(1,1); r.turn(2,1);
    if (next_pass) { r.turn(1,3); r.turn(2,1); }
    r.menu=false; r.hum=true; r.advance(40);
    r.wait_since=r.at*1000000/44100;
    r.advance(40);
    r.syllable_spacing=5120;
    r.sound(r.at+512,4*r.syllable_spacing);
    while (r.at<r.target_off+6000) r.step();
    check(r.starts==1 && r.pattern.size()==4 && r.pattern[0].position==0,
          "four bo syllables must start transport once and write four notes");
    check(r.live.size()==(next_pass?0u:8u),"syllables previewed with the wrong monitor setting");
    for (unsigned i=0;i<4;++i) {
        const auto& note=r.pattern[i];
        check(note.key==55 && note.length>0,"invalid same-pitch gate in the pattern");
        if (i) check(r.pattern[i-1].position+i32(r.pattern[i-1].length)<note.position,
                     "closures did not separate the recorded gates");
        if (!next_pass) check(r.live[2*i].on && !r.live[2*i+1].on &&
                              r.live[2*i].key==55 && r.live[2*i+1].key==55,"unpaired live syllable");
    }
}
void record_harmony(int mode,bool silent) {
    Rig r;
    r.gui_period=7; r.advance(70); r.select_mic(); r.turn(2,1); r.turn(1,1); r.turn(2,1);
    r.turn(1,3);
    if (silent) r.turn(2,1);
    r.turn(1,3); r.turn(2,mode);
    if (mode==progression) { r.turn(1,1); r.turn(2,1); } // ii-V-I
    View v; int key,vel;
    check(r.gui.ui.read(r.gui.ui.context,r.displayed,v,key,vel) && v.settings.harmony==mode &&
          v.settings.progression_index==(mode==progression?1:0),"harmony controls");
    u8 bytes[256];
    const unsigned size=r.audio.engine.save_settings(bytes,sizeof bytes);
    Engine copy(nullptr,nullptr);
    check(copy.load_settings(bytes,size) && copy.destination(3)->settings.harmony==mode &&
          copy.destination(3)->settings.progression_index==v.settings.progression_index,"harmony settings round trip");
    r.menu=false; r.hum=true; r.advance(40); r.wait_since=r.at*1000000/44100; r.advance(40);
    r.syllable_spacing=5120;
    r.sound(r.at+512,4*r.syllable_spacing);
    while (r.at<r.target_off+6000) r.step();
    check(r.starts==1 && r.pattern.size()==12 && r.pattern[0].position==0,"four syllables start one chord take");
    check(r.live.size()==(silent?0u:24u),"chord monitor on/off pairs");
    const int expected[4][3]={{2,5,9},{7,11,2},{0,4,7},{2,5,9}};
    for (unsigned i=0;i<4;++i) {
        unsigned mask=0;
        for (unsigned j=0;j<3;++j) {
            const auto& n=r.pattern[3*i+j];
            mask|=1u<<(n.key%12);
            check(n.length && n.position==r.pattern[3*i].position && n.length==r.pattern[3*i].length,"triad gate");
            if (!silent) check(r.live[6*i+j].on && !r.live[6*i+j+3].on &&
                r.live[6*i+j].key==n.key && r.live[6*i+j+3].key==n.key,"unpaired chord tone");
        }
        unsigned wanted=0;
        for (int pc:expected[i]) wanted|=1u<<pc;
        check(mask==(mode==progression?wanted:((1u<<7)|(1u<<11)|(1u<<2))),"wrong chord or progression wrap");
    }
}
void quick_live_hits() {
    Rig r; r.gui_period=7; r.advance(70); r.select_mic(); r.turn(2,1);
    r.turn(1,2); r.button(12); r.button(12); r.advance(85);
    r.tap=true; r.sound(r.at+64,700); r.advance(52);
    check(r.gui.ui.bind_key(3,36,true),"fast tap binding");
    r.advance(50); r.room_tone=true; r.menu=false; r.play=r.arm=true; r.advance(80);
    const Frame first=r.at+384;
    for (unsigned i=0;i<12;++i) {
        const Frame hit=first+1764*i;
        r.sound(hit,700);
        while (r.at<hit+1664) r.step();
    }
    r.advance(100);
    check(r.pattern.size()==12 && r.live.size()==24,"fast tap roll lost a monitor or pattern gate");
    for (unsigned i=0;i<12;++i) {
        check(r.live[2*i].on && !r.live[2*i+1].on && r.pattern[i].key==36 && r.pattern[i].length>0,
              "rapid taps on one key need paired releases");
    }
}
void start_on_first_sound(bool hit,bool silent) {
    Rig r;
    r.gui_period=7; r.advance(70); r.select_mic(); r.turn(2,1);
    if (hit) {
        r.turn(1,2); r.button(12); r.button(12); r.advance(85);
        r.tap=true; r.sound(r.at+64,700); r.advance(52);
        check(r.gui.ui.bind_key(3,36,true),"standby test binding");
        r.advance(40); r.button(11);
        r.turn(1,1);
    } else {
        r.turn(1,1); r.turn(2,1);
        r.turn(1,1); r.turn(2,5);
        View v{}; int key=0,vel=0;
        check(r.gui.ui.read(r.gui.ui.context,r.displayed,v,key,vel) && v.settings.pitch_lock==17 &&
              r.audio.engine.destination(3)->settings.pitch_lock==17,"pitch lock knob and readback");
        r.turn(1,2); r.hum=true;
    }
    if (silent) r.turn(2,1);
    r.menu=false; r.advance(40);
    r.wait_since=r.at*1000000/44100;
    r.start_delay=128; // ordinary Play is processed on the next stock tick
    if (hit) {
        for (bool down:{true,false}) {
            r.sound(r.at,700); r.advance(3);
            check(!r.gui.ui.key(51,down,false),"Play was claimed by Mic Triggers");
            r.advance(85);
        }
    }
    r.advance(40);
    check(!r.starts && r.pattern.empty(),"arming or silence started the take");
    const Frame begin=r.at+512;
    r.sound(begin,hit?700:46080);
    while (r.at<begin+2304) r.step();
    check(r.starts==1 && r.play,"transport did not start within 53 ms of the sound");
    if (!hit) check(r.pattern.empty(),"unfinished note published before release");
    if (!hit && !silent) check(r.live.size()==1 && r.live[0].on,"live note did not sustain across transport start");
    while (r.at<begin+52000) r.step();
    check(r.play && r.pattern.size()==1 && r.pattern[0].position==0 &&
          r.pattern[0].key==(hit?36:57),"first sound did not land once on step one");
    const unsigned expected=(hit?2205u:46080u)*3840u/44100u;
    const unsigned length=r.pattern[0].length;
    check(length+30>=expected && length<=expected+30,"first note lost its captured gate");
    check(r.live.size()==(silent?0u:2u),"wrong number of previews for first sound");
    r.sound(r.at+128,hit?700:5000); r.advance(160);
    check(r.starts==1 && r.pattern.size()==2 && r.pattern[1].position>0,"later note restarted the take");
    std::printf("PASS first %s, %s: position zero, gate %u ticks, one transport start\n",
                hit?"hit":"hum",silent?"next pass":"live",length);
}
void cancel_wait() {
    Rig r; r.advance(70); r.select_mic(); r.turn(2,1);
    r.turn(1,1); r.turn(2,1); r.menu=false; r.hum=true;
    r.sound(r.at,5000); r.advance(4); // voice has started, classification is still pending
    r.wait_since=r.at*1000000/44100; r.advance(130);
    check(!r.starts && r.pattern.empty(),"a pre-arm attack woke the recorder");
    r.start_delay=44100; r.sound(r.at+64,4000); r.advance(110);
    check(r.starts==1 && r.pattern.empty(),"queued take leaked before rolling");
    r.start_pending=false; r.wait_since=0; r.advance(30);
    r.play=r.arm=true; r.advance(100);
    check(r.pattern.empty(),"Stop while waiting published a cancelled take");
    r.play=r.arm=false; r.advance(30);
    r.wait_since=r.at*1000000/44100; r.refuse_start=true;
    r.sound(r.at+512,4000); r.advance(110);
    check(r.starts==2 && !r.play && r.pattern.empty(),"refused start wrote a note");
    r.refuse_start=false; r.start_delay=128; r.sound(r.at+512,4000); r.advance(150);
    check(r.starts==3 && r.play && r.pattern.size()==1 && r.pattern[0].position==0,
          "a transient refusal disabled subsequent sounds under the same arm");
    r.play=r.arm=false; r.pattern.clear(); r.advance(40);
    r.refuse_start=false; r.wait_since=r.at*1000000/44100;
    r.start_delay=44100; r.sound(r.at+128,2000); r.advance(100);
    check(r.starts==4 && r.start_pending,"stalled-transport fixture did not request a start");
    r.advance(680);
    check(r.pattern.empty(),"a stalled transport published a hidden take after one second");
}
void stock_standby() {
    RecordStandby arm;
    Pattern first={1,1,0,3,200,7680,0,7}, other=first;
    ++other.pattern;
    check(!arm.observe(false,&first,100),"stopped and disarmed acquired a mic take");
    check(arm.observe(true,&first,200)==200 && arm.matches(first),"missed native record arm");
    check(arm.observe(true,&first,300)==200,"native arm time moved with GUI refresh");
    arm.yield_to_stock();
    check(!arm.observe(true,&first,301),"mic stole a pending keyboard start or count-in");
    arm.observe(false,&first,400);
    check(arm.observe(true,&first,500)==500,"fresh standby kept an old cancellation");
    check(!arm.observe(true,&other,510) && !arm.matches(first),"arm followed a pattern change");
    arm.observe(false,nullptr,600);
    check(!arm.observe(true,nullptr,700) && arm.observe(true,&other,800)==800,"activating a mic in standby");
    check(!arm.observe(false,&other,900) && !arm.matches(other),"release/Stop retained a take");
}
void hum_scale_controls() {
    Rig r; r.advance(70); r.select_mic();
    r.turn(1,1); r.turn(2,1); // Hum
    r.turn(1,4); r.turn(2,17);
    r.turn(1,1); r.turn(2,11);
    View v{}; int key=0,vel=0;
    check(r.gui.ui.read(r.gui.ui.context,r.displayed,v,key,vel) &&
          v.settings.scale==17 && v.settings.root==11,"Hum scale/root display");
    const auto& s=r.audio.engine.destination(r.displayed)->settings;
    check(s.scale==17 && s.root==11,"Hum scale/root command routing");
}
void track_clock_after_start() {
    FirstNoteTake take;
    Pattern pattern={1,1,0,3,200,7680,1,7};
    take.begin(pattern,10000,{900,2,1}); // double-speed track at 90 BPM
    check(take.position(39400,0,false)==3840 && take.pending(),"wrong pre-roll tempo or track scale");
    check(take.position(39400,0,true)==3840 && take.position(39645,32,true)==3872 && !take.pending(),
          "clock handoff moved the first sound");
    check(take.position(40500,128,true)==3968 && take.position(90000,-40,true)==3800,
          "rolling take did not follow actual stock position across a tempo change and wrap");
}
}
int main() {
    try {
        first_hit_at_play(); stopped_live_hum(); record_linked_syllables(false); record_linked_syllables(true);
        two_hit_slots(); quick_live_hits(); run(3); run(11); run(7,false);
        for (int mode:{sung_roots,progression}) for (bool silent:{true,false}) record_harmony(mode,silent);
        stock_standby(); hum_scale_controls(); track_clock_after_start(); cancel_wait();
        for (bool hit:{true,false}) for (bool silent:{true,false}) start_on_first_sound(hit,silent);
    } catch (const std::exception& e) {
        std::fprintf(stderr,"%s\n",e.what()); return 1;
    }
}
