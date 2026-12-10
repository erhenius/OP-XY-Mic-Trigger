#include "mic_triggers.hpp"
#include "hum_syllable.hpp"
#include "scales.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <vector>

using namespace mic_triggers;
namespace {
const double pi=3.14159265358979323846;
void expect(bool ok,const char* why) { if (!ok) throw std::runtime_error(why); }
struct Rig {
    std::vector<Event> log;
    Engine engine;
    double phase=0;
    Rig() : engine(append,this) {}
    static void append(void* ptr,const Event& event) { static_cast<Rig*>(ptr)->log.push_back(event); }
    void hum(Pitch pitch=Pitch::bends,Hear hear=Hear::live,int id=2,int transpose=0) {
        Settings s; s.mode=Mode::hum; s.pitch=pitch; s.hear=hear; s.transpose=transpose;
        expect(engine.configure(id,s)&&engine.activate(id),"configure/arm");
        engine.set_recording(true);
    }
    template<class Signal> void audio(int blocks,Signal signal,bool right_only=false) {
        opxy::i32 pcm[128], before[128];
        for (int b=0;b<blocks;++b) {
            for (int i=0;i<64;++i) {
                double amp=std::max(-0.99999,std::min(0.99999,signal(b*64+i)));
                pcm[2*i+1]=static_cast<opxy::i32>(std::llround(amp*2147483647.0));
                pcm[2*i]=right_only?0:pcm[2*i+1];
            }
            std::copy(pcm,pcm+128,before);
            engine.process(pcm);
            expect(std::equal(pcm,pcm+128,before),"input was modified");
        }
    }
    void silence(int blocks=55) { audio(blocks,[](int){return 0.;}); }
    template<class F> void tone(int blocks,F frequency,bool right_only=false) {
        audio(blocks,[&](int i){ phase+=2*pi*frequency(i)/44100.;
            return 0.39*std::min(1.0,double(i+1)/70.0)*std::sin(phase); },right_only);
    }
    void hit(int shape,double gain=0.55) {
        audio(80,[&](int i) {
            if (shape==0) return gain*std::exp(-i/210.)*std::cos(i*2*pi*210./44100.);
            if (shape==1) return gain*std::exp(-i/410.)*std::cos(i*2*pi*3900./44100.);
            return gain*(i<9 ? (i%2?1.:-1.) : 0.);
        });
    }
    void teach(unsigned slot,unsigned key,int shape) {
        expect(engine.learn(slot),"arm learn");
        hit(shape); expect(engine.bind(key),"bind learned slot"); silence();
    }
    std::vector<Event> get(Type type) const {
        std::vector<Event> out;
        for (auto e:log) if (e.type==type) out.push_back(e);
        return out;
    }
};
void timing() {
    for (auto hz:{110.,220.,440.}) {
        Rig r; r.hum(); r.silence(68);
        Frame start=r.engine.now();
        r.tone(140,[hz](int){return hz;},true);
        Frame end=r.engine.now();
        r.silence();
        auto on=r.get(Type::note_on),off=r.get(Type::note_off);
        expect(on.size()==1 && off.size()==1,"steady note count");
        expect(on[0].key==(hz==110.?45:hz==220.?57:69),"right-channel pitch");
        expect(on[0].at>=start && on[0].at<start+64,"onset was not tied to amplitude");
        expect(on[0].available>on[0].at && on[0].available-on[0].at<4410,"pitch decision window");
        expect(off[0].at<=end && off[0].at+66>=end,"backdated release");
        std::printf("  %.0f Hz: onset +%llu samples, recognition %.1f ms\n",hz,
            static_cast<unsigned long long>(on[0].at-start),1000.*double(on[0].available-start)/44100.);
    }
}
void vibrato() {
    for (auto mode:{Pitch::notes,Pitch::bends}) {
        Rig r; r.hum(mode); r.silence();
        r.tone(760,[](int i){return 220.*std::exp2(30.*std::sin(2*pi*5*i/44100.)/1200.);});
        r.silence();
        expect(r.get(Type::note_on).size()==1 && r.get(Type::note_off).size()==1,"vibrato retriggered note");
        const auto bends=r.get(Type::bend);
        if (mode==Pitch::notes) expect(bends.empty(),"notes mode emitted bends");
        else {
            int lo=0,hi=0;
            for (auto b:bends) { lo=std::min(lo,b.cents); hi=std::max(hi,b.cents); }
            expect(lo<=-24 && lo>=-50 && hi>=24 && hi<=50,"vibrato contour");
            std::printf("  A3 vibrato: %d..%d cents on one held note\n",lo,hi);
        }
    }
}
void glide() {
    for (auto mode:{Pitch::notes,Pitch::bends}) {
        Rig r; r.hum(mode); r.silence();
        const double c=261.625565;
        r.tone(640,[c](int i){ double ramp=std::max(0.,std::min(1.,(i-6400.)/17640.));
            return c*std::exp2(ramp/3.); });
        r.silence();
        const auto on=r.get(Type::note_on), off=r.get(Type::note_off);
        expect(!on.empty() && on.size()==off.size() && on.front().key==60,"glide gates");
        if (mode==Pitch::bends) {
            expect(on.size()==1,"glide split in bends");
            int settled=0;
            for (auto b:r.get(Type::bend)) {
                expect(b.cents>=-60 && b.cents<470,"octave outlier leaked");
                if (b.at < off.back().at-4096) settled=b.cents;
            }
            expect(settled>=395 && settled<=405,"glide endpoint");
            std::printf("  C4 to E4: one note, settled at %+d cents\n",settled);
        } else {
            expect(on.size()>=4 && on.back().key==64,"legato in notes mode");
            for (unsigned i=1;i<on.size();++i) expect(on[i].key>on[i-1].key && off[i-1].at==on[i].at,"legato handoff");
        }
    }
}
void articulation() {
    Rig r; r.hum(); r.silence();
    for (int i=0;i<2;++i) { r.tone(95,[](int){return 220.;}); r.silence(25); }
    expect(r.get(Type::note_on).size()==2 && r.get(Type::note_off).size()==2,"da-da count");
}
void linked_syllables() {
    for (Pitch pitch : {Pitch::notes,Pitch::bends}) for (bool plosive : {false,true}) for (double level : {.07,.45}) {
        Rig r;
        r.hum(pitch, Hear::live);
        r.silence();
        const Frame start = r.engine.now();
        const unsigned spacing = plosive ? 4608 : 6144;
        r.audio(4 * spacing / 64, [&](int i) {
            return level * hum_fixture::syllable(i, spacing, 196., plosive);
        });
        r.silence();
        const auto on = r.get(Type::note_on), off = r.get(Type::note_off);
        expect(on.size()==4 && off.size()==4, "four linked bo syllables merged or doubled");
        for (unsigned i=0; i<4; ++i) {
            const Frame at = start + i * spacing;
            expect(on[i].key==55 && off[i].key==55 && on[i].record && on[i].live,
                   "rearticulated pitch or delivery changed");
            expect(on[i].at+300>=at && on[i].at<=at+420 && off[i].at>on[i].at,
                   "syllable onset shifted away from the mouth opening");
            if (i) expect(off[i-1].at<on[i].at, "no gap between recorded syllables");
        }
    }
}
void arm_between_syllables() {
    Rig r;
    r.hum(Pitch::notes);
    r.engine.set_recording(false);
    r.silence();
    const unsigned spacing=6144, cut=spacing+512;
    auto phrase=[&](unsigned i) {
        return .3*hum_fixture::syllable(i,spacing,i<2*spacing?196.:220.,false);
    };
    r.audio(cut/64,phrase);
    r.engine.set_recording(true); // the second syllable started just before punch-in
    r.audio((3*spacing-cut)/64,[&](int i) { return phrase(cut+i); });
    r.silence();
    const auto on=r.get(Type::note_on), off=r.get(Type::note_off);
    expect(on.size()==3 && off.size()==3 && on[0].key==55 && on[1].key==55 && on[2].key==57,
           "wrong note at an articulated pitch change");
    for (unsigned i=0;i<3;++i)
        expect(on[i].live && off[i].live && on[i].record==(i==2) && off[i].record==(i==2),
               "punch-in captured a syllable which began before arming");
}
void sustained_vowel() {
    for (double hz : {98.,196.,392.}) {
        Rig r;
        r.hum(Pitch::notes);
        unsigned random=1256;
        auto room=[&]() {
            random=random*1664525u+1013904223u;
            return (double(random)/4294967296.-.5)*.0015;
        };
        r.audio(80,[&](int) { return room(); });
        r.audio(1050,[&](int i) {
            const double time = i / 44100.;
            r.phase += 2*pi*hz*std::exp2(.022*std::sin(2*pi*5*time))/44100.;
            if (i>=42000 && i<43100) return room(); // 25 ms dropout with ambient noise
            const double tremolo = i<33000 ? .58 + .41*std::sin(2*pi*9*time) : 1.;
            const double gain = .07 * std::min(1., i/550.) * tremolo;
            const double click = i==35280 ? .16 : 0.;
            return gain*(.70*std::sin(r.phase)+.25*std::sin(3*r.phase)) + click + room();
        });
        r.silence();
        expect(r.get(Type::note_on).size()==1 && r.get(Type::note_off).size()==1,
               "sustained vowel split on vibrato, tremolo, dropout or click");
    }
}
void routing() {
    Rig r; r.hum(Pitch::bends,Hear::next_pass); r.silence();
    r.tone(90,[](int){return 220.;});
    auto on=r.get(Type::note_on);
    expect(on.size()==1 && !on[0].live && on[0].record && on[0].target==2,"silent recording path");
    Settings other; other.mode=Mode::hum; other.transpose=-12;
    expect(r.engine.configure(7,other) && r.engine.owner()==2,"browsing another destination retargeted");
    expect(r.engine.activate(2) && r.get(Type::note_off).empty(),"rearming interrupted voice");
    expect(r.engine.activate(7),"handoff");
    auto off=r.get(Type::note_off);
    expect(off.size()==1 && off[0].target==2 && !off[0].live && off[0].record,"release previous target");
    r.silence(); r.tone(100,[](int){return 220.;});
    on=r.get(Type::note_on);
    expect(on.size()==2 && on.back().target==7 && on.back().key==45 && on.back().live,"destination-local transpose");
    r.engine.set_recording(false);
    off=r.get(Type::note_off);
    expect(off.back().record && !off.back().live && off.back().target==7,"disarm closes only recorder gate");
    r.engine.disable(); off=r.get(Type::note_off);
    expect(off.back().live && !off.back().record && off.back().target==7,"stop closes live gate");
    const auto n=r.log.size(); r.tone(95,[](int){return 330.;}); expect(n==r.log.size(),"disabled engine produced events");
    expect(!r.engine.activate(99) && r.engine.owner()==-1,"invalid target");
}
void hit_map() {
    Rig r; expect(r.engine.activate(1),"hit owner"); r.engine.set_recording(true);
    r.teach(0,36,0); r.teach(1,38,1);
    expect(r.get(Type::learned).size()==2 && r.get(Type::note_on).empty(),"learning played a note");
    for (int shape=0;shape<2;++shape) {
        for (double vol:{0.12,0.65}) {
            Frame start=r.engine.now(); r.hit(shape,vol); r.silence();
            auto hits=r.get(Type::note_on);
            expect(!hits.empty() && hits.back().at==start && hits.back().key==(shape?38:36),"gain-independent sound map");
        }
    }
    auto hits=r.get(Type::note_on), offs=r.get(Type::note_off);
    expect(hits.size()==4 && offs.size()==4 && hits[0].velocity<hits[1].velocity,"hit velocity and gates");
    expect(hits[0].available-hits[0].at==512 && offs[0].at-hits[0].at==2205,"hit timing");
    r.hit(2); expect(r.get(Type::note_on).size()==4 && !r.get(Type::rejected).empty(),"unknown hit accepted");
    r.engine.learn(0); r.hit(1); r.engine.cancel_learn(); expect(!r.engine.bind(42),"cancelled learn committed");
    r.hit(0); expect(r.get(Type::note_on).back().key==36,"cancelled training replaced mapping");
    r.teach(2,42,1); auto before=r.get(Type::note_on).size(); r.hit(1);
    expect(r.get(Type::note_on).size()==before,"ambiguous hit accepted");
    r.engine.activate(6); r.hit(0); expect(r.get(Type::note_on).size()==before,"hit map leaked to new destination");
    r.engine.activate(1); r.hit(0); expect(r.get(Type::note_on).size()==before+1,"owner lost its map");
}
void gate_and_indicator() {
    struct Painter {
        unsigned spans=0; bool outside=false;
        void span(int left,int right,int y,unsigned) {
            ++spans; outside |= left<461 || right>475 || left>right || y<177 || y>187;
        }
    };
    Painter p;
    draw_indicator(p,Indicator::off); expect(p.spans==0,"disabled lips painted");
    draw_indicator(p,Indicator::listening); draw_indicator(p,Indicator::recognized);
    expect(!p.outside && p.spans>22,"lips entered Bar Controls area");
    Rig r; expect(r.engine.indicator()==Indicator::off,"initial indicator");
    r.hum(Pitch::bends,Hear::next_pass); r.silence();
    expect(r.engine.indicator()==Indicator::listening,"armed icon");
    r.engine.set_recording(false);
    r.tone(80,[](int){return 330.;});
    auto on=r.get(Type::note_on);
    expect(on.size()==1 && !on[0].live && !on[0].record && r.engine.indicator()==Indicator::recognized,
           "recognition independent of monitoring and record");
    r.silence(); expect(r.engine.indicator()==Indicator::listening,"released icon");
    r.engine.disable(); expect(r.engine.indicator()==Indicator::off,"disarm icon");
}
void settings_roundtrip() {
    Rig r; r.engine.activate(1); r.teach(0,36,0); r.teach(1,38,1);
    expect(r.engine.assign_note(1,1,55),"edit assigned key");
    r.hum(Pitch::bends,Hear::next_pass,7,-12);
    opxy::u8 bytes[2048]={};
    unsigned size=r.engine.save_settings(bytes,sizeof bytes);
    expect(size==32,"compact settings footprint for two targets, two hits");
    opxy::u8 tiny[]={77};
    expect(r.engine.save_settings(tiny,1)==0 && tiny[0]==77,"short save modified output");
    Rig restored;
    expect(restored.engine.load_settings(bytes,size) && restored.engine.owner()==7,"saved owner");
    expect(restored.engine.indicator()==Indicator::listening,"restored a transient gate");
    auto d=restored.engine.destination(7);
    expect(d && d->settings.transpose==-12 && d->settings.hear==Hear::next_pass,"local settings");
    restored.engine.activate(1);
    for (unsigned len=0;len<size;++len)
        expect(!restored.engine.load_settings(bytes,len) && restored.engine.owner()==1,"truncated configuration applied");
    bytes[2]=6; expect(!restored.engine.load_settings(bytes,size),"unknown version"); bytes[2]=1;
    bytes[7]=255; expect(!restored.engine.load_settings(bytes,size),"corrupt settings flags");
    restored.hit(1);
    auto on=restored.get(Type::note_on);
    expect(on.size()==1 && on[0].key==55,"trained fingerprint round trip");
}
void boundary() {
    Rig r; r.hum(Pitch::bends,Hear::next_pass);
    constexpr unsigned loop=44100;
    const unsigned start=loop-96;
    double phase=0;
    r.audio(880,[&](int i) {
        if (unsigned(i)<start || unsigned(i)>=start+6400) return 0.;
        phase+=2*pi*220./44100.; return .4*std::sin(phase);
    });
    auto on=r.get(Type::note_on);
    expect(on.size()==1 && on[0].at<loop && on[0].available>loop,"boundary test did not straddle");
    expect(on[0].at>=start && on[0].at<start+64 && !on[0].live && on[0].record,"loop onset moved to pitch decision");
}
void overlapping_hit() {
    Rig r; r.engine.activate(1); r.teach(0,36,0);
    const Frame begin=r.engine.now();
    r.audio(120,[](int i) {
        const int offset=i<2048?i:i-2048;
        return .6*std::exp(-offset/170.)*std::cos(offset*2*pi*210./44100.);
    });
    auto hits=r.get(Type::note_on), offs=r.get(Type::note_off);
    expect(hits.size()==2 && offs.size()==2,"fast repeated tap gates");
    expect(offs[0].at==hits[1].at && hits[1].at==begin+2048,"stale gate cut through retrigger");
    expect(offs[1].at>hits[1].at,"retrigger release");
}
void quiet() {
    Rig r; r.hum(); r.silence(); r.audio(400,[](int i){return 0.00015*std::sin(2*pi*i/31.);});
    expect(r.log.empty(),"quiet room generated notes");
}
void ringing_roll() {
    for (const int spacing:{2756,1764}) {
        Rig r; r.engine.activate(1); r.teach(0,36,0); r.teach(1,38,1);
        const Frame start=r.engine.now();
        const int lead=4096, count=12;
        r.audio((lead+spacing*(count+2))/64,[&](int i) {
            double value=.020*std::sin(i*2*pi*137./44100.);
            if (i<lead) return value;
            const int beat=(i-lead)/spacing, n=(i-lead)%spacing;
            if (beat<count) {
                const double gain=beat%3==0 ? .50 : .24;
                value+=gain*std::exp(-n/(beat%2?410.:210.))*std::cos(n*2*pi*(beat%2?3900.:210.)/44100.);
            }
            return value;
        });
        r.silence();
        const auto on=r.get(Type::note_on), off=r.get(Type::note_off);
        expect(on.size()==count && off.size()==count,"lost or doubled a tap over a ringing background");
        for (int i=0;i<count;++i) {
            const Frame at=start+lead+i*spacing;
            expect(on[i].at==at && on[i].key==(i%2?38:36) && off[i].at>at,
                   "roll timing or learned sound changed");
        }
    }
}
void harmonic_voice() {
    Rig r; r.hum(); r.silence();
    unsigned rng=12345;
    r.audio(600,[&](int i) {
        rng=rng*1664525u+1013904223u;
        const double noise=(double(rng)/4294967296.-.5)*.003;
        const double phase=i*(2*pi*196/44100.);
        return std::min(1.,i/120.)*(.13*std::sin(phase)+.22*std::sin(2*phase)+
               .11*std::sin(3*phase)+.08*std::sin(4*phase))+noise;
    });
    r.silence();
    auto notes=r.get(Type::note_on);
    expect(notes.size()==1 && notes[0].key==55,"strong harmonic and noise displaced fundamental");
    for (auto e:r.get(Type::bend)) expect(e.cents>-60 && e.cents<60,"harmonic contour jumped octave");
}
void changing_hum_timbre() {
    Rig r; r.hum(Pitch::notes); r.silence();
    const Frame begin=r.engine.now();
    unsigned random=1443;
    r.audio(560,[&](int i) {
        random=random*1664525u+1013904223u;
        const double noise=(double(random)/4294967296.-.5)*.006;
        const double phase=i*2*pi*196/44100.;
        const bool thin=(i/4500)%2==0;
        return std::min(1.,i/110.)*((thin?.07:.31)*std::sin(phase)+.45*std::sin(2*phase)
                 +.025*std::sin(3*phase))+noise;
    });
    r.silence();
    auto notes=r.get(Type::note_on);
    expect(notes.size()==1 && notes[0].key==55,"changing harmonic balance retriggered a held G3");
    expect(notes[0].at-begin<64,"confidence delay moved the recorded hum attack");
}
void held_phrase() {
    Rig r; r.hum(Pitch::notes); r.silence();
    const Frame begin=r.engine.now();
    r.audio(1150,[&](int i) {
        const double cents=i<42400 ? 39.+22.*std::sin(2*pi*5*i/44100.) : 100.;
        r.phase+=2*pi*220.*std::exp2(cents/1200.)/44100.;
        if (i>=17000 && i<18200) return 0.; // 27 ms breath break during the A
        return .25*std::sin(r.phase);
    });
    const Frame end=r.engine.now();
    r.silence(90);
    const auto on=r.get(Type::note_on), off=r.get(Type::note_off);
    expect(on.size()==2 && off.size()==2 && on[0].key==57 && on[1].key==58,
           "wavery held A and deliberate semitone must make exactly two notes");
    expect(on[0].at<begin+64 && off[0].at==on[1].at &&
           on[1].at>=begin+41000 && on[1].at<begin+44700 &&
           off[1].at<=end && off[1].at+66>=end,"held phrase timing");
    r.tone(80,[](int){return 233.08188;}); r.silence();
    expect(r.get(Type::note_on).size()==3 && r.get(Type::note_off).size()==3,"fresh attack on the same pitch");
}
void lock_control() {
    for (const int lock:{0,lock_steps}) {
        Rig r; r.hum(Pitch::notes); r.silence();
        r.tone(100,[](int){return 220.;});
        Settings s=r.engine.destination(2)->settings; s.pitch_lock=lock;
        expect(r.engine.configure(2,s) && r.get(Type::note_off).empty(),"editing lock interrupted the held note");
        r.tone(120,[](int){return 220.*std::exp2(.70/12.);});
        expect(r.get(Type::note_on).size()==(lock?1u:2u),"lock did not change semitone hysteresis");
        r.tone(160,[](int){return 233.08188;}); r.silence();
        expect(r.get(Type::note_on).size()==2 && r.get(Type::note_on).back().key==58 &&
               r.get(Type::note_off).size()==2,"full lock swallowed a deliberate neighbouring note");
        u8 data[64]{};
        const unsigned n=r.engine.save_settings(data,sizeof data);
        Rig copy;
        expect(copy.engine.load_settings(data,n) && copy.engine.destination(2)->settings.pitch_lock==lock,
               "per-track lock did not survive the settings round trip");
    }
    Rig medium; medium.hum(Pitch::notes); medium.silence();
    medium.tone(100,[](int){return 220.;});
    medium.tone(130,[](int){return 220.*std::exp2(.81/12.);});
    expect(medium.get(Type::note_on).size()==1,"default lock lost a note on a sustained 81-cent drift");
    medium.tone(130,[](int){return 233.08188;}); medium.silence();
    expect(medium.get(Type::note_on).size()==2,"default lock swallowed a clean semitone");
    const u8 old[]={ 'M','T',1,2,10,0,2,1,48,0 };
    Rig r;
    expect(r.engine.load_settings(old,sizeof old) && r.engine.destination(2)->settings.pitch_lock==default_lock &&
           r.engine.destination(2)->settings.mode==Mode::hum,"version-one Hum settings did not migrate");
}
void hum_scales() {
    for (int scale=0;scale<scale_count;++scale) for (int root=0;root<12;++root) {
        for (int key=0;key<128;++key) {
            int best=-1;
            for (int n=0;n<128;++n) {
                if (!(scales[scale].mask & (1u<<((n+12-root)%12)))) continue;
                if (best<0 || std::abs(n-key)<=std::abs(best-key)) best=n;
            }
            expect(snap(key,root,scale)==best,"scale nearest note or tie");
        }
    }
    Rig r; r.hum(Pitch::notes); r.silence();
    Settings s=r.engine.destination(2)->settings;
    s.root=2; s.scale=1; // D major: F snaps up to F sharp
    expect(r.engine.configure(2,s),"set D major");
    r.tone(140,[](int){return 349.228;});
    r.tone(140,[](int){return 369.994;});
    s.root=0;
    expect(r.engine.configure(2,s),"change root mid-note");
    auto on=r.get(Type::note_on), off=r.get(Type::note_off);
    expect(on.size()==1 && off.size()==1 && on[0].key==66 && off[0].key==66 &&
           on[0].live && on[0].record,"scale snapped legato and matching release");
    s.root=11; s.scale=scale_count-1; r.engine.configure(2,s);
    u8 data[64]{};
    unsigned n=r.engine.save_settings(data,sizeof data);
    Rig copy;
    expect(copy.engine.load_settings(data,n) && copy.engine.destination(2)->settings.root==11 &&
           copy.engine.destination(2)->settings.scale==s.scale,"scale settings round trip");
}
void progression_glide() {
    Rig r; r.hum(Pitch::notes); r.silence();
    Settings s=r.engine.destination(2)->settings; s.harmony=2;
    expect(r.engine.configure(2,s),"set progression mode");
    r.tone(300,[](int i){return 220.*std::exp2(double(i)/19200.);});
    r.silence();
    expect(r.get(Type::note_on).size()==1 && r.get(Type::note_off).size()==1,"glide advanced the progression");
}
void intentional_octave() {
    Rig r; r.hum(Pitch::notes); r.silence();
    r.tone(470,[](int i){return i>=9000 && i<10000 ? 440. : i>=17500 ? 440. : 220.;});
    r.silence();
    auto notes=r.get(Type::note_on);
    expect(notes.size()==2 && notes[0].key==57 && notes[1].key==69,
           "brief octave excursion retriggered or a sustained octave was lost");
}
void off_target_hit() {
    Rig r; r.engine.activate(1); r.teach(0,36,0);
    auto knock=[&](double hz,double decay,double gain) {
        r.audio(72,[&](int i) {return gain*std::exp(-i/decay)*std::cos(i*2*pi*hz/44100.);});
        r.silence();
    };
    knock(224,175,.21); knock(199,255,.62);
    expect(r.get(Type::note_on).size()==2,"normal variations of a learned knock were lost");
    knock(210,55,.52);
    expect(r.get(Type::note_on).size()==2 && !r.get(Type::rejected).empty(),
           "short hard click matched a much longer learned knock");
}
}
int main() {
    int passed=0;
    const struct { const char* name; void (*test)(); } tests[]={
        {"onset and release",timing},{"vibrato",vibrato},{"glide",glide},
        {"rearticulation",articulation},{"linked same-pitch syllables",linked_syllables},
        {"sustained vowel with vibrato, tremolo and a click",sustained_vowel},
        {"record arm between same-pitch syllables and a pitch change",arm_between_syllables},{"ownership and monitor",routing},
        {"hit learning and rejection",hit_map},{"quiet input",quiet},
        {"indicator and silent listening",gate_and_indicator},{"settings round trip",settings_roundtrip},
        {"onset across a loop boundary",boundary},{"retrigger across an existing gate",overlapping_hit},
        {"harmonic voice",harmonic_voice},{"changing hum timbre",changing_hum_timbre},
        {"sustained octave and brief excursion",intentional_octave},{"hit decay discrimination",off_target_hit},
        {"held A, breath dip, legato semitone and release",held_phrase},{"editable pitch lock",lock_control},{"Hum scales and roots",hum_scales},{"one chord per sung attack",progression_glide},
        {"alternating tap rolls over a ringing background at 62.5 and 40 ms",ringing_roll}};
    for (const auto& test:tests) {
        try {test.test(); ++passed; std::printf("PASS %s\n",test.name);}
        catch (const std::exception& e) {std::fprintf(stderr,"FAIL %s: %s\n",test.name,e.what());return 1;}
    }
    std::printf("%d groups passed\n",passed);
}
