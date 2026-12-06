"""Install source-level music services in a fresh copy of the exact Sweep2 SDK."""
import hashlib
import json
from pathlib import Path
import compose_xy2 as compose

ABI=Path("sdk/platform/opxy-1.2.1")
SERVICE="mic_triggers_xy2"


def digest(path):
    with path.open("rb") as stream:
        h=hashlib.sha256()
        for block in iter(lambda:stream.read(1<<20),b""): h.update(block)
    return h.hexdigest()


def require(condition,reason):
    if not condition: raise ValueError(reason)


def controller(source, first_note_key_events=False, immediate_start=False, native_record_arm=False):
    include='#include "mic_triggers/firmware/device_api.hpp"\n'
    tick="    pp_update();\n    extensions_sync();"
    source=compose.once(source,tick,"    pp_update();\n    mt_gui_update();\n    extensions_sync();")
    stop="    pp_stopped();\n"
    stop_notice="    mt_stock_stopped();\n" if first_note_key_events else ""
    source=compose.once(source,stop,stop+stop_notice+"    mt_gui_update();\n")
    note="    extensions_input_activity();\n    const LiveInput previous = live_input;"
    source=compose.once(source,note,"    mt_physical_note(track,note);\n"+note)
    src="    if (!pp_key(event,eligible)) pp_forward(event);"
    dispatch="""    if (!pp_key(event,eligible)) {
        const bool chord = event[0]==2 && event[1] && shift_held() && byte(kInputEnabled);
        mt_before_stock_key(event[0],event[1]!=0,chord);
        pp_forward(event);
        mt_after_stock_key();
    }"""
    if native_record_arm:
        dispatch=dispatch.replace("mt_after_stock_key();","mt_after_stock_key(event[0]);")
    elif immediate_start:
        dispatch=dispatch.replace("mt_before_stock_key(event[0],event[1]!=0,chord);\n        pp_forward(event);",
                                  "if (!mt_before_stock_key(event,chord)) pp_forward(event);")
        # Only physical Record presses belong in other extensions' double-tap history.
        stock_key="    stock<void(const u32*)>(0x8c0b5d58)(event);"
        source=compose.once(source,stock_key,"    mt_transport_key(event);")
        source+='\nvoid mt_transport_key(const u32* event) {\n'+stock_key+'\n}\n'
    elif first_note_key_events:
        dispatch=dispatch.replace("mt_before_stock_key(event[0],event[1]!=0,chord)", "mt_before_stock_key(event,chord)")
    return include+compose.once(source,src,dispatch)


def checked_sources(sdk,pins):
    for path,sha in pins.items():
        file=sdk/path
        require(file.is_file() and digest(file)==sha,"XY2 SDK source differs: "+path)


def source_plan(sdk,source_root):
    """Derive the exact compiler inputs from the baseline SDK and this kit."""
    root=sdk/ABI
    config=json.loads((source_root/"firmware/target.json").read_text())
    checked_sources(sdk,config["source_pins"])
    edits={}
    performance=config.get("mic_performance",False)
    transforms={"aux_lfo_element.cpp":compose.audio,
                "pp_probe.cpp":compose.performance_controller if performance else compose.controller,
                "bar_controls_display.cpp":compose.compositor,
                "extension_stock.cpp":lambda s:controller(s,config.get("first_note_key_events",False),performance,
                                                          config.get("native_record_arm",False))}
    if not performance: transforms["track_control.cpp"]=compose.track_control
    for name,transform in transforms.items():
        path=root/name
        s=transform(path.read_text())
        s=s.replace('#include "collection.hpp"','#include "mic_triggers/xy2/collection.hpp"')
        s=s.replace('#include "stock_preview.hpp"','#include "mic_triggers/xy2/stock_preview.hpp"')
        if name=="aux_lfo_element.cpp":
            s='#include "mic_triggers/firmware/device_api.hpp"\n'+compose.once(s,
               "        const auto stamp = capture_stamp();",
               "        if (source==14 && internal && pairs) mt_audio_clock();\n        const auto stamp = capture_stamp();")
        edits[path]=s
    # Keep SDK checks and its authenticated 1.2.1 transport exactly as published.
    # The combined profile must still validate all sites, including dynamically
    # registered services such as Hocket, the USB audio bridge and the master bus.
    native=sdk/"tooling/native.py"
    binding="""\n# Collection-local Mic Triggers, behind the existing AUX, Print and Bar services.
SDK_UNITS += ('mt_core','mt_runtime','mt_link','mt_stock_transport')
UNIT_SERVICES.update(dict.fromkeys(('mt_core','mt_runtime','mt_link','mt_stock_transport'),'mic_triggers_xy2'))
_mt_configuration = configuration
def configuration(entries=None,layout=None):
    profile, machines, definitions = _mt_configuration(entries,layout)
    used=active_services(profile,service_users(machines))
    require({'bar_controls','aux_lfo','extensions','control'} <= used,
            'Mic Triggers requires the XY2 Sweep2 collection')
    settings=document(ROOT/'sdk/platform/opxy-1.2.1/mic_triggers/firmware/target.json')
    profile['services']['mic_triggers_xy2']=['extension']
    registered=[]
    for entry in settings['transport_entries']:
        start=int(entry['address'],16); end=start+entry['length']
        for existing in profile['patches']:
            base=int(existing['address'],16)
            require(end<=base or base+existing['length']<=start,
                    'Another XY2 service owns the SDK audio transport site: '+existing.get('name',existing.get('symbol','')))
        row=dict(entry); row.pop('symbols',None); row['service']='mic_triggers_xy2'; registered.append(row)
    profile['patches'].extend(registered)
    check_patch_boundaries(profile,len(profile['patches']))
    definitions.update(settings['transport_symbols'])
    return profile,machines,definitions
"""
    edits[native]=native.read_text()+binding
    wrappers={"mt_core.cpp":'#include "mic_triggers/core/mic_triggers.cpp"\n',
              "mt_runtime.cpp":'#include "../extension_runtime.hpp"\n#define MT_INCLUDED_EXTENSION_RUNTIME 1\n'
                               '#include "mic_triggers/xy2/collection.cpp"\n#include "mic_triggers/firmware/device121.cpp"\n',
              "mt_link.cpp":'#include "mic_triggers/firmware/sdk/telemetry/protocol.cpp"\n'}
    for name,text in wrappers.items(): edits[root/name]=text
    files={path.relative_to(sdk).as_posix():value.encode() for path,value in edits.items()}
    for folder in ("core","xy2","firmware"):
        for path in (source_root/folder).rglob("*"):
            if path.is_file() and path.suffix in (".hpp",".cpp",".s",".json"):
                name=(ABI/"mic_triggers"/path.relative_to(source_root)).as_posix()
                files[name]=path.read_bytes()
    files[(ABI/"mt_stock_transport.s").as_posix()]=(source_root/"firmware/sdk/telemetry_hooks.s").read_bytes()
    return files


def apply(sdk,source_root):
    root=sdk/ABI
    require(not (root/"mic_triggers").exists() and not any(root.glob("mt_*")),
            "The SDK copy already contains a Mic Triggers installation or a reserved unit name.")
    for name,content in source_plan(sdk,source_root).items():
        path=sdk/name
        path.parent.mkdir(parents=True,exist_ok=True)
        path.write_bytes(content)
