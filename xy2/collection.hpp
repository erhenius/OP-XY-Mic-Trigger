#pragma once
#include "capture.hpp"
#include "display.hpp"

namespace mic_triggers { namespace xy2 {
// These ports are local to the GUI processor. The native presenter owns the
// first two tabs. It stays parked on Mod while the third tab is selected.
struct NativeSidebar {
    void* context;
    int (*position)(void*);
    void (*scroll)(void*,int);
};
struct Gui {
    Panel* panel;
    void* context;
    bool (*preset)(void*, int& track);
    bool (*read)(void*, int track, View&, int& last_key, int& velocity);
    bool bends;
    unsigned owned_keys = 0;
    int sidebar_track = -1;
    // Stock's preset K1 uses two encoder counts per row in OS 1.2.1.
    static constexpr int row_step = 2;
    NativeSidebar native{};
    void (*click_edge)(void*) = nullptr;

    void sync_track(int track) {
        if (track == sidebar_track) return;
        panel->leave();
        pending_click_track = -1;
        sidebar_track = track;
        extra_scroll = 0;
    }
    int selected_track() {
        int track = -1;
        if (!preset(context, track)) track = -1;
        sync_track(track);
        return track;
    }
    bool sidebar_turn(int track, int delta) {
        if (!native.position || !native.scroll) return false;
        const int raw = native.position(native.context);
        if (raw < 0 || raw > row_step) return false;
        if (raw < row_step) extra_scroll = 0;
        const int position = raw + extra_scroll;
        const int limit = 2 * row_step;
        const int next = delta < -position ? 0 : delta > limit-position ? limit : position+delta;
        const int stock_position = next < row_step ? next : row_step;
        if (stock_position != raw) native.scroll(native.context,stock_position-raw);
        extra_scroll = next-stock_position;
        if (next == limit && panel->target() < 0) panel->enter(track,true);
        if (next < limit && panel->target() >= 0) {
            panel->leave();
            pending_click_track = -1;
        }
        return true;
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
        const bool menu_visible = !upstream_busy && track >= 0 && surface.ready(selected);
        if (menu_visible) {
            if (selected) {
                surface.rect(0,0,480,220,0xff000000);
                draw_panel(surface,*panel,v,key,velocity,bends,online);
            }
            surface.sidebar(selected);
        }
        if (online) draw_indicator(surface,v.indicator);
        return selected && menu_visible;
    }
private:
    int extra_scroll = 0;
    unsigned pending_click = 0;
    unsigned pressed_keys = 0;
    int pending_click_track = -1;
};
extern Capture* audio_capture;
extern Gui* gui;
}}
