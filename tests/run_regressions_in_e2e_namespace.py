#!/usr/bin/env python3
"""Run regressions only inside the currently running, owned E2E namespace."""
import json
import os
import pathlib
import subprocess
import sys

build=pathlib.Path(sys.argv[1]).resolve()
reports=pathlib.Path(sys.argv[2]).resolve()
manifests=[(path,json.loads(path.read_text())) for path in reports.glob('*/manifest.json')]
running=[(path,data) for path,data in manifests if data.get('status')=='running']
if len(running)!=1:
    raise SystemExit('Exactly one active test namespace is required.')
manifest,data=running[0]
if not str(build).startswith('/tmp/rivendell-timed-pad-') or \
        not data['database'].startswith('rivendell_test_timed_pad_e2e_') or \
        data['network_namespace']==os.readlink('/proc/self/ns/net'):
    raise SystemExit('Refusing an unverified test environment.')
targets=[]
for proc in pathlib.Path('/proc').iterdir():
    if not proc.name.isdigit():
        continue
    try:
        args=(proc/'cmdline').read_bytes().split(b'\0')
        if args and pathlib.Path(os.fsdecode(args[0])).name.startswith('python') and \
                b'--inside' in args and any(arg.endswith(b'/tests/run_timed_pad_e2e.py') for arg in args) \
                and os.readlink(proc/'ns/net')==data['network_namespace']:
            targets.append(proc.name)
    except (FileNotFoundError,PermissionError,ProcessLookupError):
        pass
if len(targets)!=1:
    raise SystemExit('Cannot uniquely identify the owned namespace supervisor.')
env=dict(os.environ,QT_QPA_PLATFORM='offscreen',RD_TEST_DATABASE=data['database'],TZ='America/New_York')
env.pop('RD_TEST_OUTPUT_DIR',None) # Do not enable the short mock-export fixture.
with (manifest.parent/'regressions.log').open('wb') as log:
    for target in ('timed_pad_test','timed_pad_integration_test'):
        subprocess.run(['nsenter','--target',targets[0],'--mount','--net','--ipc','--pid',
            '--',str(build/'tests'/target)],env=env,stdout=log,stderr=subprocess.STDOUT,check=True)
print((manifest.parent/'regressions.log').read_text())
