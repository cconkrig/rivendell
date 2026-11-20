#!/usr/bin/env python3
"""Verify the real emitted PAD fields against the requested playback operations."""
import datetime
import json
import pathlib
import sys

work=pathlib.Path(sys.argv[1])
actions=[json.loads(line) for line in (work/'actions.jsonl').read_text().splitlines()]
pads=[json.loads(line) for line in (work/'tcp-pad.jsonl').read_text().splitlines()]
results=[]
for stage,cart in (('original',810001),('roundtrip',810002)):
    for scenario,expected_length in (('pause_resume',6000),('midpoint',4000),('near_end',3000)):
        request=next(a for a in actions if a['event']=='play_request' and a['stage']==stage and a['scenario']==scenario)
        pad=next(p for p in pads if p['monotonic']>=request['monotonic'] and
            p['document']['padUpdate'].get('now',{} ) and
            p['document']['padUpdate']['now']['title']==request['expected'] and
            p['document']['padUpdate']['now']['cartNumber']==cart)
        now=pad['document']['padUpdate']['now']
        timestamp=datetime.datetime.fromisoformat(now['startDateTime'])
        assert timestamp.tzinfo is not None,now
        assert now['length']==expected_length,now
        assert now['cutNumber']==1,now
        assert pad['monotonic']-request['monotonic']<2,(request,pad)
        results.append({'stage':stage,'scenario':scenario,'title':now['title'],
            'cart':cart,'length_ms':now['length'],'start':now['startDateTime'],
            'request_to_PAD_ms':round((pad['monotonic']-request['monotonic'])*1000,1)})
    paused=next(a for a in actions if a['event']=='paused' and a['stage']==stage)
    resume=next(a for a in actions if a['event']=='resume_request' and a['stage']==stage)
    pad=next(p for p in pads if p['monotonic']>=resume['monotonic'] and
        p['document']['padUpdate'].get('now',{}) and
        p['document']['padUpdate']['now']['title']=='Opening - 330 Hz' and
        p['document']['padUpdate']['now']['cartNumber']==cart)
    assert pad['document']['padUpdate']['now']['length']==6000-paused['position'],pad
    results.append({'stage':stage,'scenario':'resume','paused_source_ms':paused['position'],
                    'remaining_song_ms':pad['document']['padUpdate']['now']['length']})
for pad in pads:
    now=pad['document']['padUpdate'].get('now')
    if now:
        assert now['title'].endswith(' Hz'),now
        assert now['artist'].startswith('PAD Test Artist '),now
        assert datetime.datetime.fromisoformat(now['startDateTime']).tzinfo is not None,now
print(json.dumps(results,indent=2))
if len(sys.argv)>2:
    pathlib.Path(sys.argv[2]).write_text(json.dumps(results,indent=2))
