#include "stock_record.hpp"
#include <cstdio>

namespace {
using namespace mic_triggers::xy2;
Pattern expected{7,18,3,6,9,7680,1,549};
bool permits=true, full;
unsigned writes=0;
opxy::platform::RecordedNote received{};
bool current(void*,const Pattern& p) { return permits && p==expected; }
}
namespace opxy { namespace platform {
TrackPattern extension_pattern(u32 t) {
    return {t==6?9u:15u,7680,1,true};
}
u32 extension_write(u32 t,const RecordedNote* n,u32 count,bool replace) {
    if (full || t!=6 || count!=1 || replace) return 0;
    received=*n; ++writes; return 1;
}
}}
int main() {
    using namespace mic_triggers::xy2;
    StockRecord recorder(nullptr,current);
    TakeNote note{-33,96,36,110};
    if (!recorder.append(expected,note) || received.position!=-33 || received.length!=96 ||
        received.pitch!=36 || received.velocity!=110) return 1;
    ++expected.pattern;
    if (recorder.append(expected,note)) return 2;
    --expected.pattern; permits=false;
    if (recorder.append(expected,note)) return 3;
    permits=true; full=true;
    if (recorder.append(expected,note)) return 4;
    full=false; note.velocity=0;
    if (recorder.append(expected,note) || writes!=1) return 5;
    std::puts("PASS SDK recorder append arguments, stale pattern, owner refusal, full pattern and velocity bounds");
}
