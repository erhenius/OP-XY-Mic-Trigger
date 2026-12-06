#include "../xy2/collection.hpp"
#include "../xy2/sequencer.hpp"
#include "../xy2/events.hpp"
#include "../xy2/frame_clock.hpp"
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <vector>

using namespace mic_triggers;
using namespace mic_triggers::xy2;
namespace {
void check(bool v, const char* message) { if (!v) throw std::runtime_error(message); }
struct Rig {
    std::vector<Event> log;
    Engine engine;
    Controls controls;
    Capture capture;
    Panel panel;
    int track=3, native=0;
    static int position(void* c) { return static_cast<Rig*>(c)->native; }
    static void scroll(void* c,int delta) {
        Rig& r=*static_cast<Rig*>(c); r.native+=delta;
        check(r.native>=0 && r.native<=2,"only the native part of K1 reaches stock");
    }
    bool preset=true, online=true;
    std::vector<TakeNote> notes;
    std::vector<int> preview;
    Pattern pattern{1,1,0,3,200,1920,0,17};
    Rig() : engine(emit,this), controls(engine), capture(engine), panel({this,send}) {}
    static void emit(void* c,const Event& e) { static_cast<Rig*>(c)->log.push_back(e); }
    static bool send(void* c,Command cmd) { return static_cast<Rig*>(c)->controls.apply(cmd); }
    static bool page(void* c,int& track) {
        auto& self=*static_cast<Rig*>(c); track=self.track; return self.preset;
    }
    static bool view(void* c,int t,View& v,int& k,int& vel) {
        auto& self=*static_cast<Rig*>(c); v=self.controls.view(t<0?self.engine.owner():t);
        k=-1; vel=0; return self.online;
    }
    static void play(void* c,bool on,unsigned, unsigned key,unsigned) {
        static_cast<Rig*>(c)->preview.push_back(on ? int(key)+1 : -int(key)-1);
    }
    static bool write(void* c,const Pattern& p,const TakeNote& n) {
        auto& self=*static_cast<Rig*>(c);
        if (!(self.pattern==p)) return false;
        self.notes.push_back(n); return true;
    }
    void tone(int count, unsigned& stamp, bool sound) {
        for (int n=0;n<count;++n) {
            i32 pcm[128]{};
            const auto start=engine.now();
            if (sound) for (unsigned i=0;i<64;++i)
                pcm[2*i]=pcm[2*i+1]=i32(std::sin(6.28318530718*220.0*(start+i)/44100)*900000000);
            capture.observe(14,true,pcm,++stamp,0);
        }
    }
};
struct Surface {
    bool third=false, right=false, lips=false, stock_labels=false, cleared=false;
    bool ready(bool) { return true; }
    void sidebar(bool selected) { third=true; stock_labels=selected; }
    void begin_rows(int) { right=true; }
    void row(unsigned,const char*,const char*) {}
    void end_rows() {}
    void span(int x,int,int y,u32) { if (x==461 && y==177) lips=true; }
    void rect(int x,int y,int w,int h,u32) { cleared=(x==0 && y==0 && w==480 && h==220); }
};
Event event(Type t,Frame at,Frame decided,bool live,bool rec) {
    return {t,at,decided,3,57, t==Type::note_on?90:0,0,live,rec};
}
void controls_test() {
    Rig r;
    Gui ui; ui.panel=&r.panel; ui.context=&r; ui.preset=r.page; ui.read=r.view; ui.bends=false;
    ui.native={&r,r.position,r.scroll};
    auto stock_buttons = [&] {
        for (unsigned index=6;index<=9;++index)
            check(!ui.key(index,true,false) && !ui.key(index,false,false),"stock module key pair");
    };
    auto click = [&](unsigned index) { return ui.key(index,true,false) && ui.key(index,false,false); };
    check(!ui.key(2,true,false),"stock Shift + Instrument must pass");
    stock_buttons();
    Surface stock;
    check(!ui.draw(stock,false) && stock.third && !stock.right && !stock.stock_labels && !stock.lips,
          "idle entry only draws in the third sidebar row");
    check(ui.turn(0,1,false) && r.native==1 && r.panel.target()<0,"first partial movement stays in Settings");
    check(ui.turn(0,1,false) && r.native==2 && r.panel.target()<0,"two raw counts reach Mod");
    check(!ui.turn(1,1,false) && !ui.turn(3,1,false) && !ui.key(12,true,false),"Mod inputs pass");
    check(!ui.turn(0,1,true) && !ui.key(12,true,true),"Print overlay owns its controls");
    check(ui.turn(0,2,false) && r.panel.target()==3,"consecutive K1 detents open Mic");
    Surface selected_frame;
    check(ui.draw(selected_frame,false) && selected_frame.cleared,"erase the previous cursor before painting Mic");
    stock_buttons();
    r.online=false;
    Surface connecting;
    check(ui.draw(connecting,false) && connecting.third && connecting.stock_labels &&
          ui.turn(3,1,false) && click(12) && r.engine.owner()<0,"disconnected mic cannot change native settings");
    r.online=true;
    check(ui.turn(3,1,false)&&r.engine.owner()==3,"K4 edits the selected value");
    check(click(12) && !r.panel.map(),"clicking Active cannot jump to the map");
    check(ui.turn(1,2,false) && click(12) && r.panel.map(),"K2 selects and K3 opens sound map");
    check(click(13) && r.controls.view(3).lesson==Lesson::settling,"K4 release starts the quiet period");
    check(click(11) && r.controls.view(3).lesson==Lesson::idle && r.panel.map(),"K2 cancels current lesson");
    check(click(12),"K3 starts a new lesson");
    unsigned stamp=0; i32 tap[128]{};
    for (unsigned i=0;i<64;++i) tap[2*i] = tap[2*i+1] = 900000000 / int(i+1);
    r.capture.observe(14,true,tap,++stamp,0); r.tone(32,stamp,false);
    check(r.controls.view(3).lesson==Lesson::sound && !ui.bind_key(3,14,true),"a switch click cannot teach the slot");
    r.capture.observe(14,true,tap,++stamp,0); r.tone(12,stamp,false);
    check(r.controls.view(3).lesson==Lesson::key,"lesson recognized from audio");
    check(!ui.bind_key(3,38,false) && !ui.bind_key(4,38,true),"ignore MIDI and wrong track when teaching");
    check(ui.bind_key(3,38,true) && r.controls.view(3).keys[0]==38,"physical key binds");
    check(ui.turn(2,2,false)&&r.controls.view(3).keys[0]==40,"K3 rebind");
    Surface s; check(ui.draw(s,false)&&s.third&&s.right&&s.lips&&s.stock_labels,"selected right pane and active badge");
    check(ui.key(11,true,false) && !r.panel.map(),"K2 click returns to main settings");
    check(ui.turn(0,-1,false) && r.panel.target()<0,"K1 back reveals Mod");
    check(ui.key(11,false,false) && !ui.key(11,false,false),"a held encoder releases exactly once");
    check(!ui.turn(2,1,false) && r.panel.target()<0,"Mod parameters belong to stock");
    check(ui.turn(0,-2,false) && r.native==1 && r.panel.target()<0,"reverse across Mod uses only residual movement");
    check(ui.turn(0,6,false) && r.panel.target()==3,"one fast swipe goes straight to Mic");
    check(ui.turn(0,-4,false) && r.panel.target()<0,"one fast reverse swipe reaches Settings");
    check(ui.turn(0,4,false) && r.panel.target()==3,"return to Mic with two rows of travel");
    r.preset=false; Surface outside;
    check(!ui.draw(outside,false)&&!outside.third&&!outside.right&&outside.lips&&r.engine.owner()==3,
          "leaving settings keeps listening and only draws the badge");
    r.preset=true; r.track=6;
    check(ui.turn(0,1,false) && r.panel.target()<0,"reopen on retained stock Mod without a jump");
    check(ui.turn(0,1,false) && ui.turn(2,1,false) && r.engine.owner()==6,"move owner");
    check(r.controls.view(3).learned[0]&&!r.controls.view(6).learned[0],"destinations keep their maps");
}
void capture_test() {
    Rig r;
    r.controls.apply({Control::mode,3,0,1}); r.controls.apply({Control::arm,3,0,1});
    unsigned stamp=0; i32 external[128]{};
    r.capture.observe(13,true,external,++stamp,0); r.capture.observe(14,false,external,++stamp,0);
    check(r.engine.now()==0,"external source advanced recognizer");
    r.tone(45,stamp,true); check(r.engine.indicator()==Indicator::recognized,"Hum not recognized");
    const Frame frame=r.engine.now();
    r.capture.observe(14,true,external,stamp,0); r.capture.observe(13,false,nullptr,stamp,0);
    check(r.engine.now()==frame&&r.engine.indicator()==Indicator::recognized,"duplicate or unrelated lane affected gate");
    r.capture.service(100); r.capture.service(141);
    check(r.engine.indicator()==Indicator::listening&&r.log.back().type==Type::note_off,"missing ADC did not release");
    r.tone(45,stamp,true); r.capture.observe(14,true,nullptr,++stamp,0);
    check(r.engine.indicator()==Indicator::listening&&r.engine.owner()==3,"null lane left held note or disarmed");
}
void sequencer_test() {
    Rig r; Sequencer s({&r,r.play,r.write});
    s.clock(r.pattern,0,1800,true,true); s.clock(r.pattern,4410,72,true,true);
    s.event(r.pattern.input_epoch,event(Type::note_on,1102,4410,false,true));
    s.clock(r.pattern,8820,264,true,true); s.event(r.pattern.input_epoch,event(Type::note_off,6000,8000,false,true));
    check(r.preview.empty()&&r.notes.size()==1,"Next Pass previewed or did not record");
    const auto& n=r.notes[0];
    check(n.position==-72 && n.length==213 && n.key==57 && n.velocity==90,"pickup, duration or velocity");
    s.event(r.pattern.input_epoch,event(Type::note_on,8000,8820,true,true)); s.clock(r.pattern,9000,272,true,false);
    s.event(r.pattern.input_epoch,event(Type::note_off,9000,9064,true,true));
    check(r.preview.size()==2&&r.notes.size()==2,"Record off split live voice incorrectly");
    s.clock(r.pattern,10000,300,true,true); s.clock(r.pattern,11000,350,true,false);
    s.event(r.pattern.input_epoch,event(Type::note_on,10500,11500,false,true));
    s.event(r.pattern.input_epoch,event(Type::note_off,10800,11564,false,true));
    check(r.notes.size()==3&&r.notes.back().length==15,"late release before punch out");
    s.event(r.pattern.input_epoch,event(Type::note_on,11000,11500,true,true));
    ++r.pattern.generation; ++r.pattern.input_epoch; s.clock(r.pattern,12000,400,true,true);
    s.event(r.pattern.input_epoch,event(Type::note_off,12000,12064,true,true));
    s.event(r.pattern.input_epoch-1,event(Type::note_on,12000,12064,true,true));
    check(r.notes.size()==3&&r.preview.size()==4,"project change leaked a gate or wrote new pattern");
    s.clock(r.pattern,13000,450,false,false);
    s.event(r.pattern.input_epoch,event(Type::note_on,13000,13100,true,true)); s.event(r.pattern.input_epoch,event(Type::note_off,13000,13200,true,true));
    check(r.preview.size()==6&&r.notes.size()==3,"stopped transport live monitoring");
}
void recognized_to_pattern() {
    Rig r; Sequencer s({&r,r.play,r.write});
    r.controls.apply({Control::mode,3,0,1}); r.controls.apply({Control::hear,3,0,1});
    r.controls.apply({Control::arm,3,0,1}); r.engine.set_recording(true);
    unsigned stamp=0; std::size_t delivered=0;
    for (int i=0;i<140;++i) {
        const Frame start=r.engine.now();
        if (!i) s.clock(r.pattern,start,1800,true,true);
        r.tone(1,stamp,i>=32 && i<100);
        s.clock(r.pattern,r.engine.now(),i32((1800+r.engine.now()*1920/44100)%1920),true,true);
        while (delivered<r.log.size()) s.event(r.pattern.input_epoch,r.log[delivered++]);
    }
    check(r.preview.empty()&&r.notes.size()==1&&r.notes[0].key==57,"Hum from capture to silent sequence");
    check(r.notes[0].position>=-32 && r.notes[0].position<=-28,"Hum timing followed decision after the wrap");
    check(r.notes[0].length>=185&&r.notes[0].length<=195,"Hum gate");
}
void duplicate_audio_timestamp() {
    Rig r; Sequencer s({&r,r.play,r.write});
    s.clock(r.pattern,1000,100,true,true);
    s.event(r.pattern.input_epoch,event(Type::note_on,1000,1000,true,true));
    s.clock(r.pattern,1000,108,true,true);
    s.clock(r.pattern,1300,120,true,true);
    s.event(r.pattern.input_epoch,event(Type::note_off,1300,1300,true,true));
    check(r.notes.size()==1 && r.notes[0].position==100 && r.notes[0].length==20 &&
          r.preview.size()==2,"repeated ADC stamp discarded an armed note");
}
void held_preview_at_play() {
    Rig r; Sequencer s({&r,r.play,r.write});
    s.clock(r.pattern,0,0,false,false);
    s.event(17,event(Type::note_on,0,5,true,true));
    s.clock(r.pattern,64,0,true,true);
    check(r.preview.size()==1,"Play cut an already sounding mic note");
    s.clock(r.pattern,256,7,true,true);
    s.event(17,event(Type::note_off,240,256,true,true));
    check(r.preview.size()==2 && r.notes.empty(),"a pre-arm held note was written into the take");
    s.event(17,event(Type::note_on,256,256,true,true));
    for (unsigned f=320;f<=25792;f+=32) s.clock(r.pattern,f,i32((f/16)%1920),true,true);
    s.event(17,event(Type::note_off,21920,25792,true,true));
    check(r.notes.size()==1 && r.notes[0].length==1363 && r.preview.size()==4,
          "fast clock polling lost a long note with a backdated release");
}
void tapped_to_pattern() {
    Rig r; Sequencer s({&r,r.play,r.write}); unsigned stamp=0;
    r.controls.apply({Control::arm,3,0,1});
    r.controls.apply({Control::learn,3,0,0});
    auto block=[&](unsigned i, unsigned begin) {
        i32 pcm[128]{};
        for (unsigned j=0;j<64;++j) {
            const int sample=int(i*64+j)-int(begin);
            if (sample>=0 && sample<700) pcm[2*j]=pcm[2*j+1]=i32(
                std::cos(6.28318530718*240.0*sample/44100)*std::exp(-sample/100.0)*1000000000);
        }
        r.capture.observe(14,true,pcm,++stamp,0);
    };
    for (unsigned i=0;i<60;++i) block(i,2048);
    check(r.controls.apply({Control::bind,3,0,36}),"learn a tap from the capture adapter");
    r.engine.set_recording(true); const Frame base=r.engine.now();
    s.clock(r.pattern,base,1840,true,true);
    std::size_t next=r.log.size();
    for (unsigned i=0;i<75;++i) {
        block(i,1100);
        s.clock(r.pattern,r.engine.now(),i32((1840+(r.engine.now()-base)*1920/44100)%1920),true,true);
        while (next<r.log.size()) s.event(r.pattern.input_epoch,r.log[next++]);
    }
    check(r.notes.size()==1&&r.notes[0].key==36&&r.preview.size()==2,"live hit to pattern and one preview pair");
    check(r.notes[0].position>=-34&&r.notes[0].position<=-31,"hit onset before downbeat");
    check(r.notes[0].length>=95 && r.notes[0].length<=97,"50 ms hit gate within a stock tick");
}
void crossed_roles() {
    Rig r; Sequencer s({&r,r.play,r.write}); EventSender audio; EventReceiver gui(s);
    audio.start(17); gui.start(17); s.clock(r.pattern,0,0,true,true);
    audio.publish(event(Type::note_on,50,100,true,true));
    auto packet=*audio.pending();
    check(gui.receive(packet,0)==Receipt::retry && r.preview.empty(),"wait for recorder clock");
    s.clock(r.pattern,100,10,true,true);
    check(gui.receive(packet,100)==Receipt::acknowledge,"first event");
    check(gui.receive(packet,100)==Receipt::acknowledge && r.preview.size()==1,"retransmit played twice");
    audio.acknowledge(16,packet.word[1]); check(audio.pending()!=nullptr,"stale acknowledgement");
    audio.acknowledge(17,packet.word[1]);
    audio.publish(event(Type::note_off,80,120,true,true));
    packet=*audio.pending(); gui.receive(packet,100); audio.acknowledge(17,packet.word[1]);
    check(!audio.pending()&&r.notes.size()==1&&r.notes[0].position==5&&r.notes[0].length==3,"two-role commit");
    audio.publish(event(Type::note_on,90,120,true,true));
    packet=*audio.pending(); gui.receive(packet,100); audio.acknowledge(17,packet.word[1]);
    for (unsigned i=0;i<34;++i) audio.publish(event(Type::note_on,90,120,true,true));
    auto reset=*audio.pending();
    check(reset.word[2]==EventSender::reset_code&&gui.receive(reset,100)==Receipt::acknowledge,"queue overflow reset");
    check(r.preview.size()==4&&r.preview.back()<0,"overflow left a preview held");
    gui.start(18);
    check(gui.receive(packet,100)==Receipt::ignore&&r.preview.size()==4,"previous owner event");
}
void role_clock() {
    FrameClock c; c.start(17); Frame frame=0; u32 nonce=c.probe(100000);
    check(!c.echo(16,nonce,4096,102000)&&!c.frame_at(102000,frame),"stale epoch accepted");
    check(!c.echo(17,nonce,4096,102000),"single anchor accepted");
    nonce=c.probe(140000);
    check(c.echo(17,nonce,5860,142000)&&c.frame_at(151000,frame)&&frame==6301,"audio/GUI clock mapping");
    nonce=c.probe(160000);
    check(!c.echo(17,nonce,6742,172000)&&!c.frame_at(260000,frame),"stale or slow fit accepted");
    nonce=c.probe(190000);
    check(!c.echo(17,nonce,5860,192000)&&!c.frame_at(200000,frame),"stalled input used for recording");
}
}
int main() {
    try { controls_test(); capture_test(); sequencer_test(); recognized_to_pattern(); duplicate_audio_timestamp();
          held_preview_at_play(); tapped_to_pattern(); crossed_roles(); role_clock(); }
    catch(const std::exception& e) { std::fprintf(stderr,"%s\n",e.what()); return 1; }
    std::puts("PASS XY2 panel/learn, input ownership, recorder timing, live Hit, silent Hum, role delivery and clock checks");
}
