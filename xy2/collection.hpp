#pragma once
#include "capture.hpp"
#include "display.hpp"

namespace mic_triggers { namespace xy2 {
// These ports are local to the GUI processor. The native presenter owns the
// first two tabs. It stays parked on Mod while the third tab is selected.
struct Gui {
    Panel* panel;
    void* context;
    bool (*preset)(void*, int& track);
    bool (*read)(void*, int track, View&, int& last_key, int& velocity);
    bool bends;
    unsigned owned_keys = 0;
    int sidebar_track = -1;
    bool on_mod = false;
    void (*click_edge)(void*) = nullptr;

    void sync_track(int track) {
        if (track == sidebar_track) return;
        panel->leave();
        pending_click_track = -1;
        sidebar_track = track;
        on_mod = false;
    }
    int selected_track() {
        int track = -1;
        if (!preset(context, track)) track = -1;
        sync_track(track);
        return track;
    }
    bool sidebar_turn(int track, int delta) {
        if (!delta) return panel->target() >= 0;
        if (panel->target() >= 0) {
            if (delta > 0) return true;
            panel->leave();
            pending_click_track = -1;
            on_mod = delta == -1;
            return on_mod; // one detent reveals Mod, any remainder reaches stock Settings
        }
        if (delta < 0) {
            on_mod = false;
            return false;
        }
        if (on_mod || delta > 1) panel->enter(track,true);
        on_mod = true;
        return false; // keep the native presenter parked on Mod beneath Mic
    }
    bool key(unsigned index, bool down, bool upstream_busy) {
        if (index>=50 && index<=52) {
            const unsigned bit=1u<<(4+index-50);
            if (bool(pressed_keys & bit)!=down) {
                if (down) pressed_keys|=bit; else pressed_keys&=~bit;
                if (click_edge) click_edge(context);
            }
            return false; // Record, Play and Stop always go through stock
        }
        if (index < 10 || index > 13) return false;
        const unsigned bit = 1u << (index-10);
        if ((index==12 || index==13) && bool(pressed_keys & bit)!=down) {
            if (down) pressed_keys|=bit; else pressed_keys&=~bit;
            if (click_edge) click_edge(context);
        }
        if (owned_keys & bit) {
            if (!down) {
                owned_keys &= ~bit;
                const int track=selected_track();
                if (!upstream_busy && track>=0 && panel->target()==track &&
                        pending_click_track==track && pending_click==index) {
                    View v; int key=-1, velocity=0;
                    if (read(context,track,v,key,velocity)) panel->click(index-10,v);
                }
                if (pending_click==index) pending_click_track=-1;
            }
            return true;
        }
        if (upstream_busy || !down) return false;
        const int track = selected_track();
        if (track < 0 || panel->target() < 0) return false;
        View v; int key = -1, velocity = 0;
        if (index==12 || index==13) { pending_click=index; pending_click_track=track; }
        else if (read(context,track,v,key,velocity)) panel->click(index-10,v);
        owned_keys |= bit;
        return true;
    }
    bool turn(unsigned knob, int delta, bool upstream_busy) {
        if (upstream_busy || knob >= 4) return false;
        const int track = selected_track();
        if (track < 0) return false;
        if (knob == 0) return sidebar_turn(track,delta);
        if (panel->target() < 0) return false;
        if (delta) pending_click_track=-1;
        View v; int key = -1, velocity = 0;
        if (read(context,track,v,key,velocity)) panel->turn(knob,delta,v,bends);
        return true;
    }
    bool bind_key(unsigned track, unsigned note, bool physical) {
        if (!physical || selected_track() != int(track) || panel->target() < 0) return false;
        View v; int key = -1, velocity = 0;
        return read(context,int(track),v,key,velocity) && panel->keyboard(note,true,v);
    }
    template<class Surface> bool draw(Surface& surface, bool upstream_busy) {
        const int track = selected_track();
        View v; int key = -1, velocity = 0;
        const bool online = read(context,track,v,key,velocity);
        const bool selected = !upstream_busy && track >= 0 && panel->target() >= 0;
        if (!upstream_busy && track >= 0) draw_sidebar(surface,selected);
        if (selected) draw_panel(surface,*panel,v,key,velocity,bends,online);
        if (online) draw_indicator(surface,v.indicator);
        return selected;
    }
private:
    unsigned pending_click = 0;
    unsigned pressed_keys = 0;
    int pending_click_track = -1;
};
extern Capture* audio_capture;
extern Gui* gui;
}}
