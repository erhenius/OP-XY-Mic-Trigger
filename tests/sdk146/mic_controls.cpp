// Run the generated callback bodies against spies. No device addresses are used.
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {
using u32 = unsigned;
std::string log_calls;
bool take;
void expect(const char* sequence) {
    if (log_calls != sequence) std::abort();
    log_calls.clear();
}
void pp_update() { log_calls += 'p'; }
void pp_stopped() { log_calls += 's'; }
void mt_gui_update() { log_calls += 'g'; }
void mt_stock_stopped() { log_calls += 'x'; }
void mt_stock_note_input() { log_calls += 'n'; }
void observed(u32 t, u32 k, u32 v, bool down) {
    if (t != 5 || k != 62 || v != 99 || !down) std::abort();
    log_calls += 'c';
}
auto sdk_control_activity = observed;
void extensions_input_activity(u32 t, u32 k, u32 v, bool down) {
    observed(t, k, v, down);
    log_calls += 'a';
}
bool pp_key(const u32*, bool eligible) { log_calls += eligible ? 'P' : 'p'; return take; }
void mt_before_stock_key(const u32*) { log_calls += 'b'; }
void pp_forward(const u32*) { log_calls += 'f'; }
void mt_after_stock_key(u32 k) { if (k != 52) std::abort(); log_calls += 'a'; }
void update() {
#include "update.inc"
}
void stopped() {
#include "stop.inc"
}
void note(u32 track, u32 note, u32 velocity) {
#include "note.inc"
}
void key(const u32* event, bool eligible) {
#include "key.inc"
}
}
int main() {
    update(); expect("pg");
    stopped(); expect("sxg");
    note(5, 62, 99); expect("cnca");
    sdk_control_activity = nullptr;
    note(5, 62, 99); expect("nca");
    for (u32 pressed : {0u, 1u}) {
        const u32 event[] = {52, pressed};
        take = false; key(event, false); expect("pbfa");
        take = true; key(event, true); expect("P");
    }
    std::puts("PASS Mic Trigger GUI, Stop, live-note activity and claimed or forwarded key order");
}
