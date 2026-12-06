"""Compose Mic Triggers into copies of the SDK's generated AUX/Print/Bar C++ units."""
import argparse
from pathlib import Path


def once(source, before, after):
    if source.count(before) != 1:
        raise ValueError(f"Expected exactly one occurrence of {before!r} in the generated collection source.")
    return source.replace(before, after)


def audio(source):
    marker = "    using_internal_lane = false;\n"
    return '#include "collection.hpp"\n' + once(source, marker, marker + """    if (mic_triggers::xy2::audio_capture) {
        const auto stamp = capture_stamp();
        mic_triggers::xy2::audio_capture->observe(source, internal, pairs, stamp.low, stamp.high);
    }
""")


def controller(source):
    source = '#include "collection.hpp"\n#include "stock_menu.hpp"\n' + source
    key = "bool pp_key(const U* e,bool eligible){\n"
    source = once(source, key, key + """    if (e && mic_triggers::xy2::gui &&
        mic_triggers::xy2::gui->key(e[0], e[1] != 0, opened || pending)) return true;
""")
    turn = "void pp_turn(U knob,const int* event){\n"
    source = once(source, turn, turn + """    if (event && mic_triggers::xy2::gui &&
        mic_triggers::xy2::gui->turn(knob, event[1], opened || pending)) return;
""")
    include = '#include "pp_display.inc"\n'
    return once(source, include, include + """
namespace {
struct MicSurface : mic_triggers::firmware::StockMenu {
    void span(int x, int end, int y, U ink) { line(x,end,y,ink); }
    void rect(int x, int y, int w, int h, U ink) { ::rect(x,y,w,h,ink); }
};
}
extern "C" bool pp_mt_draw() __asm__("pp_mt_draw");
bool pp_mt_draw() {
    if (!mic_triggers::xy2::gui) return false;
    static MicSurface surface;
    return mic_triggers::xy2::gui->draw(surface, opened || pending);
}
""")


def performance_controller(source, player_input=True):
    source = '#include "stock_preview.hpp"\n' + controller(source)
    source = once(source, "Audio audio;\n", "Audio audio;\nmic_triggers::xy2::LiveMonitor mic_monitor;\n")
    release = "history.release(p[0],p[1],p[2]);"
    source = once(source,release,"\n        if(p[2]==1 && mic_monitor.held(p[0],p[1]))return 0;\n        "+release)
    zero = "physical[t][k].held=false;history.release(t,k);"
    source = once(source,zero,"physical[t][k].held=false; if(g.manual==1 && mic_monitor.held(t,k))return true; history.release(t,k);")
    # A Print audition temporarily owns the selected tracks. Restore any mic
    # gate still held when it finishes, just like an actual held keyboard key.
    silence = "void silence(unsigned m,bool restore){\n"
    source = once(source,silence,silence+"""    mic_monitor.each(m,[&](U t,U k,U v){
        if (physical[t][k].held && physical[t][k].gate.manual==1) return;
        if (restore) audio.on(t,Gate{u8(k),u8(v),1,0,v});
        else audio.off(t,k,1);
    });
""")
    clear = "sync();for(unsigned k=0;k<128;++k){physical[p[0]][k].held=false;"
    source = once(source,clear,clear.replace("sync();","sync();mic_monitor.clear(p[0]);"))
    source += """
void mt_stock_preview(bool on,opxy::u32 t,opxy::u32 k,opxy::u32 velocity,bool hit) {
    if (t>=8 || k>=128) return;
    const bool other=(physical[t][k].held && physical[t][k].gate.manual==1) ||
                     (preview.playing && (preview.tracks&(1u<<t)));
    mic_monitor.change(on,t,k,velocity,other,[&](){
        // Same manual attack and matching tagged release as a held instrument key.
        if (ready) sync();
        if (on) {
            const Gate gate={u8(k),u8(velocity),1,0,velocity};
            if (ready) history.attack(t,gate);
            audio.on(t,gate);
        } else {
            if (ready) history.release(t,k,1);
            audio.off(t,k,1);
        }
    });
}
"""
    if player_input:
        source = '#include "player_input.hpp"\n' + source
        source = once(source, "mic_triggers::xy2::LiveMonitor mic_monitor;",
                      "mic_triggers::xy2::LiveMonitor mic_monitor;\nmic_triggers::firmware::PlayerInput mic_player;")
        source = once(source, "    const bool other=", """    if (!mic_monitor.held(t,k) && mic_player.deliver(on,t,k,velocity,hit)) return;
    const bool other=""")
    return source


def compositor(source):
    start = "void sdk_bar_finish_frame(u32 mode) {"
    source = once(source, start, 'extern "C" bool pp_mt_draw() __asm__("pp_mt_draw");\n' + start)
    call = "    pp_draw();\n"
    return once(source, call, call +
                "    if (pp_mt_draw()) bar_controls::badge(pixels, current(bar_controls::Surface::badge));\n")


def track_control(source):
    # Factor the SDK's own stock preview release so both gate owners use its
    # current ABI and source tag. No extra entry into the recorder.
    start = "void release(u32 i) {\n"
    end = "    held[i] = held[--held_count];"
    if source.count(start) != 1 or source.count(end) != 1:
        raise ValueError("Unrecognized SDK preview release.")
    body = source.split(start,1)[1].split(end,1)[0]
    if body.count("held[i].track")!=1 or body.count("held[i].pitch")!=1 or body.count("kNoteSource")!=1:
        raise ValueError("Unrecognized SDK held-note lifetime.")
    release = body.replace("held[i].track","track").replace("held[i].pitch","pitch")
    helper = ("void mt_end_preview(u32 track, u32 pitch) {\n" + release + "}\n"
              'extern "C" void mt_stock_preview(bool,u32,u32,u32,bool) __asm__("mt_stock_preview");\n'
              "void mt_stock_preview(bool on, u32 track, u32 pitch, u32 velocity, bool) {\n"
              "    if (track >= 8 || pitch > 127) return;\n"
              "    if (!on) mt_end_preview(track,pitch);\n"
              "    else if (velocity && velocity <= 127) note_on(track,pitch,velocity);\n"
              "}\n")
    return once(source,start+body,helper+start+"    mt_end_preview(held[i].track,held[i].pitch);\n")


def compose(directory, output, sdk=None):
    units = {"aux_lfo_element.cpp": audio, "pp_device.cpp": performance_controller, "bar_controls_display.cpp": compositor}
    sources = {}
    for name, transform in units.items():
        path = directory/name
        if name=="bar_controls_display.cpp":
            composed = directory/("print_player_"+name)
            if composed.is_file(): path=composed
        sources[name] = transform(path.read_text())
    track = directory/"track_control.cpp"
    if not track.is_file() and sdk: track = sdk/"sdk/platform/opxy-1.2.1/track_control.cpp"
    if not track.is_file(): raise ValueError("Supply the collection track_control.cpp or its SDK root.")
    sources["track_control.cpp"] = track.read_text()
    output.mkdir(parents=True, exist_ok=False)
    for name, source in sources.items():
        (output/name).write_text(source)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("generated", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--sdk", type=Path)
    args = parser.parse_args()
    compose(args.generated, args.output, args.sdk)
