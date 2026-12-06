#pragma once
#include "panel.hpp"
#include "menu_font.hpp"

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
namespace menu_ink {
constexpr u32 background=0xff000000, white=0xfff7f5f5, focus=0xff2f2f37, dim=0xffa4a4ab;
}

// Match the preset presenter's three columns on the 480 x 220 display.
template<class Surface>
void tab_outline(Surface& p, int top, u32 ink) {
    p.span(1,104,top,ink); p.span(1,104,top+19,ink);
    p.rect(0,top+1,1,18,ink); p.rect(105,top+1,1,18,ink);
}
template<class Surface>
void draw_sidebar(Surface& p, bool selected) {
    p.rect(0,56,106,20,menu_ink::background);
    if (selected) {
        // Stock remains parked on Mod. Only its focus border needs covering.
        // Leave the native tab labels and the rest of the sidebar intact.
        p.rect(0,35,106,2,menu_ink::background);
        p.rect(0,54,106,2,menu_ink::background);
        p.rect(0,37,2,17,menu_ink::background);
        p.rect(103,37,3,17,menu_ink::background);
        tab_outline(p,56,menu_ink::white);
    }
    menu_font::text(p,5,70,"MicTrig",menu_ink::white);
}

template<class Surface>
void focus_box(Surface& p, int x, int y, int width, u32 ink) {
    p.span(x+2,x+width-3,y,ink);
    p.rect(x,y+1,width,18,ink);
    p.span(x+2,x+width-3,y+19,ink);
}
template<class Surface>
void setting_row(Surface& p, int row, const char* name, const char* value, bool selected) {
    const int top=16+20*row;
    if (selected) {
        focus_box(p,115,top,170,menu_ink::focus);
        focus_box(p,295,top,180,menu_ink::white);
    }
    menu_font::text(p,120,top+14,name,menu_ink::white,selected ? menu_ink::focus : menu_ink::background);
    menu_font::text(p,300,top+14,value,selected ? menu_ink::background : menu_ink::white,
                    selected ? menu_ink::white : menu_ink::background);
}

template<class Surface>
void draw_panel(Surface& p, const Panel& menu, const View& v, int last_key, int velocity,
                bool bends, bool online) {
    p.rect(114,0,366,220,menu_ink::background);
    if (!online) {
        menu_font::text(p,120,31,"connecting to mic",menu_ink::dim);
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
            setting_row(p,int(i),label,v.learned[i]?value:"empty",int(i)==menu.slot());
        }
        const char* hint = !armed ? "turn active on to learn" :
            v.lesson==Lesson::settling ? "getting ready" :
            v.lesson==Lesson::sound ? "make the sound" :
            v.lesson==Lesson::key ? "press the note to bind" : "click K3 to learn";
        menu_font::text(p,120,196,hint,menu_ink::dim);
        menu_font::text(p,360,196,"K2 back",menu_ink::dim);
        return;
    }
    setting_row(p,0,"active",armed?"on":"off",menu.row()==0);
    setting_row(p,1,"mode",hum?"Hum":"Hit",menu.row()==1);
    if (hum) {
        if (bends) setting_row(p,2,"pitch",v.settings.pitch==Pitch::bends?"bends":"notes",menu.row()==2);
        else {
            number(value,v.settings.pitch_lock*5);
            unsigned end=0;
            while (value[end]) ++end;
            value[end++]='%'; value[end]=0;
            setting_row(p,2,"pitch lock",value,menu.row()==2);
        }
        number(value,v.settings.transpose);
        setting_row(p,3,"transpose",value,menu.row()==3);
    } else setting_row(p,2,"sound map","open",menu.row()==2);
    const int hear_row=Panel::rows(v)-1;
    setting_row(p,hear_row,"hear",v.settings.hear==Hear::live?"live":"next pass",menu.row()==hear_row);
    if (!armed) return;
    menu_font::text(p,120,151,hum?"input pitch":"last hit",menu_ink::dim);
    name_note(value,last_key);
    menu_font::text(p,300,151,value,menu_ink::white);
    if (velocity>0 && velocity<=127) {
        menu_font::text(p,120,171,"velocity",menu_ink::dim);
        number(value,velocity);
        menu_font::text(p,300,171,value,menu_ink::white);
    }
    const char* status=v.write_failed?"note not saved":v.note_saved?"note saved":
        !v.input_seen?"waiting for mic":v.waiting_first?(hum?"waiting for first note":"waiting for first hit"):v.record_ready?"record armed":
        v.playing?"playing / record off":"mic input";
    menu_font::text(p,120,201,status,menu_ink::dim);
}
}}
