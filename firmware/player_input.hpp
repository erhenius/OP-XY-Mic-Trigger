#pragma once
#include <stock.hpp>

namespace mic_triggers { namespace firmware {

// GUI side, stock OS 1.2.1. Use the same live input entry points as keyboard
// notes. Stock owns player selection, bypass, scheduling and instrument output.
class PlayerInput {
public:
    bool deliver(bool on, unsigned track, unsigned key, unsigned velocity, bool hit = false) {
        using namespace opxy::platform;
        if (track >= 8 || key >= 128 || (on && (!velocity || velocity > 127))) return true;

        const unsigned project = word(0x840a0524);
        const unsigned generation = word(0x840a0538);
        if (project != project_ || generation != generation_ || word(0x840a0528)) {
            __builtin_memset(held_, 0, sizeof held_);
            __builtin_memset(player_gates_, 0, sizeof player_gates_);
            project_ = project;
            generation_ = generation;
        }
        if (!project || word(0x840a0528)) return true;

        unsigned& gates = held_[track][key / 32];
        unsigned& routed = player_gates_[track][key / 32];
        const unsigned mask = 1u << (key % 32);
        if (!on) {
            if (!(gates & mask)) return false;
            const unsigned flags = (routed & mask) ? player_flag : 0;
            gates &= ~mask;
            routed &= ~mask;
            stock<void(unsigned,unsigned,unsigned,unsigned,unsigned,const void*)>(0x8d595420)(
                controller, track, key, source, flags, nullptr);
            return true;
        }
        if (gates & mask) return true;
        // The per-track player object table is shared by stock and SDK players.
        // A Hit is a mapped performance key even on a track without a player.
        // Stock prepares per-key pad data before sending its gate (8d595b50).
        if (!hit && (!word(0x84efc768 + 4 * track) || !stock<unsigned(unsigned)>(0x8d586150)(track)))
            return false;
        // Leave the same headroom for stock notes as the SDK track controller.
        if (word(controller + 0x3048) >= 32) return true;
        // Normal performance-key routing in OS 1.2.1 (8d594316..8d59434a).
        // Bit 0 would record another note. Mic Triggers already records the root.
        unsigned flags = 0;
        if (stock<unsigned(unsigned)>(0x8d57f29c)(track)) {
            flags |= player_flag;
            routed |= mask;
        }
        if (stock<unsigned(unsigned)>(0x8d57f260)(track)) flags |= 8;
        const auto now = stock<__UINT64_TYPE__(unsigned)>(0x8d59357c)(controller);
        gates |= mask;
        // Stock loads -1 into both gate arguments for a held key at 8d594350.
        stock<void(unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,
                   unsigned,unsigned,unsigned,unsigned,const void*)>(0x8d595738)(
            controller,track,key,held_key,held_key,velocity,0,source,unsigned(now),unsigned(now >> 32),flags,nullptr);
        return true;
    }
private:
    static constexpr unsigned controller = 0x860c6adc, source = 1;
    static constexpr unsigned held_key = ~0u, player_flag = 2;
    unsigned player_gates_[8][4]{}; // bit 1 used at attack, needed to match stock's key-up
    unsigned project_ = 0, generation_ = 0;
    unsigned held_[8][4]{};
};
}}
