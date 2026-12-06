#pragma once
#include "sequencer.hpp"
#ifndef MT_INCLUDED_EXTENSION_RUNTIME
#include <extension_runtime.hpp>
#endif

namespace mic_triggers { namespace xy2 {
// Part of the collection recorder on the GUI role. The identity guard is
// supplied by the owning project/scene service, including Bar Controls' bank.
// The append path itself is the SDK's stock undo/publish path.
class StockRecord {
public:
    using Current = bool (*)(void*, const Pattern&);
    StockRecord(void* context, Current current) : context_(context), current_(current) {}
    bool append(const Pattern& expected, const TakeNote& note) const {
        using namespace opxy::platform;
        if (expected.track >= 8 || !expected.length || expected.length>0x7fffffffu ||
            !current_(context_,expected)) return false;
        const auto p = extension_pattern(expected.track);
        if (!p.editable || p.pattern != expected.pattern || p.length != expected.length ||
            p.scale != expected.scale || !note.length || note.length > p.length ||
            note.key > 127 || !note.velocity || note.velocity > 127 ||
            note.position < -240 || note.position >= i32(p.length)) return false;
        const RecordedNote converted = {note.position, note.length, note.key, note.velocity};
        return extension_write(expected.track, &converted, 1, false) == 1;
    }
private:
    void* context_;
    Current current_;
};
}}
