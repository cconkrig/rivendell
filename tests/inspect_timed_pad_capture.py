#!/usr/bin/env python3
"""Inspect independently recorded JACK audio at each received PAD update."""
import array
import bisect
import json
import math
import pathlib
import sys
import wave

work=pathlib.Path(sys.argv[1])
timing=json.loads((work/'audio-capture.json').read_text())
pads=[json.loads(line) for line in (work/'tcp-pad.jsonl').read_text().splitlines()]
trace=work/'audio-capture.json.blocks.jsonl'
blocks=[json.loads(line) for line in trace.read_text().splitlines()] if trace.exists() else []
times=[block['monotonic'] for block in blocks]
with wave.open(str(work/'actual-output.wav'),'rb') as audio:
    rate=audio.getframerate()
    for pad in pads:
        now=pad['document']['padUpdate'].get('now')
        if not now or not now.get('title','').endswith(' Hz'):
            continue
        result={'title':now['title'],'arrival_monotonic':pad['monotonic'],'samples':[]}
        for delay in (0.1,0.4,0.6,1.0):
            when=pad['monotonic']+delay
            if blocks:
                index=bisect.bisect_right(times,when)-1
                frame=blocks[index]['frame']+round((when-times[index])*rate)
            else:
                frame=round((when-timing['start_monotonic'])*rate)
            if frame<0 or frame+rate//4>=audio.getnframes():
                continue
            audio.setpos(frame)
            values=array.array('h',audio.readframes(rate//4))[::2]
            energies={}
            for frequency in (330,440,550,660,770,880,990):
                coeff=2*math.cos(2*math.pi*frequency/rate)
                q1=q2=0.0
                for value in values:
                    q0=value+coeff*q1-q2
                    q2,q1=q1,q0
                energies[frequency]=q1*q1+q2*q2-coeff*q1*q2
            rms=math.sqrt(sum(value*value for value in values)/len(values))
            result['samples'].append({'delay':delay,'frequency':max(energies,key=energies.get),'rms':rms})
        print(json.dumps(result))
