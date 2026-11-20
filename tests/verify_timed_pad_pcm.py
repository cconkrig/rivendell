#!/usr/bin/env python3
"""Compare all decoded PCM samples across generation, import, render, reimport."""
import hashlib
import json
import pathlib
import sys
import wave

work=pathlib.Path(sys.argv[1]).resolve()
if not str(work).startswith('/tmp/rivendell-timed-pad-e2e-'):
    raise SystemExit('Expected an isolated timed PAD test directory.')
results={}
for name in ('original-show.wav','audio/810001_001.wav',
             'rendered-show.wav','audio/810002_001.wav'):
    with wave.open(str(work/name),'rb') as audio:
        assert audio.getnframes()==5400*48000
        assert audio.getframerate()==48000 and audio.getnchannels()==1 and audio.getsampwidth()==2
        digest=hashlib.sha256()
        while True:
            frames=audio.readframes(480000)
            if not frames:
                break
            digest.update(frames)
        results[name]={'frames':audio.getnframes(),'PCM_SHA256':digest.hexdigest()}
assert len({entry['PCM_SHA256'] for entry in results.values()})==1,results
print(json.dumps(results,indent=2))
if len(sys.argv)>2:
    pathlib.Path(sys.argv[2]).write_text(json.dumps(results,indent=2))
