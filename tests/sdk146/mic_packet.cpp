// Exercise the real two-processor packet dispatch with simulated transport and time.
#include <cstdio>
#include <cstdlib>
#include "mic_triggers/firmware/music_link.hpp"
#include "mic_triggers/firmware/transport_port.hpp"
#include "host_music_port.hpp"

namespace {
using namespace mic_triggers;
using namespace mic_triggers::firmware;
unsigned gui_side, ordinary, ticks;
void require(bool ok) { if (!ok) std::abort(); }
Frame now_us() { return 123456; }
opxy::u32 stock_gui_role() { return gui_side; }
}

namespace opxy { namespace platform { namespace telemetry {
void audio_service() { ++ticks; }
bool receive(const unsigned char* bytes, unsigned size) {
    ++ordinary;
    return opxy_transport::telemetry::extension(bytes, size);
}
}}}
#include "dispatch.inc"
namespace {
#include "receiver.inc"
void mt_telemetry_audio_service() { require(ticks == 1); ++ticks; }

int main() {
    using namespace mic_triggers::firmware;
    wire::Header request = {wire::Kind::Request, bank_mode, {service_id, 0, 1}, 0, 0, words, 0, 0};
    wire::Packet p;
    wire::u32 data[words] = {};
    auto send = [&](const wire::Header& h, unsigned prefix=1) {
        require(wire::encode(h, data, p, prefix));
        require(sdk_telemetry_receive(p.bytes, p.size) == 1);
    };
    require(!sdk_telemetry_receive(nullptr, 0) && ordinary == 1);
    send(request);
    Incoming r;
    require(role_inboxes[0].pop(r) && r.arrival == 0 && r.packet.size == p.size);
    require(!__builtin_memcmp(r.packet.bytes, p.bytes, p.size));
    require(role_inboxes[0].empty() && role_inboxes[1].empty() && ordinary == 1);
    send(request, 2);
    require(role_inboxes[0].empty() && ordinary == 1);
    require(sdk_telemetry_receive(p.bytes, 5) && ordinary == 2);
    require(!sdk_telemetry_receive(p.bytes, 4) && ordinary == 3);
    auto other = request;
    other.key.engine = 17;
    send(other);
    other = request;
    other.key.track = 1;
    send(other);
    require(ordinary == 5 && role_inboxes[0].empty());
    auto snap = request;
    snap.kind = wire::Kind::Snapshot;
    snap.sequence = 1;
    snap.count = words;
    send(snap);
    require(role_inboxes[1].empty() && role_inboxes[0].empty());
    gui_side = 1;
    send(request);
    require(role_inboxes[0].empty());
    send(snap);
    require(role_inboxes[1].pop(r) && r.arrival == 123456 && role_inboxes[1].empty());
    gui_side = 0;
    for (unsigned i=1; i<=6; ++i) { request.key.generation=i; send(request); }
    for (unsigned i=1; i<=4; ++i) {
        wire::Header h{};
        require(role_inboxes[0].pop(r) && wire::decode(r.packet.bytes, r.packet.size, h)
                && h.key.generation == i);
    }
    require(role_inboxes[0].empty() && ordinary == 5);
    sdk_telemetry_audio_service();
    require(ticks == 2);
    std::puts("PASS Mic Trigger request, snapshot, direction, prefix, queue limit and SDK fallback");
}
