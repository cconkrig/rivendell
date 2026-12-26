#!/usr/bin/env python3
"""Run playback regressions with private networking and a test database."""
import array
import math
import signal
import wave
import json
import os
from pathlib import Path
import subprocess as sp
import sys
import time
import uuid

build=Path(sys.argv[1]).resolve()
if not str(build).startswith('/tmp/rivendell-position-'):
    raise SystemExit('Expected a disposable /tmp/rivendell-position-* build.')
if '--inside' not in sys.argv:
    env=dict(os.environ,
        RD_POSITION_PARENT_NETNS=os.readlink('/proc/self/ns/net'))
    result=sp.run(['unshare','--mount','--net','--ipc','--pid','--fork',
        '--mount-proc','--propagation','private',sys.executable,__file__,
        str(build),'--inside',
        *[arg for arg in ('--audio','--updates') if arg in sys.argv]],env=env)
    raise SystemExit(result.returncode)
parent_netns=os.environ['RD_POSITION_PARENT_NETNS']
assert os.readlink('/proc/self/ns/net')!=parent_netns
sp.run(['ip','link','set','lo','up'],check=True)
interfaces=json.loads(sp.check_output(['ip','-j','link']))
assert [x['ifname'] for x in interfaces]==['lo']
assert json.loads(sp.check_output(['ip','-j','route']))==[]
work=build/('position-fixture-'+uuid.uuid4().hex[:8])
work.mkdir()
(work/'data').mkdir()
(work/'audio').mkdir()
name='rivendell_test_position'
conf=work/'rd.conf'
conf.write_text(f"""[Identity]
StationName=position-lab
Password=isolated-position-fixture
[mySQL]
Hostname=127.0.0.1
Loginname=position_test
Password=local-fixture-only
Database={name}
Driver=QMYSQL
[Cae]
AudioRoot={work}/audio
[Tuning]
UseRealtime=No
""")
sp.run(['mount','--bind',str(conf),'/etc/rd.conf'],check=True)
env=dict(os.environ,QT_QPA_PLATFORM='offscreen',RD_TEST_DATABASE=name,
         TZ='America/New_York',NO_PROXY='*',no_proxy='*')
sock=work/'mysql.sock'
log=(work/'database.log').open('w')
sp.run(['mariadb-install-db','--user=root','--datadir='+str(work/'data'),
        '--auth-root-authentication-method=normal','--skip-test-db'],
       stdout=log,stderr=sp.STDOUT,check=True)
db=sp.Popen(['mariadbd','--user=root','--datadir='+str(work/'data'),
    '--socket='+str(sock),'--pid-file='+str(work/'mysql.pid'),
    '--bind-address=127.0.0.1','--port=3306','--skip-name-resolve',
    '--innodb-buffer-pool-size=64M'],stdout=log,stderr=sp.STDOUT)
def sql(text,use=False):
    result=sp.run(['mariadb','--no-defaults','--socket='+str(sock),'-uroot',
        *([name] if use else [])],input=text,text=True,capture_output=True)
    if result.returncode:
        raise RuntimeError(result.stderr)
    return result.stdout
try:
    for attempt in range(100):
        if db.poll() is not None:
            raise RuntimeError('Private database failed: '+str(work))
        try:
            sql('select 1;')
            break
        except RuntimeError:
            time.sleep(.1)
    else:
        raise RuntimeError('Private database did not become ready.')
    sql(f"create database {name}; create user 'position_test'@'127.0.0.1' "
        "identified by 'local-fixture-only'; grant all on "+name+
        ".* to 'position_test'@'127.0.0.1';")
    sp.run([str(build/'utils/rddbmgr/rddbmgr'),'--create',
            '--station-name=position-lab'],env=env,check=True)
    def versions():
        return sql("select VERSION.DB,CYBERCOMP_VERSION.DB from VERSION "
                   "cross join CYBERCOMP_VERSION;",True).splitlines()[1:]
    assert versions()==['377\t3']
    sql("drop table CYBERCOMP_AIRPLAY;update CYBERCOMP_VERSION set DB=2;",True)
    manager=[str(build/'utils/rddbmgr/rddbmgr'),'--modify']
    sp.run(manager,env=env,check=True)
    assert versions()==['377\t3']
    sql("insert into CYBERCOMP_AIRPLAY values ('other-station',750);",True)
    sp.run(manager,env=env,check=True)
    saved=sql("select AUTO_SEGUE_FADE from CYBERCOMP_AIRPLAY;",True)
    assert saved.splitlines()[1:]==['750']
    sql("update STATIONS set IPV4_ADDRESS='127.0.0.1',"
        "HTTP_STATION='localhost',CAE_STATION='localhost' "
        "where NAME='position-lab';"
        "insert ignore into `GROUPS` (NAME,DESCRIPTION,ENABLE_NOW_NEXT) "
        "values ('TEST','Position fixture','Y');"
        "insert ignore into SERVICES (NAME,DESCRIPTION) "
        "values ('TEST','Position fixture');"
        "insert into LOGS (NAME,SERVICE,LOG_EXISTS,NEXT_ID,ORIGIN_USER,"
        "ORIGIN_DATETIME,MODIFIED_DATETIME,AUTO_REFRESH) values "
        "('position-fixture','TEST','Y',2,'user',NOW(),NOW(),'Y');",True)
    for i in range(2):
        cart=810010+i
        sql(f"insert into CART (NUMBER,TYPE,GROUP_NAME,TITLE,ARTIST,"
            f"FORCED_LENGTH,AVERAGE_LENGTH,CUT_QUANTITY,VALIDITY) values "
            f"({cart},1,'TEST','Position Song {i}','Fixture',"
            "241110,241110,1,2);"
            f"insert into CUTS (CUT_NAME,CART_NUMBER,DESCRIPTION,LENGTH,"
            f"START_POINT,END_POINT,SEGUE_START_POINT,SEGUE_END_POINT,"
            f"SAMPLE_RATE,CHANNELS,VALIDITY) values "
            f"('{cart}_001',{cart},'Cut 001',241110,548,241658,"
            f"235546,241293,44100,2,2);"
            f"insert into LOG_LINES (LOG_NAME,LINE_ID,COUNT,TYPE,SOURCE,"
            f"CART_NUMBER,TIME_TYPE,TRANS_TYPE) values "
            f"('position-fixture',{i},{i},0,0,{cart},0,0);",True)
    print('ISOLATION: loopback only; private MariaDB; synthetic carts',
          flush=True)
    results=[]
    for test in ('play_deck_position_test','rdlogplay_load_gate_test',
                 'rdcae_protocol_test','voicetrack_transition_test',
                 'timed_pad_test'):
        result=sp.run([str(build/'tests'/test)],env=env)
        results.append((test,result.returncode))
    if '--updates' in sys.argv:
        from check_log_updates import check_updates
        check_updates(build,work,env,sql)
        results.append(('log_update_test',0))
    if '--audio' in sys.argv:
        audio_processes=[]
        handles=[]
        def launch(command,filename):
            handle=(work/filename).open('w')
            handles.append(handle)
            proc=sp.Popen(command,env=env,stdout=handle,stderr=sp.STDOUT)
            audio_processes.append(proc)
            return proc
        try:
            sp.run(['mount','-t','tmpfs','-o','mode=1777','tmpfs','/dev/shm'],
                   check=True)
            server='position-'+work.name
            env.update(JACK_DEFAULT_SERVER=server,
                       RD_POSITION_AUDIO_ISOLATED='yes')
            sql("update STATIONS set JACK_PORTS=2,START_JACK='N',"
                "JACK_SERVER_NAME='"+server+
                "' where NAME='position-lab';",True)
            sql("update CUTS set CHANNELS=1,SAMPLE_RATE=48000 "
                "where CART_NUMBER=810010;",True)
            with wave.open(str(work/'audio/810010_001.wav'),'wb') as out:
                out.setnchannels(1)
                out.setsampwidth(2)
                out.setframerate(48000)
                out.writeframes(bytes(round(.548*48000)*2))
                for frequency,msecs in ((440,1000),(880,238110),(1320,2000)):
                    period=array.array('h',
                        (round(6000*math.sin(2*math.pi*frequency*n/48000))
                         for n in range(48000))).tobytes()
                    frames=msecs*48
                    while frames:
                        count=min(frames,48000)
                        out.writeframes(period[:count*2])
                        frames-=count
            jack=launch(['jackd','--no-realtime','--name',server,'-d','dummy',
                         '-r','48000','-p','1024','-w','21333',
                         '-C','2','-P','2'],
                        'jack.log')
            time.sleep(2)
            cae=launch([str(build/'cae/caed'),'--skip-service-check','-d'],
                       'cae.log')
            for attempt in range(100):
                ports=sp.run(['jack_lsp'],env=env,capture_output=True,
                             text=True)
                if 'rivendell_0:playout_0L' in ports.stdout:
                    break
                time.sleep(.1)
            else:
                raise RuntimeError('Private CAE audio ports did not appear.')
            capture=launch(['jack_rec','-f',str(work/'full-song.wav'),
                '-d','246','-b','16','rivendell_0:playout_0L',
                'rivendell_0:playout_0R'],'capture.log')
            time.sleep(1)
            with (work/'audio-driver.log').open('w') as output:
                result=sp.run([str(build/'tests/play_deck_reuse_audio_test')],
                    env=env,stdout=output,stderr=sp.STDOUT,timeout=255)
            print((work/'audio-driver.log').read_text(),flush=True)
            if result.returncode:
                raise RuntimeError(
                    'Full-song audio driver failed: '+str(work))
            capture.wait(timeout=15)
            with wave.open(str(work/'full-song.wav'),'rb') as audio:
                rate=audio.getframerate()
                channels=audio.getnchannels()
                first=last=None
                frame=0
                while True:
                    data=audio.readframes(4096)
                    if not data:
                        break
                    samples=array.array('h',data)
                    for i in range(0,len(samples),channels):
                        if abs(samples[i])>500:
                            position=frame+i//channels
                            if first is None:
                                first=position
                            last=position
                    frame+=len(samples)//channels
                assert first is not None
                duration=(last-first)/rate
                assert 240.9<duration<241.3,duration
                def dominant(start,frequencies):
                    audio.setpos(round(start*rate))
                    samples=audio.readframes(rate//5)
                    data=array.array('h',samples)[::channels]
                    energy={}
                    for frequency in frequencies:
                        coeff=2*math.cos(2*math.pi*frequency/rate)
                        q1=q2=0.
                        for value in data:
                            q0=value+coeff*q1-q2
                            q2,q1=q1,q0
                        energy[frequency]=q1*q1+q2*q2-coeff*q1*q2
                    return max(energy,key=energy.get)
                opening=dominant(first/rate+.2,(440,880,1320))
                ending=dominant(last/rate-.5,(440,880,1320))
                assert opening==440,(opening,first/rate)
                assert ending==1320,(ending,last/rate)
            analysis=dict(audible_duration_seconds=duration,
                          opening_hz=opening,ending_hz=ending,
                          expected_duration_seconds=241.110,
                          live_system_access=False)
            (work/'audio-analysis.json').write_text(
                json.dumps(analysis,indent=2))
            print('RECORDED AUDIO: '+json.dumps(analysis),flush=True)
        finally:
            for proc in reversed(audio_processes):
                if proc.poll() is None:
                    proc.send_signal(signal.SIGINT)
                    try:
                        proc.wait(timeout=5)
                    except sp.TimeoutExpired:
                        proc.kill()
                        proc.wait()
            for handle in handles:
                handle.close()
    print(json.dumps({'tests':results,'fixture':str(work),
                      'live_system_access':False}),flush=True)
    raise SystemExit(0 if all(code==0 for _,code in results) else 1)
finally:
    db.terminate()
    try:
        db.wait(timeout=10)
    except sp.TimeoutExpired:
        db.kill()
        db.wait()
    log.close()
