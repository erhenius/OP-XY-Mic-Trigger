#pragma once
#include <opxy/types.hpp>
#include "../core/hit.hpp"

// Implemented beside Print Player's native manual-key audio sender.
extern "C" void mt_stock_preview(bool,opxy::u32,opxy::u32,opxy::u32) __asm__("mt_stock_preview");
namespace mic_triggers { namespace xy2 {
class LiveMonitor {
public:
    bool held(unsigned t,unsigned key) const {
        for (const auto& g:gates_) if (g.velocity && g.track==t && g.key==key) return true;
        return false;
    }
    void clear(unsigned t) {
        for (auto& g:gates_) if (g.track==t) g.velocity=0;
    }
    template<class Visit> void each(unsigned tracks,Visit visit) const {
        for (const auto& g:gates_) if (g.velocity && (tracks&(1u<<g.track))) visit(g.track,g.key,g.velocity);
    }
    template<class Send> void change(bool on,unsigned t,unsigned key,unsigned velocity,
                                     bool other_owner,Send send) {
        if (t>=8 || key>=128 || (on && (!velocity || velocity>127))) return;
        Voice* free=nullptr;
        for (auto& g:gates_) {
            if (!g.velocity) {free=&g; continue;}
            if (g.track!=t || g.key!=key) continue;
            if (!on) {g.velocity=0; if (!other_owner) send();}
            return;
        }
        if (on && free) {
            *free={opxy::u8(t),opxy::u8(key),opxy::u8(velocity)};
            if (!other_owner) send();
        }
    }
private:
    struct Voice { opxy::u8 track,key,velocity; };
    Voice gates_[slots+1]{};
};
inline void stock_preview(void*, bool on, unsigned track, unsigned key, unsigned velocity) {
    if (track < 8 && key < 128 && (!on || (velocity && velocity < 128)))
        mt_stock_preview(on,track,key,velocity);
}
}}
