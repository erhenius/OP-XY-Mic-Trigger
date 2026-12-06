// PitchTracker from kristapskristaps/xy-machines, autotune-v0.2.2 (MIT).
// The completion flag, snapshot end time and namespace are local adaptations.
#pragma once
#include <opxy/audio.hpp>
#include <opxy/q15.hpp>
#include <opxy/q31.hpp>

namespace mic_triggers {
using opxy::i16;
using opxy::i32;
using opxy::u32;
using opxy::block_frames;
namespace q15 = opxy::q15;
namespace q31 = opxy::q31;

// Run a decimated YIN difference search in small, fixed pieces across audio
// blocks. Pick the first confident trough to avoid favoring octave multiples.
class PitchTracker {
    static constexpr u32 window = 96, minimum_lag = 6, maximum_lag = 81;
    static constexpr u32 snapshot_size = window + maximum_lag;
    static constexpr u32 ring_mask = 255, lags_per_block = 6;
    static constexpr u32 decimation = 8, points_per_block = block_frames / decimation;
    static constexpr u32 range_mask = (ring_mask + 1) / points_per_block - 1;
    static_assert(snapshot_size % points_per_block == 1, "Snapshot has one leading point and whole blocks");

    // Each difference fits in i16, and the window's total fits in u32.
    static u32 squared_distance(const i16* left, const i16* right) {
        u32 total = 0;
        for (u32 i = 0; i < window; ++i) {
            const i32 delta = static_cast<i32>(left[i]) - right[i];
            total += static_cast<u32>(q15::product(delta, delta));
        }
        return total;
    }

    struct Range {
        i32 low, high;
        void include(i32 minimum, i32 maximum) {
            if (minimum < low) low = minimum;
            if (maximum > high) high = maximum;
        }
    };
    struct StereoRange { Range left, right; };

    i32 left_[ring_mask + 1], right_[ring_mask + 1];
    StereoRange ranges_[range_mask + 1];
    alignas(4) i16 snapshot_[snapshot_size + 1], shifted_snapshot_[snapshot_size + 1];
    i32 period_, candidate_;
    u32 candidate_score_, first_lag_;
    u32 snapshot_end_, samples_;
    u32 position_, filled_, lag_;
    u32 difference_sum_, previous_sum_, older_sum_;
    i32 previous_difference_, older_difference_;

    void normalize(const i32* channel, u32 output, u32 count, i32 center, u32 shift, i32 gain) {
        for (u32 i = 0; i < count; ++i) {
            const i32 centered = (channel[i] - center) >> shift;
            const i16 sample = static_cast<i16>(q15::product(centered, gain) >> 8);
            snapshot_[output + i] = shifted_snapshot_[output + i + 1] = sample;
        }
    }

    __attribute__((noinline)) bool snapshot() {
        if (filled_ < snapshot_size) return false;
        const u32 first = position_ - snapshot_size;
        const i32 left = left_[first & ring_mask], right = right_[first & ring_mask];
        StereoRange bounds = {{left, left}, {right, right}};
        const u32 first_block = (first + 1) / points_per_block;
        for (u32 i = 0; i < snapshot_size / points_per_block; ++i) {
            const StereoRange& range = ranges_[(first_block + i) & range_mask];
            bounds.left.include(range.left.low, range.left.high);
            bounds.right.include(range.right.low, range.right.high);
        }
        const i32 left_range = bounds.left.high - bounds.left.low;
        const i32 right_range = bounds.right.high - bounds.right.low;
        const bool use_left = left_range >= right_range;
        const i32 range = use_left ? left_range : right_range;
        // Aux mixer headroom makes the scratch signal much quieter than full-scale Q31.
        if (range < 1024) return false;
        const i32* channel = use_left ? left_ : right_;
        const Range& chosen = use_left ? bounds.left : bounds.right;
        const i32 center = (chosen.high + chosen.low) / 2;
        u32 shift = 0;
        while ((range >> shift) > 4095) ++shift;
        const i32 gain = (511 << 8) / (((range >> shift) + 1) / 2);
        // Both alignments let the distance loop read two adjacent samples at a time.
        // The range check and normalization keep both multiply operands within i16.
        const u32 start = first & ring_mask;
        const u32 contiguous = ring_mask + 1 - start;
        const u32 count = contiguous < snapshot_size ? contiguous : snapshot_size;
        normalize(channel + start, 0, count, center, shift, gain);
        normalize(channel, count, snapshot_size - count, center, shift, gain);
        return true;
    }

    bool confident(u32 threshold, u32& score) const {
        // Evaluate normalized YIN scores only at raw local minima. Compare the
        // same truncated quotients by multiplication where the divisor is nonzero.
        const u32 average = previous_sum_ / (lag_ - 1);
        const u32 numerator = (static_cast<u32>(previous_difference_) >> 5) << 10;
        if (!average || numerator >= threshold * average) return false;
        const u32 older_average = older_sum_ / (lag_ - 2);
        const u32 older_numerator = (static_cast<u32>(older_difference_) >> 5) << 10;
        score = numerator / average;
        return !older_average || score * older_average <= older_numerator;
    }

    static i32 refined_period(u32 lag, i32 before, i32 at, i32 after) {
        // Parabolic interpolation in full-rate Q12 samples.
        i32 slope = before - after;
        i32 curve = before + after - 2 * at;
        while (slope < -65535 || slope > 65535) {
            slope /= 2;
            curve /= 2;
        }
        const i32 offset = curve ? (slope * 16384) / curve : 0;
        return static_cast<i32>(lag) * 32768 + offset;
    }

    bool clean_recent_cycle(i32 period) const {
        // Check the newest cycle at the *fractional* period. A clean high
        // note must not lose to its octave simply because its period falls
        // between two integer lag bins. The older window can include silence.
        const unsigned lag=unsigned(period)>>15, fraction=(unsigned(period)>>7)&255;
        if (lag<minimum_lag || lag>maximum_lag) return false;
        u32 error=0, energy=0;
        for (u32 i=snapshot_size-lag; i<snapshot_size; ++i) {
            const i32 x=snapshot_[i];
            const i32 y=(snapshot_[i-lag]*(256-int(fraction))+snapshot_[i-lag-1]*int(fraction))>>8;
            const i32 d=x-y;
            error+=u32(d*d); energy+=u32(x*x+y*y);
        }
        return energy && error<energy/80;
    }

public:
    static constexpr u32 analysis_frames = window * decimation;
    void reset() {
        samples_ = snapshot_end_ = 0;
        period_ = 0;
        position_ = filled_ = lag_ = 0;
    }

    void push_block(const i32* stereo) {
        StereoRange bounds = {{q31::maximum, -q31::maximum}, {q31::maximum, -q31::maximum}};
        for (u32 i = 0; i < points_per_block; ++i) {
            i32 left = 0, right = 0;
            // The sum of eight reduced samples is a Q29 average.
            for (u32 j = 0; j < decimation; ++j) {
                left += stereo[0] >> 5;
                right += stereo[1] >> 5;
                stereo += 2;
            }
            left_[position_ + i] = left;
            right_[position_ + i] = right;
            bounds.left.include(left, left);
            bounds.right.include(right, right);
        }
        ranges_[position_ / points_per_block] = bounds;
        position_ = (position_ + points_per_block) & ring_mask;
        if (filled_ < snapshot_size) filled_ += points_per_block;
        samples_ += block_frames;
    }

    i32 period() const { return period_; }
    u32 quality_score() const { return candidate_score_; } // lower is more periodic
    u32 snapshot_age() const { return samples_ - snapshot_end_; }

    // True only when a new search completes. Held period values are not new observations.
    bool advance(bool hard) {
        if (!lag_) {
            if (!snapshot()) {
                period_ = 0;
                return true;
            }
            snapshot_end_ = samples_;
            lag_ = 1;
            candidate_ = 0; first_lag_ = 0; candidate_score_ = 1024;
            difference_sum_ = older_sum_ = previous_sum_ = 0;
            older_difference_ = previous_difference_ = 0;
        }

        const u32 budget = hard ? lags_per_block * 2 : lags_per_block;
        const u32 threshold = hard ? 245 : 180;
        for (u32 i = 0; i < budget && lag_ <= maximum_lag; ++i, ++lag_) {
            const u32 offset = maximum_lag - lag_;
            const i16* aligned = (offset & 1) ? shifted_snapshot_ + offset + 1 : snapshot_ + offset;
            const i32 difference = static_cast<i32>(squared_distance(
                shifted_snapshot_ + maximum_lag + 1, aligned));
            difference_sum_ += static_cast<u32>(difference) >> 5;
            u32 score=0;
            if (lag_ > minimum_lag && previous_difference_ <= older_difference_ &&
                    previous_difference_ < difference && confident(threshold,score)) {
                const u32 trough=lag_-1;
                const u32 multiple=first_lag_ ? (trough+first_lag_/2)/first_lag_ : 0;
                const u32 expected=multiple*first_lag_;
                const u32 error=trough>expected?trough-expected:expected-trough;
                // A formant can make half a voice period look periodic. Allow
                // its full period to win only with a materially deeper trough.
                if (!candidate_ || (multiple>=2 && multiple<=3 && error<=2 && score*2+8<candidate_score_)) {
                    if (!candidate_) first_lag_=trough;
                    candidate_=refined_period(trough,older_difference_,previous_difference_,difference);
                    candidate_score_=score;
                    if (clean_recent_cycle(candidate_)) {
                        if (candidate_score_>20) candidate_score_=20;
                        period_=candidate_; lag_=0; return true;
                    }
                }
            }
            if (first_lag_ && lag_>3*first_lag_+2) { period_=candidate_; lag_=0; return true; }
            older_sum_ = previous_sum_;
            previous_sum_ = difference_sum_;
            older_difference_ = previous_difference_;
            previous_difference_ = difference;
        }
        if (lag_ > maximum_lag) {
            period_ = candidate_;
            lag_ = 0;
            return true;
        }
        return false;
    }
};

} // namespace mic_triggers
