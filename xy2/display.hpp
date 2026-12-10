#pragma once
#include "panel.hpp"

namespace mic_triggers { namespace xy2 {
inline void number(char (&s)[8], int n) {
    unsigned value = unsigned(n < 0 ? -n : n), len = 0;
    do { s[len++] = char('0' + value % 10); value /= 10; } while (value && len < 6);
    if (n < 0) s[len++] = '-';
    for (unsigned i=0; i<len/2; ++i) { char t = s[i]; s[i] = s[len-1-i]; s[len-1-i] = t; }
    s[len] = 0;
}
inline void name_note(char (&s)[8], int n) {
    static const char* const names[] = {"C","Db","D","Eb","E","F","Gb","G","Ab","A","Bb","B"};
    if (n < 0 || n > 127) { s[0]='-'; s[1]=0; return; }
    const char* name = names[n%12]; unsigned i=0;
    while (*name) s[i++] = *name++;
    char octave[8]; number(octave, n/12-1);
    for (unsigned j=0; octave[j]; ++j) s[i++]=octave[j];
    s[i]=0;
}
template<class Surface>
void draw_panel(Surface& p, const Panel& menu, const View& v, int last_key, int velocity,
                bool bends, bool online) {
    const int focus = !online ? -1 : menu.map() ? menu.slot() : menu.row();
    const int offset=online && !menu.map() && focus>6 ? focus-6 : 0;
    p.begin_rows(focus-offset);
    auto setting=[&](int i,const char* label,const char* value) {
        if (i>=offset && i-offset<7) p.row(i-offset,label,value);
    };
    if (!online) {
        p.row(0,"connecting to mic","");
        p.end_rows();
        return;
    }
    const bool hum=v.settings.mode==Mode::hum;
    const bool armed=v.owner==menu.target();
    char value[8];
    if (menu.map() && !hum) {
        char label[]="sound 1";
        for (unsigned i=0;i<slots;++i) {
            label[6]=char('1'+i);
            name_note(value,v.keys[i]);
            p.row(i,label,v.learned[i]?value:"empty");
        }
        const char* hint = !armed ? "turn active on" :
            v.lesson==Lesson::settling ? "getting ready" :
            v.lesson==Lesson::sound ? "make the sound" :
            v.lesson==Lesson::key ? "press a note to bind" : "click K3 to learn";
        p.row(8,hint,"K2 back");
        p.end_rows();
        return;
    }
    setting(0,"active",armed?"on":"off");
    setting(1,"mode",hum?"Hum":"Hit");
    if (hum) {
        if (bends) setting(2,"pitch",v.settings.pitch==Pitch::bends?"bends":"notes");
        else {
            number(value,v.settings.pitch_lock*5);
            unsigned end=0;
            while (value[end]) ++end;
            value[end++]='%'; value[end]=0;
            setting(2,"pitch lock",value);
        }
        number(value,v.settings.transpose);
        setting(3,"transpose",value);
    } else setting(2,"sound map","open");
    if (hum) {
        const int mode=v.settings.harmony;
        const Progression& preset=progressions[v.settings.progression_index];
        const int scale=mode==progression?preset.scale:(mode==sung_roots && !v.settings.scale?1:v.settings.scale);
        setting(5,mode==progression?"preset scale":"scale",scales[scale].name);
        setting(7,"harmony",mode==progression?"Progression":mode==sung_roots?"Sung roots":"Single");
        if (mode==progression) setting(8,"progression",preset.name);
        setting(6,"root",root_names[v.settings.root]);
    }
    const int hear_row=hum?4:3;
    setting(hear_row,"hear",v.settings.hear==Hear::live?"live":"next pass");
    if (armed) {
        name_note(value,last_key);
        if (hum) {
            char summary[16]{}, vel[8];
            unsigned i=0;
            while (value[i]) { summary[i]=value[i]; ++i; }
            if (velocity>0 && velocity<=127) {
                summary[i++]='/';
                number(vel,velocity);
                for (unsigned j=0;vel[j];++j) summary[i++]=vel[j];
            }
            p.row(7,"note / velocity",summary);
        } else p.row(6,"last hit",value);
        if (!hum && velocity>0 && velocity<=127) {
            number(value,velocity);
            p.row(7,"velocity",value);
        }
        const char* status=v.write_failed?"note not saved":v.note_saved?"note saved":
            !v.input_seen?"waiting for mic":v.waiting_first?(hum?"waiting for first note":"waiting for first hit"):v.record_ready?"record armed":
            v.playing?"playing / record off":"mic input";
        p.row(8,status,"");
    }
    p.end_rows();
}
}}
