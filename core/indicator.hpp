#pragma once

namespace mic_triggers {
enum class Indicator { off, listening, recognized };

// Draw after the underlying frame. Bar Controls owns its own pixels above this region.
// The GUI host supplies a clipped, inclusive horizontal-span painter.
template<class Painter>
void draw_indicator(Painter& painter, Indicator state) {
    if (state==Indicator::off) return;
    static const char closed[][14] = {
        "...##...##...", "..####.####..", ".###.###.###.", "##.........##",
        "..#########..", "....#####....", "............."
    };
    static const char open[][14] = {
        "...##...##...", "..####.####..", ".###.###.###.", "##.........##",
        ".##.......##.", "..###...###..", "....#####...."
    };
    for (int y=177; y<=187; ++y) painter.span(461,475,y,0xff171717u);
    const auto& mask=state==Indicator::recognized?open:closed;
    const unsigned color=state==Indicator::recognized?0xffffffffu:0xffb0b0b0u;
    for (int y=0;y<7;++y) {
        for (int x=0;x<13;) {
            if (mask[y][x]!='#') { ++x; continue; }
            int first=x++;
            while (x<13 && mask[y][x]=='#') ++x;
            painter.span(462+first,461+x,179+y,color);
        }
    }
}
}
