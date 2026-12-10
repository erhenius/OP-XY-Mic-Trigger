#include "mic_triggers.hpp"
#include "harmony.hpp"

namespace mic_triggers {
namespace {
constexpr unsigned clean_pitch_score=65;
int bound_key(int n) { return n<0?0:n>127?127:n; }
int velocity(unsigned peak) {
    // Integer sqrt maps quieter attacks to musically usable velocities.
    unsigned n=peak*128, bit=1u<<22, root=0;
    while (bit) {
        if (n>=root+bit) { n-=root+bit; root=(root>>1)+bit; }
        else root >>= 1;
        bit >>= 2;
    }
    int result=int((root+8)/16);
    return result<1?1:result>127?127:result;
}
}
bool Engine::configure(int target, Settings s) {
    if (target<0 || target>=destinations || s.transpose < -48 || s.transpose > 48 ||
        s.harmony<single_note || s.harmony>progression || s.progression_index<0 || s.progression_index>=progression_count ||
        s.root<0 || s.root>=12 || s.scale<0 || s.scale>=scale_count ||
        s.pitch_lock<0 || s.pitch_lock>lock_steps) return false;
    const auto& old=dest_[target].settings;
    if (old.harmony==s.harmony && old.progression_index==s.progression_index && old.scale==s.scale && old.root==s.root && old.mode==s.mode && old.pitch==s.pitch && old.hear==s.hear && old.transpose==s.transpose) {
        if (owner_==target && s.pitch_lock!=old.pitch_lock) step_count_=0;
        dest_[target].settings.pitch_lock=s.pitch_lock;
        return true;
    }
    if (owner_==target) { close_all(); reset_input(); }
    dest_[target].settings=s;
    return true;
}
bool Engine::activate(int target) {
    if (target<0 || target>=destinations) return false;
    if (owner_==target) return true;
    disable();
    owner_=target;
    return true;
}
void Engine::disable() {
    input_lost();
    owner_=-1;
}
void Engine::input_lost() {
    close_all();
    reset_input();
}
void Engine::clear_project() {
    disable();
    for (auto& d : dest_) d=Destination{};
}
void Engine::close_all() {
    release(melody_,frame_);
    for (auto& v:drums_) release(v,frame_);
}
void Engine::reset_input() {
    tracker_.reset();
    gate_=collecting_=onset_record_=false;
    velocity_peak_=0;
    hit_envelope_={};
    articulation_={};
    noise_q8_=16*256;
    reset_pitch_votes();
    last_above_=last_voiced_=last_expression_=frame_;
    hit_flash_until_=frame_;
    suppress_hit_=false;
    cancel_learn();
}
void Engine::send(Type type,Frame at,int key,int vel,int cents,bool live,bool record) {
    emit_(context_,{type,at,available_,owner_,key,vel,cents,live,record});
}
void Engine::attack(Voice& voice,Frame at,int key,int vel,int cents) {
    voice.on=true;
    voice.live=dest_[owner_].settings.hear==Hear::live;
    voice.record=onset_record_ && recording_;
    voice.key=key;
    voice.cents=cents;
    send(Type::note_on,at,key,vel,cents,voice.live,voice.record);
}
void Engine::release(Voice& v,Frame at) {
    if (!v.on) return;
    send(Type::note_off,at,v.key,0,0,v.live,v.record);
    v={};
}
void Engine::split_recording(Voice& v) {
    if (!v.on || !v.record) return;
    send(Type::note_off,frame_,v.key,0,0,false,true);
    v.record=false;
}
void Engine::set_recording(bool enabled) {
    if (enabled && !recording_) recording_since_=frame_;
    if (!enabled && recording_) {
        split_recording(melody_);
        for (auto& v:drums_) split_recording(v);
        onset_record_=false;
    }
    recording_=enabled;
}
bool Engine::learn(unsigned slot) {
    if (owner_<0 || slot>=slots || dest_[owner_].settings.mode!=Mode::hit) return false;
    close_all();
    reset_input();
    learning_=int(slot);
    return true;
}
void Engine::suppress_control_click() {
    if (owner_<0 || dest_[owner_].settings.mode!=Mode::hit) return;
    // Cancel a transient already in the classifier when the physical switch
    // edge reaches the audio core. Existing drum gates finish normally.
    collecting_=false; gate_=false;
    click_at_=frame_; quiet_after_click_=0; suppress_hit_=true;
}
bool Engine::bind(unsigned key) {
    if (owner_<0 || !waiting_key_ || key>127) return false;
    Binding& b=dest_[owner_].bindings[learning_];
    b.sound=lesson_; b.key=u8(key); b.set=true;
    cancel_learn();
    return true;
}
void Engine::cancel_learn() {
    if (learning_>=0) collecting_=false;
    learning_=-1;
    waiting_key_=false;
}
bool Engine::assign_note(int target,unsigned slot,unsigned key) {
    if (target<0 || target>=destinations || slot>=slots || key>127) return false;
    auto& binding=dest_[target].bindings[slot];
    if (!binding.set) return false;
    binding.key=u8(key);
    return true;
}
void Engine::onset(Frame when,unsigned level) {
    began_=last_above_=last_voiced_=when;
    gate_=true;
    onset_record_=recording_;
    velocity_peak_=level;
    reset_pitch_votes();
    if (dest_[owner_].settings.mode==Mode::hum) articulation_={};
    if (dest_[owner_].settings.mode==Mode::hit && !waiting_key_) {
        hit_.start();
        collecting_=true;
    }
}
void Engine::reset_pitch_votes() {
    last_pitch_=jump_pitch_=step_key_=-1;
    jump_count_=step_count_=0;
    pitch_history_count_=0;
}
void Engine::hit_ready() {
    collecting_=false;
    const auto fp=hit_.finish();
    if (learning_>=0) {
        lesson_=fp; waiting_key_=true;
        send(Type::learned,began_,learning_,velocity(hit_.peak),0,false,false);
        return;
    }
    const int slot=match(dest_[owner_].bindings,fp);
    if (slot<0) { send(Type::rejected,began_,-1,0,0,false,false); return; }
    const int key=dest_[owner_].bindings[slot].key;
    for (auto& old:drums_) if (old.on && old.key==key) release(old,began_);
    auto& voice=drums_[slot];
    if (voice.on) release(voice,began_);
    attack(voice,began_,key,velocity(hit_.peak),0);
    voice.due=began_+2205; // a 50 ms default hit gate
    hit_flash_until_=available_+4410; // keep a brief hit visible to the screen refresh
}
int Engine::period_cents(i32 period) {
    // Full-rate Q12 periods, C2 (36) to C6 (84). Linear interpolation spans
    // just one semitone; its error is below one cent.
    static const i32 table[]={
        2761712,2606709,2460405,2322314,2191972,2068946,1952825,1843221,1739769,1642124,
        1549958,1462966,1380856,1303354,1230203,1161157,1095986,1034473,976413,921611,
        869885,821062,774979,731483,690428,651677,615101,580578,547993,517237,488206,
        460805,434942,410531,387490,365741,345214,325839,307551,290289,273997,258618,
        244103,230403,217471,205265,193745,182871,172607};
    if (period>=table[0]) return 3600;
    if (period<=table[48]) return 8400;
    unsigned lo=0, hi=48;
    while (hi-lo>1) {
        const unsigned mid=(lo+hi)/2;
        if (table[mid]>=period) lo=mid; else hi=mid;
    }
    const int span=table[lo]-table[hi];
    return 3600+int(lo)*100+((table[lo]-period)*100+span/2)/span;
}
void Engine::pitch_value(int cents,Frame evidence) {
    const Settings& settings=dest_[owner_].settings;
    if (settings.pitch==Pitch::notes && melody_.on) {
        const int raw=cents;
        if (pitch_history_count_>=2) {
            const int a=pitch_history_[0], b=pitch_history_[1];
            const int lo=a<b?a:b, hi=a>b?a:b;
            cents=cents<lo?lo:cents>hi?hi:cents;
        }
        pitch_history_[1]=pitch_history_[0]; pitch_history_[0]=raw;
        if (pitch_history_count_<2) ++pitch_history_count_;
    }
    const bool jump=last_pitch_>=0 && delta(cents,last_pitch_)>750;
    const bool uncertain_start=!melody_.on && tracker_.quality_score()>clean_pitch_score;
    if (jump || uncertain_start) {
        if (jump_pitch_>=0 && delta(cents,jump_pitch_)<80) ++jump_count_;
        else { jump_count_=1; jump_at_=evidence; }
        jump_pitch_=cents;
        if (jump_count_<2 || evidence-jump_at_<(jump?1764u:320u)) return;
    }
    jump_count_=0; jump_pitch_=-1; last_pitch_=cents;
    int key=bound_key((cents+50)/100+settings.transpose);
    if (settings.harmony==progression && melody_.on) return;
    const int scale=settings.harmony==sung_roots && !settings.scale ? 1 : settings.scale;
    if (scale && settings.harmony!=progression && settings.pitch==Pitch::notes) key=snap(key,settings.root,scale);
    const int absolute=cents+settings.transpose*100;
    const Frame half_window=PitchTracker::analysis_frames/2;
    Frame position=evidence>half_window ? evidence-half_window : 0;
    if (position<began_) position=began_;
    if (position>last_above_) position=last_above_;
    if (position<last_expression_) position=last_expression_;
    if (!melody_.on) {
        last_expression_=began_;
        attack(melody_,began_,key,velocity(velocity_peak_),settings.pitch==Pitch::bends?absolute-key*100:0);
        return;
    }
    if (settings.pitch==Pitch::bends) {
        const int bend=absolute-melody_.key*100;
        if (delta(bend,melody_.cents)>=2) {
            send(Type::bend,position,melody_.key,0,bend,melody_.live,melody_.record);
            melody_.cents=bend; last_expression_=position;
        }
        return;
    }
    // Measure against the sounding note. Even at full lock the centre of
    // either neighbouring semitone is always reachable without a new attack.
    // An ease-out curve gives small and medium knob moves a stronger hold.
    // Full lock still leaves room to reach a neighbouring semitone.
    const unsigned weight=unsigned(settings.pitch_lock*(2*lock_steps-settings.pitch_lock));
    const unsigned switch_cents=50+(44*weight+200)/400;
    if (key==melody_.key || delta(absolute,melody_.key*100)<switch_cents) {
        step_count_=0;
        return;
    }
    if (key!=step_key_ || !step_count_) { step_key_=key; step_count_=1; step_at_=position; return; }
    const unsigned settle_frames=265+(2646*weight+200)/400; // 6..66 ms
    if (position-step_at_>=settle_frames) {
        release(melody_,step_at_);
        onset_record_=recording_;
        attack(melody_,step_at_,key,velocity(velocity_peak_),0);
        articulation_={};
        last_expression_=step_at_; step_count_=0;
    }
}
void Engine::pitch_ready(Frame end) {
    if (!gate_) return;
    if (articulation_.attack_at && end-articulation_.attack_at>3528) articulation_={}; // 80 ms
    const int period=tracker_.period();
    if (!period) {
        jump_count_=step_count_=0; jump_pitch_=-1;
        const unsigned unvoiced=dest_[owner_].settings.pitch==Pitch::notes ? 3969 : 2646;
        if (melody_.on && end-last_voiced_>=unvoiced) {
            const Frame at=last_expression_>last_voiced_?last_expression_:last_voiced_;
            release(melody_,at);
            gate_=false;
        }
        return;
    }
    const Frame evidence=end-tracker_.snapshot_age();
    if (evidence>last_above_+64) return;
    const unsigned two_cycles=unsigned(period)/2048;
    if (evidence<=began_ || evidence-began_<two_cycles) return;
    last_voiced_=evidence;
    if (articulation_.attack_at) {
        // The pitch search can still be reporting the preceding vowel. Wait
        // for a clean window on the new one before letting go of the old note.
        const unsigned needed=two_cycles>PitchTracker::analysis_frames ? two_cycles : PitchTracker::analysis_frames;
        if (evidence<articulation_.attack_at+needed || tracker_.quality_score()>clean_pitch_score) return;
        const Frame finish=articulation_.closure_at>last_expression_ ? articulation_.closure_at : last_expression_;
        release(melody_,finish);
        began_=articulation_.attack_at>finish ? articulation_.attack_at : finish;
        onset_record_=recording_ && articulation_.attack_at>=recording_since_;
        velocity_peak_=articulation_.attack_peak;
        articulation_={};
        reset_pitch_votes();
    }
    pitch_value(period_cents(period),evidence);
}
void Engine::HumArticulation::push(i32 sample,unsigned level,unsigned noise,Frame when) {
    if (attack_at) {
        if (level>attack_peak) attack_peak=level;
        return;
    }
    // Measure loudness and upper harmonic content over the same short window.
    // Discard the largest single edge so a click or a missing sample cannot
    // supply all the evidence for a consonant.
    const unsigned slope=delta(sample,previous_sample);
    previous_sample=sample;
    level_sum+=level;
    slope_sum+=slope;
    if (slope>largest_slope) largest_slope=slope;
    if (level>window_peak) window_peak=level;
    if (++count<window) return;
    const unsigned average=level_sum/window, peak=window_peak;
    const unsigned mean_slope=(slope_sum-largest_slope)/window;
    const unsigned brightness=mean_slope*256/(average+1);
    count=level_sum=slope_sum=largest_slope=window_peak=0;
    const Frame start=when+1-window;

    // A voiced 'b' loses upper harmonics behind the closed lips. A more
    // percussive 'b' can instead add a short burst at the opening.
    const unsigned voice_floor=noise*3+16+vowel_level/32;
    const bool dark=average>voice_floor && brightness*3+4<vowel_brightness*2;
    const bool burst=mean_slope>noise*3+8 && average>voice_floor/2 &&
                     brightness>vowel_brightness+vowel_brightness/2+6;
    const bool dip=average*5<vowel_level*3 || (dark && average*5<vowel_level*4);
    if (quiet_windows>=2) {
        const bool rising=average>previous_level+vowel_level/7;
        const bool opens=average>lowest_level+lowest_level/2 && average>vowel_level/4;
        // A soft consonant may have no burst. Accept a fast attack out of a
        // deep, audible closure as well. A plain dropout is bridged as before.
        const bool voiced_attack=fast_closure && lowest_level>voice_floor && lowest_level*3<vowel_level &&
                                 average>previous_level+vowel_level/3;
        if (opens && rising && (consonant || burst || voiced_attack)) {
            attack_at=start;
            attack_peak=peak;
            return;
        }
    }
    if (dip && quiet_windows<16) {
        if (!quiet_windows) {
            closure_at=start;
            lowest_level=average;
            consonant=fast_closure=false;
        }
        ++quiet_windows;
        if (average<lowest_level) lowest_level=average;
        consonant=consonant || dark || (quiet_windows>=2 && burst);
        fast_closure=fast_closure || previous_level>average+vowel_level/3;
    } else {
        // A sustained change in level becomes the new vowel reference.
        if (!vowel_level || quiet_windows==16) {
            vowel_level=average;
            vowel_brightness=brightness;
        } else {
            vowel_level=(3*vowel_level+average+2)/4;
            vowel_brightness=(3*vowel_brightness+brightness+2)/4;
        }
        quiet_windows=0;
    }
    previous_level=average;
}
void Engine::sample(i32 value, Frame when) {
    const unsigned level=delta(value,0);
    const unsigned floor=unsigned(noise_q8_>>8);
    const unsigned high=floor*5+96, low=floor*2+32;
    const bool is_hit=dest_[owner_].settings.mode==Mode::hit;
    const bool new_attack=is_hit && hit_envelope_.push(level,high);
    if (is_hit && suppress_hit_) {
        quiet_after_click_=level<high ? quiet_after_click_+1 : 0;
        const Frame age=when-click_at_;
        if (age<1588 || (quiet_after_click_<88 && age<3308)) return;
        suppress_hit_=false;
        if (quiet_after_click_<88) {
            // A long chassis ring needs to decay before it can count as a new attack.
            gate_=true; began_=last_above_=when;
            return;
        }
    }
    if (gate_ && new_attack && !collecting_ && !waiting_key_ && when-began_>=1103)
        onset(when,level);
    if (!gate_) {
        if (!collecting_ && level>=high) onset(when,level);
        else if (level<high) noise_q8_+=(i32(level*256)-noise_q8_)>>11;
    }
    if (gate_) {
        if (!is_hit && melody_.on) articulation_.push(value,level,floor,when);
        if (level>=low) last_above_=when;
        if (level>velocity_peak_) velocity_peak_=level;
        // Bridge a brief level dip. Sustained silence ends the voice at the
        // last audible sample, even if a candidate attack never voiced.
        const bool held_note=melody_.on && dest_[owner_].settings.pitch==Pitch::notes;
        const unsigned quiet=is_hit?265:held_note?1985:794;
        if (when-last_above_>=quiet && (!is_hit || when-began_>=1103)) {
            if (!is_hit) release(melody_,last_above_+1);
            gate_=false;
        }
    }
    if (collecting_) {
        hit_.push(value);
        if (hit_.count==HitWindow::frames) hit_ready();
    }
}
void Engine::process(const i32* stereo) {
    available_=frame_+block_frames;
    if (owner_>=0) {
        const bool hum=dest_[owner_].settings.mode==Mode::hum;
        for (unsigned i=0;i<block_frames;++i) {
            const i32 l=stereo[2*i]>>16, r=stereo[2*i+1]>>16;
            sample(delta(l,0)>=delta(r,0)?l:r,frame_+i);
        }
        if (hum) {
            tracker_.push_block(stereo);
            if (tracker_.advance(true)) pitch_ready(available_);
        } else {
            for (auto& voice:drums_) {
                const bool possible_retrigger=collecting_ && began_<voice.due;
                if (voice.on && voice.due<=available_ && !possible_retrigger) release(voice,voice.due);
            }
        }
    }
    frame_=available_;
}
}
