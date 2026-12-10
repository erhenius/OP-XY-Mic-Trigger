#include "mic_triggers.hpp"
#include "harmony.hpp"

namespace mic_triggers {
namespace {
constexpr unsigned header_size=6;
u8 flags(const Settings& s) {
    const unsigned lock=s.pitch_lock==default_lock ? 0 : unsigned(s.pitch_lock+1);
    return u8((s.mode==Mode::hum?1:0) | (s.pitch==Pitch::bends?2:0) |
              (s.hear==Hear::next_pass?4:0) | (lock<<3));
}
unsigned mask_for(const Destination& d) {
    unsigned mask=0;
    for (unsigned i=0;i<slots;++i) if (d.bindings[i].set) mask|=1u<<i;
    return mask;
}
unsigned count_bits(unsigned mask) {
    unsigned n=0;
    for (;mask;mask&=mask-1) ++n;
    return n;
}
bool visit(const u8* in,unsigned size,Destination* dest) {
    unsigned pos=header_size, seen=0;
    while (pos<size) {
        if (size-pos<4) return false;
        const unsigned id=in[pos++], f=in[pos++], transpose=in[pos++], mask=in[pos++];
        const unsigned lock=f>>3;
        if (id>=unsigned(destinations) || (seen&(1u<<id)) || (in[2]==1 && lock) ||
            lock>unsigned(lock_steps+1) || transpose>96 ||
            size-pos<9*count_bits(mask)) return false;
        unsigned scale=0, root=0;
        if (in[2]>=3) {
            if (size-pos<2+9*count_bits(mask)) return false;
            scale=in[pos++]; root=in[pos++];
            if (scale>=scale_count || root>=12) return false;
        }
        unsigned harmony=0, preset=0;
        if (in[2]==4) {
            if (size-pos<1+9*count_bits(mask)) return false;
            const unsigned flags=in[pos++];
            harmony=flags&3; preset=flags>>2;
            if (harmony>progression || preset>=progression_count) return false;
        }
        seen|=1u<<id;
        if (dest) {
            auto& s=dest[id].settings;
            s.mode=(f&1)?Mode::hum:Mode::hit; s.pitch=(f&2)?Pitch::bends:Pitch::notes;
            s.hear=(f&4)?Hear::next_pass:Hear::live; s.transpose=int(transpose)-48;
            s.harmony=int(harmony); s.progression_index=int(preset);
            s.scale=int(scale); s.root=int(root);
            s.pitch_lock=lock ? int(lock-1) : default_lock;
        }
        for (unsigned slot=0;slot<slots;++slot) {
            if (!(mask&(1u<<slot))) continue;
            const unsigned key=in[pos++];
            if (key>127) return false;
            unsigned band_sum=0,time_sum=0;
            for (unsigned j=0;j<4;++j) { band_sum+=in[pos+j]; time_sum+=in[pos+4+j]; }
            // Quantizing four proportions loses at most three units from their sum.
            if (band_sum<252 || band_sum>255 || time_sum<252 || time_sum>255) return false;
            if (dest) {
                auto& b=dest[id].bindings[slot]; b.key=u8(key); b.set=true;
                for (unsigned j=0;j<4;++j) { b.sound.band[j]=in[pos+j]; b.sound.envelope[j]=in[pos+4+j]; }
            }
            pos+=8;
        }
    }
    return true;
}
}
// Compact versioned configuration. Only non-default destinations and trained slots occupy bytes.
unsigned Engine::save_settings(u8* out,unsigned capacity) const {
    unsigned need=header_size;
    bool chords=false;
    for (const auto& d:dest_) if (d.settings.harmony || d.settings.progression_index) chords=true;
    bool extended=chords;
    for (const auto& d:dest_) if (d.settings.scale || d.settings.root) extended=true;
    for (const auto& d:dest_) {
        const unsigned mask=mask_for(d);
        if (flags(d.settings) || d.settings.transpose || mask || d.settings.harmony || d.settings.progression_index || d.settings.scale || d.settings.root) need+=(chords?7:extended?6:4)+9*count_bits(mask);
    }
    if (!out || capacity<need) return 0;
    unsigned pos=0;
    out[pos++]='M'; out[pos++]='T'; out[pos++]=chords?4:extended?3:2; out[pos++]=owner_<0?255:u8(owner_);
    out[pos++]=u8(need&255); out[pos++]=u8(need>>8);
    for (int id=0;id<destinations;++id) {
        const auto& d=dest_[id];
        const unsigned mask=mask_for(d);
        if (!mask && !flags(d.settings) && !d.settings.transpose && !d.settings.harmony && !d.settings.progression_index && !d.settings.scale && !d.settings.root) continue;
        out[pos++]=u8(id); out[pos++]=flags(d.settings); out[pos++]=u8(d.settings.transpose+48); out[pos++]=u8(mask);
        if (extended) { out[pos++]=u8(d.settings.scale); out[pos++]=u8(d.settings.root); }
        if (chords) out[pos++]=u8(d.settings.harmony | (d.settings.progression_index<<2));
        for (const auto& b:d.bindings) if (b.set) {
            out[pos++]=b.key;
            for (auto v:b.sound.band) out[pos++]=v;
            for (auto v:b.sound.envelope) out[pos++]=v;
        }
    }
    return pos;
}
bool Engine::load_settings(const u8* in,unsigned size) {
    if (!in || size<header_size || in[0]!='M' || in[1]!='T' || (in[2]!=1 && in[2]!=2 && in[2]!=3 && in[2]!=4) ||
        (in[3]!=255 && in[3]>=destinations) || size!=(unsigned(in[4])|(unsigned(in[5])<<8)) ||
        !visit(in,size,nullptr)) return false;
    disable();
    recording_=false;
    for (auto& d:dest_) d=Destination{};
    visit(in,size,dest_);
    if (in[3]!=255) activate(in[3]);
    return true;
}
}
