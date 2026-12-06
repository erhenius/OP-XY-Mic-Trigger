"""Exercise the two Mac launchers' file and transfer gates with local fixtures."""
import contextlib
import copy
import json
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import xy2_mac as mac


def encoded(value):
    return json.dumps(value,sort_keys=True).encode()


def save(root,name,data):
    path=root/name
    path.parent.mkdir(parents=True,exist_ok=True)
    path.write_bytes(data)

class LauncherTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.run = Path(temp.name) / "build with spaces"
        self.bin = self.run / "system bin"
        self.bin.mkdir(parents=True)
        brew = self.run / "brew"
        self.brew_bin = brew / "opt/python@3.12/bin"
        self.brew_bin.mkdir(parents=True)
        self.selector = self.run / "kit/tools/run-python.sh"
        self.selector.parent.mkdir(parents=True)
        # Isolate installer paths so this regression can also run on an actual Mac.
        selector = (mac.KIT / "tools/run-python.sh").read_text().replace("/opt/homebrew",str(brew))
        selector = selector.replace("/usr/local/bin",str(self.bin)).replace("/Library/Frameworks",str(self.run/"Frameworks"))
        self.selector.write_text(selector)
        self.env = dict(os.environ,PATH=str(self.bin))

    def interpreter(self, path, version, arch="arm64"):
        real = shlex.quote(sys.executable)
        probe = ("import sys, platform; sys.version_info=" + repr(version) +
                 "; sys.platform='darwin'; platform.machine=lambda:" + repr(arch) + "; exec(sys.argv[1])")
        path.write_text("#!/bin/sh\n" + 'if [ "$1" = -c ]; then exec ' + real + " -c " +
                        shlex.quote(probe) + ' "$2"; fi\nexec ' + real + ' "$@"\n')
        path.chmod(0o755)

    def choose(self):
        return subprocess.run(["/bin/bash",str(self.selector),"-c","print('selected')"],
                              capture_output=True,text=True,env=self.env)

    def test_selects_sweep_python(self):
        self.interpreter(self.bin/"python3",(3,9))
        self.interpreter(self.brew_bin/"python3.12",(3,12))
        result = self.choose()
        self.assertEqual((result.returncode,result.stdout),(0,"selected\n"),result.stderr)

    def test_rejects_old_and_rosetta_then_finds_native(self):
        self.interpreter(self.bin/"python3",(3,9))
        self.interpreter(self.brew_bin/"python3.12",(3,12),"x86_64")
        result = self.choose()
        self.assertNotEqual(result.returncode,0)
        self.assertIn("Python 3.11 or newer",result.stderr)
        self.interpreter(self.bin/"python3.11",(3,11))
        self.assertEqual(self.choose().stdout,"selected\n")

    def test_generated_stage_uses_selector(self):
        self.interpreter(self.bin/"python3",(3,9))
        self.interpreter(self.brew_bin/"python3.12",(3,12))
        (self.bin/"dirname").symlink_to("/usr/bin/dirname")
        (self.selector.parent/"xy2_mac.py").write_text("import json,sys\nprint(json.dumps(sys.argv[1:]))\n")
        image="a"*64
        launcher=mac.launcher(self.run,image)
        result=subprocess.run([str(launcher)],env=self.env,capture_output=True,text=True,check=True)
        self.assertEqual(json.loads(result.stdout),["--stage",str(self.run),"--expected",image])


class BuildTest(unittest.TestCase):
    def setUp(self):
        self.stack=contextlib.ExitStack()
        self.addCleanup(self.stack.close)
        folder=Path(self.stack.enter_context(tempfile.TemporaryDirectory()))
        self.base,self.run=folder/'base',folder/'with mic'
        self.image_before=b'working image fixture'; self.image_after=b'new image fixture'
        self.new_hash=mac.hash_bytes(self.image_after)
        self.tracks=[f'machine-{i}' for i in range(55)]
        self.extensions=[f'extension-{i}' for i in range(6)]
        self.layout={'format':1,'machines':self.tracks}
        device_layout=encoded(dict(self.layout,selected=self.tracks,extensions=self.extensions))
        self.stack.enter_context(patch.multiple(mac,BASE_IMAGE=mac.hash_bytes(self.image_before),
                            LAYOUT=mac.hash_bytes(encoded(self.layout)),DEVICE_LAYOUT=mac.hash_bytes(device_layout)))
        row={'initialized_bytes':8,'state_bytes':16}
        self.old=dict(linked=self.tracks,extension_memory={e:row for e in self.extensions},
                      memory={m:row for m in self.tracks},services=['extensions','control'],
                      sizes={'allocated_span_bytes':321},module_bytes=4000,reserved_bytes=4096,
                      trine_display_pages={'main':250,'setup':253},profiling=False,
                      dsp_bank=dict(base=200,reserved=100,machines=self.tracks[:2]),
                      sample_offload=dict(profile='test',budget_bytes=200,requested_bytes=100),
                      sources={'tooling/native.py':'baseline-source','machine:a/voice.cpp':'other-source'})
        self.new=copy.deepcopy(self.old); self.new['services'].append(mac.SERVICE)
        self.new['sizes']['allocated_span_bytes']+=44
        self.sources={'tooling/native.py':b'collection integration','sdk/mic.cpp':b'recognizer'}
        self.planner=self.stack.enter_context(patch.object(mac,'build_source_hashes',
            return_value={k:mac.hash_bytes(v) for k,v in self.sources.items()}))
        for name,value in self.sources.items():
            self.new['sources'][name]=mac.hash_bytes(value); save(self.run/'sdk',name,value)
        self.make_package(self.base,self.old,self.image_before)
        self.make_package(self.run,self.new,self.image_after)
        save(self.run,'baseline.json',encoded({'run':str(self.base)}))
        self.record=dict(format='xy-native-bundle-build/1',firmware_sha256=mac.BASE_IMAGE,
                         machines=self.tracks,machineBytes={m:24 for m in self.tracks},
                         extensionRecords=[{'id':e,'size':24} for e in self.extensions],
                         memory={'reserved_bytes':4096,'available_bytes':3679},userField='retained')
        self.device={'os.ldr':self.image_before,'build.json':encoded(self.record),'layout.json':device_layout}

    def make_package(self,run,report,image,asset='normal-asset'):
        pkg=run/'package'; source=encoded(report); image_sha=mac.hash_bytes(image)
        manifest={'target':mac.TARGET,'files':{'candidate/os.ldr':image_sha,'candidate/content/a':asset,
                                               'analysis/compile-report.json':mac.hash_bytes(source)}}
        save(pkg,'layout.json',encoded(self.layout)); save(pkg,'analysis/compile-report.json',source)
        save(pkg,'candidate/os.ldr',image); save(pkg,'manifest.json',encoded(manifest))
        save(pkg,'verification.json',encoded({'target':mac.TARGET,'fresh_source_rebuild_matches':True,'os_sha256':image_sha}))

    def test_build(self):
        self.assertEqual(mac.checked_build(self.base,self.run)[2],self.new_hash)
        launcher=mac.launcher(self.run,self.new_hash)
        subprocess.run(['bash','-n',str(launcher)],check=True)
        self.assertTrue(launcher.stat().st_mode & 0o100)
        self.assertIn(self.new_hash,launcher.read_text()); self.assertNotIn('device push',launcher.read_text())
        with self.assertRaisesRegex(ValueError,'generated this staging launcher'):
            mac.stage(self.run,mac.BASE_IMAGE)
        for field in ('linked','services','module_bytes','sources','sizes'):
            with self.subTest(field=field):
                change=copy.deepcopy(self.new)
                if field=='linked': change[field].reverse()
                if field=='services': change[field].append('unplanned')
                if field=='module_bytes': change[field]+=4
                if field=='sources': change[field]['machine:a/voice.cpp']='different'
                if field=='sizes': change[field]['allocated_span_bytes']=change['module_bytes']+1
                self.make_package(self.run,change,self.image_after)
                with self.assertRaises(ValueError): mac.checked_build(self.base,self.run)
        self.make_package(self.run,self.new,self.image_after,asset='changed')
        with self.assertRaisesRegex(ValueError,'asset changed'): mac.checked_build(self.base,self.run)
        self.make_package(self.run,self.new,self.image_after)
        save(self.run/'sdk','sdk/mic.cpp',b'edited after compiling')
        with self.assertRaisesRegex(ValueError,'source changed'): mac.checked_build(self.base,self.run)

    def test_device_records(self):
        def record(files): return mac.staged_record(files,self.old,self.new,self.new_hash,self.layout)
        next_record=record(self.device); result=json.loads(next_record)
        self.assertEqual(result['firmware_sha256'],self.new_hash)
        self.assertEqual(result['memory']['available_bytes'],3635)
        self.assertEqual(result['userField'],'retained')
        same=dict(self.device,**{'os.ldr':self.image_after,'build.json':next_record})
        self.assertEqual(record(same),next_record)
        for name,payload in [('os.ldr',b'different XY'),('layout.json',encoded({})),
                             ('build.json',encoded(dict(self.record,firmware_sha256='different'))),
                             ('build.json',encoded(dict(self.record,machineBytes={}))),
                             ('build.json',encoded(dict(self.record,extensionRecords=[])))]:
            with self.subTest(name=name),self.assertRaises(ValueError): record(dict(self.device,**{name:payload}))
        with self.assertRaises(ValueError): record(dict(same,**{'build.json':encoded(dict(result,memory={}))}))

    def test_source_paths(self):
        for kind,name,marker in [('path','synth-a','machine.json'),('extension','ext-a','extension.json')]:
            save(self.base,'collection/'+kind+'/'+name+'/source/'+marker,b'{}')
        m={'collection':[{'path':'gone/synth-a/source'},{'extension':'gone/ext-a/source'}]}
        args=mac.machine_args(self.base,m)
        self.assertEqual(args[::2],['--machine','--extension']); self.assertTrue(all(Path(p).is_dir() for p in args[1::2]))
        with self.assertRaisesRegex(ValueError,'Missing selected'): mac.machine_args(self.base,{'collection':[{'path':'missing'}]})

    def test_retry_uses_the_saved_launcher_checksum(self):
        mac.launcher(self.run,self.new_hash)
        with patch.object(mac,"stage") as stage:
            mac.retry_stage(self.run)
            stage.assert_called_once_with(self.run,self.new_hash)
            (self.run/"Stage-Mic-Triggers-XY2.command").write_text("--expected invalid")
            with self.assertRaisesRegex(ValueError,"verified image"):
                mac.retry_stage(self.run)
            self.assertEqual(stage.call_count,1)

    def test_upgrades_verified_previous_mic_build(self):
        import shutil
        earlier=self.base.parent/"mic-triggers-xy2-previous"
        shutil.copytree(self.run,earlier)
        prior_bytes=b"mic build currently installed"
        prior_hash=mac.hash_bytes(prior_bytes)
        prior=copy.deepcopy(self.new); prior["sizes"]["allocated_span_bytes"]+=11
        self.make_package(earlier,prior,prior_bytes)
        save(earlier,"baseline.json",encoded({"run":str(self.base),"firmware_sha256":mac.BASE_IMAGE}))
        before=dict(self.device)
        before["build.json"]=mac.staged_record(before,self.old,prior,prior_hash,self.layout)
        before["os.ldr"]=prior_bytes
        installed=mac.previous_mic_run(self.base,prior_hash)
        upgraded=mac.staged_record(before,self.old,self.new,self.new_hash,self.layout,installed)
        self.assertEqual(json.loads(upgraded)["firmware_sha256"],self.new_hash)
        with self.assertRaises(ValueError):
            mac.staged_record(before,self.old,self.new,self.new_hash,self.layout,("wrong",prior))
        with self.assertRaises(ValueError): mac.previous_mic_run(self.base,"missing")
        save(earlier/"sdk","sdk/mic.cpp",b"modified")
        with self.assertRaisesRegex(ValueError,"source changed"): mac.previous_mic_run(self.base,prior_hash)


class ArchivedGeneratorTest(unittest.TestCase):
    def test_each_run_imports_its_own_generator_and_composer(self):
        path="sdk/platform/opxy-1.2.1/extension_stock.cpp"
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp)
            for revision in ("previous","current"):
                run=root/revision
                save(run/"kit/tools","compose_xy2.py",f"controller = b'{revision}'".encode())
                save(run/"kit/tools","xy2_target.py",(
                    "import compose_xy2\ndef source_plan(sdk, kit):\n"
                    f"    return {{'{path}': compose_xy2.controller}}\n").encode())
                self.assertEqual(mac.build_source_hashes(root,run),
                                 {path:mac.hash_bytes(revision.encode())})
            self.assertEqual(mac.build_source_hashes(root,root/"previous"),
                             {path:mac.hash_bytes(b"previous")})


if __name__=='__main__': unittest.main()
