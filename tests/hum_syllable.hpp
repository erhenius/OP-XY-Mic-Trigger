#pragma once
#include <algorithm>
#include <cmath>

namespace hum_fixture {
// A pitched vowel, a short lip closure, then a soft or percussive opening.
// The pitch and phase continue through every closure. No inter-note silence
// is needed to tell the linked syllables apart.
inline double syllable(unsigned frame, unsigned spacing, double hz, bool plosive) {
    const unsigned phase_in_word = frame % spacing;
    const double phase = frame * (6.283185307179586 * hz / 44100.);
    const double fundamental = std::sin(phase);
    const double vowel = .53 * fundamental + .31 * std::sin(3 * phase) + .13 * std::sin(5 * phase);
    const double closed = plosive ? 0. : .14 * fundamental;
    const double opening = std::min(1., phase_in_word / 310.);
    const double closing = std::min(1., std::max(0., (double(spacing - phase_in_word) - 800.) / 220.));
    const double open = std::min(opening, closing);
    const double burst = plosive && phase_in_word < 180
        ? .24 * (1. - phase_in_word / 180.) * std::sin(phase_in_word * 1.13) : 0.;
    return closed + open * (vowel - closed) + burst;
}
}
