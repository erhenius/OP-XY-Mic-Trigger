#pragma once
#include "menu_glyphs.hpp"

namespace mic_triggers { namespace xy2 { namespace menu_font {
inline unsigned blend(unsigned ink, unsigned paper, unsigned coverage) {
    unsigned result=0xff000000u;
    for (unsigned shift=0; shift<24; shift+=8) {
        const unsigned a=(ink>>shift)&255, b=(paper>>shift)&255;
        result|=((a*coverage+b*(15-coverage)+7)/15)<<shift;
    }
    return result;
}

template<class Surface>
void text(Surface& p, int x, int baseline, const char* s, unsigned ink, unsigned paper=0xff000000u) {
    unsigned palette[16];
    for (unsigned i=1;i<=15;++i) palette[i]=blend(ink,paper,i);
    int pen=4*x;
    for (;*s;++s) {
        const unsigned code=static_cast<unsigned char>(*s);
        const Glyph& g=glyphs[code>=32 && code<=122 ? code-32 : 0];
        const int left=(pen+2)/4+g.left, top=baseline+g.top;
        unsigned pixel=0;
        for (int y=0;y<g.height;++y) {
            unsigned shade=0;
            int start=0;
            for (int col=0;col<g.width;++col,++pixel) {
                unsigned next=pixels[g.offset+pixel/2];
                next=(next>>((pixel&1)*4))&15;
                if (next==shade) continue;
                if (shade) p.span(left+start,left+col-1,top+y,palette[shade]);
                shade=next; start=col;
            }
            if (shade) p.span(left+start,left+g.width-1,top+y,palette[shade]);
        }
        pen+=g.quarter_advance;
    }
}
}}}
