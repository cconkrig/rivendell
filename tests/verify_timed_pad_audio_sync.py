#!/usr/bin/env python3
"""Compare each PAD arrival with the independently recorded tone's onset."""
import array
import bisect
import json
import math
import pathlib
import sys
import wave

work=pathlib.Path(sys.argv[1])
pads=[json.loads(line) for line in (work/'tcp-pad.jsonl').read_text().splitlines()]
blocks=[json.loads(line) for line in (work/'audio-capture.json.blocks.jsonl').read_text().splitlines()]
times=[point['monotonic'] for point in blocks]
results=[]
with wave.open(str(work/'actual-output.wav'),'rb') as audio:
    rate=audio.getframerate()
    def tone_at(when):
        index=bisect.bisect_right(times,when)-1
        assert index>=0
        frame=blocks[index]['frame']+round((when-times[index])*rate)
        audio.setpos(frame)
        samples=array.array('h',audio.readframes(round(rate*0.04)))[::2]
        rms=math.sqrt(sum(value*value for value in samples)/len(samples))
        if rms<1000:
            return None
        energy={}
        for frequency in (330,440,550,660,770,880,990):
            coefficient=2*math.cos(2*math.pi*frequency/rate)
            q1=q2=0.0
            for value in samples:
                q0=value+coefficient*q1-q2
                q2,q1=q1,q0
            energy[frequency]=q1*q1+q2*q2-coefficient*q1*q2
        return max(energy,key=energy.get)
    for pad in pads:
        now=pad['document']['padUpdate'].get('now')
        if not now:
            continue
        expected=int(now['title'].split(' - ')[1].split()[0])
        start=pad['monotonic']-0.8
        measured=[tone_at(start+i*0.02) for i in range(81)]
        index=next(i for i in range(len(measured)-2)
                   if measured[i:i+3]==[expected]*3)
        assert index>0,('Audio onset predates search window',now)
        onset=start+index*0.02+0.02
        delta=(pad['monotonic']-onset)*1000
        assert abs(delta)<=500,('PAD/audio boundary mismatch',now,delta)
        results.append({'cart':now['cartNumber'],'title':now['title'],
            'recorded_frequency_hz':expected,'PAD_minus_recorded_onset_ms':round(delta,1)})
assert len(results)==14,results
summary={'resolution_ms':20,'updates_checked':len(results),
         'max_absolute_onset_delta_ms':max(abs(x['PAD_minus_recorded_onset_ms']) for x in results),
         'updates':results}
print(json.dumps(summary,indent=2))
if len(sys.argv)>2:
    pathlib.Path(sys.argv[2]).write_text(json.dumps(summary,indent=2))
