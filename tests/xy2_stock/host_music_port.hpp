#pragma once
// Host-only transport port. The production build includes the SDK's XYQueue.
namespace opxy_transport { namespace telemetry {
struct XYQueue {};
inline u32 xy_enter(void*) { return 0; }
inline void xy_leave(void*,u32) {}
inline Critical xy_critical() { return {nullptr,xy_enter,xy_leave}; }
inline u32 xy_now_ms() { return 0; }
inline bool xy_send(void*,const Packet&) { return true; }
}}
