// Collection registration for the validated OP-XY 1.2.1 SDK build.
#include "controller.hpp"
#include "device_api.hpp"
#include "../xy2/stock_record.hpp"
#include "../xy2/stock_preview.hpp"
#include "stock_start.hpp"
#include <stock.hpp>
#ifdef MIC_TRIGGERS_HOST_PORT
#include "host_music_port.hpp"
#else
#define OPXY_AUDIO_TRANSPORT_121 1
#include "sdk/telemetry/xy_stock.hpp"
#endif

inline void* operator new(__SIZE_TYPE__,void* p) { return p; }
extern "C" opxy::u32 stock_gui_role() __asm__("stock_gui_role");
extern "C" bool pp_bar_busy(const void*,unsigned) __asm__("pp_bar_busy");
extern "C" int sdk_telemetry_receive(const unsigned char*,unsigned) __asm__("sdk_telemetry_receive");
extern "C" void sdk_telemetry_audio_service() __asm__("sdk_telemetry_audio_service");

namespace {
using namespace mic_triggers;
using namespace mic_triggers::firmware;
using namespace opxy::platform;
constexpr u32 project_id=0x840a0524, loading=0x840a0528, generation_id=0x840a0538;
constexpr u32 recorder_state=0x860c072c, input_enabled=0x08023c48;
Frame now_us() { Frame t=0; stock<void(Frame*)>(0x8d5be3a0)(&t); return t; }
u32 presenter() {
    // Same observed-only stock controller stack as XY2 Print Player.
    constexpr u32 stack=0x0801ed24;
    const u32 depth=word(stack+0x14);
    return depth && depth<=5 ? word(stack+4*(depth-1)) : 0;
}
// The instrument preferences controller singleton is returned at 8c0b388a.
constexpr u32 preset_controller=0x08023944;
bool in_preset(void*,int& track) {
    if (presenter()!=preset_controller || !byte(input_enabled) || !word(project_id) || word(loading))
        return false;
    track=int(byte(kSelectedTrack));
    return track<8;
}
int preset_position(void*) {
    // The native K1 handler reads the raw encoder position at 8c0b3b3a.
    return int(word(0x0802394c+0x10));
}
void preset_scroll(void*,int delta) {
    // Stock K1 consumes event[1]. It updates both the tab and the stock K2 row.
    const int event[2]={0,delta};
    stock<void(u32,u32,const int*)>(0x8c0b3b10)(preset_controller,0,event);
}
RecordStandby standby;
Controller* controller;
firmware::Transport transport() {
    firmware::Transport t{};
    t.project=word(loading)?0:word(project_id); t.generation=word(generation_id);
    if (t.project) t.scene=byte(t.project+6);
    t.ticks=word(kTicks96);
    t.playing=byte(kPlaying)||byte(kPlaying+1);
    const bool ordinary=t.project && !byte(recorder_state) && !byte(recorder_state+1);
    t.armed=ordinary && (byte(kPlaying+2) || (t.playing && extension_record_held()));
    return t;
}
bool identify_pattern(const firmware::Transport& t,int owner,u32 epoch,Pattern& p) {
    if (owner<0 || owner>=8 || !t.project || t.scene>=100) return false;
    const auto stock_pattern=extension_pattern(unsigned(owner));
    if (!stock_pattern.editable) return false;
    p={t.project,t.generation,t.scene,u32(owner),stock_pattern.pattern,stock_pattern.length,stock_pattern.scale,epoch};
    return true;
}
bool pattern(void*,int owner,u32 epoch,Pattern& p,i32& position) {
    if (!identify_pattern(transport(),owner,epoch,p)) return false;
    position=extension_position(p.track); return true;
}
firmware::Transport observe_transport(Frame now) {
    auto t=transport();
    const bool waiting=t.armed && !t.playing;
    if (waiting && !stock_start::waiting()) standby.yield_to_stock();
    Pattern target{};
    const bool have=waiting && controller && identify_pattern(t,controller->owner(),controller->epoch(),target);
    t.wait_since_us=standby.observe(waiting,have?&target:nullptr,now);
    return t;
}
bool current(void*,const Pattern& p) {
    const auto t=transport();
    return p.project && t.project==p.project && t.generation==p.generation &&
           t.scene==p.scene && p.track<8 && !byte(recorder_state) && !byte(recorder_state+1) &&
           !pp_bar_busy(at<const void>(p.project),p.track);
}
bool write_note(void*,const Pattern& p,const TakeNote& n) { return StockRecord(nullptr,current).append(p,n); }
bool start_on_sound(void*,const Pattern& p,StartRate& rate) {
    if (!observe_transport(now_us()).wait_since_us || !standby.matches(p) || p.scale>=16) return false;
    // Print Player uses these same per-track speed ratios for stock pattern ticks.
    const u32 tempo=project_bpm_x10();
    rate={tempo?tempo:audio_bpm_x10(),word(0x840a36e0+8*p.scale),word(0x840a36e4+8*p.scale)};
    return rate.valid() && stock_start::first_note();
}
void preview(void*,bool on,unsigned track,unsigned key,unsigned velocity) {
    mt_stock_preview(on,track,key,velocity,on && controller && controller->previewing_hit());
}
Platform host() { return {nullptr,in_preset,pattern,{nullptr,preview,write_note},start_on_sound}; }

struct AudioRole {
    AudioMusic music;
    wire::AudioEndpoint endpoint;
    u32 last_receive=0,last_service=0; bool leased=false;
    AudioRole() : endpoint(wire::xy_critical(),resolve,this,timing()) {}
    static wire::Bank* resolve(void* c,wire::u16 id,wire::u8 track) {
        return id==service_id && track==0 ? &static_cast<AudioRole*>(c)->music.bank.bank : nullptr;
    }
};
alignas(Controller) unsigned char gui_memory[sizeof(Controller)];
alignas(AudioRole) unsigned char audio_memory[sizeof(AudioRole)];
AudioRole* audio;
Controller& controller_role() {
    if (!controller) {
        controller=new(gui_memory) Controller(host());
        xy2::gui=&controller->ui;
        xy2::gui->native={nullptr,preset_position,preset_scroll};
    }
    return *controller;
}
AudioRole& audio_role() {
    if (!audio) { audio=new(audio_memory) AudioRole(); xy2::audio_capture=&audio->music.capture; }
    return *audio;
}

// Each processor drains its own bounded receive queue in its normal service
// loop. The raw audio callback never sends a packet or allocates storage.
struct Incoming { wire::Packet packet; Frame arrival; };
struct Inbox {
    Incoming items[4]; u32 read,write;
    bool empty() const {
        const auto token=wire::xy_enter(nullptr);
        const bool available=read!=write;
        wire::xy_leave(nullptr,token); return !available;
    }
    void push(const u8* b,u32 length,Frame arrival) {
        const auto token=wire::xy_enter(nullptr);
        if (write-read<4) {
            Incoming& i=items[write&3]; i.packet.size=length; i.arrival=arrival;
            for (u32 k=0;k<length;++k) i.packet.bytes[k]=b[k];
            ++write;
        }
        wire::xy_leave(nullptr,token);
    }
    bool pop(Incoming& i) {
        const auto token=wire::xy_enter(nullptr); const bool take=read!=write;
        if (take) { i=items[read&3]; ++read; }
        wire::xy_leave(nullptr,token); return take;
    }
};
Inbox role_inboxes[2];
}

int sdk_telemetry_receive(const unsigned char* bytes,unsigned n) {
    if (!wire::extension(bytes,n)) return 0;
    wire::Header h{};
    if (!wire::decode(bytes,n,h) || !ours(h) || bytes[29]!=1) return 1;
    const bool gui_side=stock_gui_role()!=0;
    if ((h.kind==wire::Kind::Snapshot)==gui_side)
        role_inboxes[gui_side?1:0].push(bytes,n,gui_side?now_us():0);
    return 1;
}
void sdk_telemetry_audio_service() {
    if ((!audio || !audio->leased) && role_inboxes[0].empty()) return;
    if (stock_gui_role()) return;
    Incoming i;
    const u32 ms=wire::xy_now_ms();
    for (unsigned n=0;n<4 && role_inboxes[0].pop(i);++n) {
        wire::Header h{};
        if (!wire::decode(i.packet.bytes,i.packet.size,h)) continue;
        auto& a=audio_role();
        if (!a.endpoint.receive(i.packet.bytes,i.packet.size,ms)) continue;
        const auto token=wire::xy_enter(nullptr);
        a.music.selection(h.key.generation);
        wire::xy_leave(nullptr,token);
        a.leased=true; a.last_receive=ms;
    }
    if (!audio || !audio->leased) return;
    if (ms-audio->last_receive>400) {
        audio->endpoint.deactivate(); audio->leased=false;
        const auto token=wire::xy_enter(nullptr);
        audio->music.engine.disable();
        wire::xy_leave(nullptr,token); return;
    }
    if (ms-audio->last_service>=4 || audio->music.bank.bank.pending_command()) {
        const auto token=wire::xy_enter(nullptr);
        audio->music.service(ms);
        wire::xy_leave(nullptr,token); audio->last_service=ms;
    }
    wire::XYQueue queue; audio->endpoint.service(ms,wire::xy_send,&queue);
}
void mt_audio_clock() {
    if (!audio || audio->music.engine.owner()<0) return;
    const auto t=audio_transport(); audio->music.tick(t.ticks96,t.bpm_x10,t.playing);
}
void mt_before_stock_key(const opxy::u32* e) {
    if (e[1] && (e[0]==52 || (e[0]==51 && !shift_held())) && stock_start::waiting())
        standby.yield_to_stock();
    if (!controller || !e[1] || e[0]<26 || e[0]>=50 || !controller->ui.panel->map()) return;
    int track=-1;
    if (!in_preset(nullptr,track) || track!=controller->ui.panel->target()) return;
    // The instrument's own physical key path (8c0b29b4..8c0b29ce).
    const int octave=stock<int(u32)>(0x8d58f65c)(unsigned(track));
    const unsigned note=stock<u32(u32,int)>(0x8d5b89ac)(e[0],octave);
    controller->ui.bind_key(unsigned(track),note,true);
}
void mt_after_stock_key(opxy::u32 key) {
    if (key>=50 && key<=52) observe_transport(now_us());
}
void mt_stock_note_input() {
    if (stock_start::waiting()) standby.yield_to_stock();
}
void mt_stock_stopped() { standby.yield_to_stock(); }
void mt_gui_update() {
    static bool servicing=false;
    if (!stock_gui_role() || servicing) return;
    servicing=true;
    auto& c=controller_role(); Incoming i;
    for (unsigned n=0;n<4 && role_inboxes[1].pop(i);++n) c.receive(i.packet,i.arrival);
    const Frame now=now_us();
    const auto playback=observe_transport(now);
    wire::XYQueue queue; c.service(playback,now,wire::xy_send,&queue);
    servicing=false;
}
