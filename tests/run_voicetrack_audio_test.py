#!/usr/bin/env python3
"""Exercise tracker and on-air transitions using an isolated CAE/JACK instance.

Run only in a disposable test environment. Requires a built source tree,
socket-only MariaDB, a rivendell_test_* seed database matching that build,
and jackd/jack_rec. Temporarily replaces the selected local rd.conf and restores
it on exit. Keeps its uniquely named database and WAV captures for inspection.
"""
import argparse
import array
import configparser
import ctypes
import http.server
import json
import math
import os
from pathlib import Path
import re
import signal
import socket
import struct
import subprocess as sp
import threading
import time
import uuid
import wave


class JackVoiceSource:
    """Feed a real CAE recording input; keep speech measurable on the left."""
    def __init__(self):
        self.jack = ctypes.CDLL("libjack.so.0")
        self.callback_type = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_uint, ctypes.c_void_p)
        signatures = {
            "jack_client_open": (ctypes.c_void_p, [ctypes.c_char_p, ctypes.c_uint, ctypes.POINTER(ctypes.c_uint)]),
            "jack_port_register": (ctypes.c_void_p, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_ulong, ctypes.c_ulong]),
            "jack_port_get_buffer": (ctypes.c_void_p, [ctypes.c_void_p, ctypes.c_uint]),
            "jack_set_process_callback": (ctypes.c_int, [ctypes.c_void_p, self.callback_type, ctypes.c_void_p]),
            "jack_get_sample_rate": (ctypes.c_uint, [ctypes.c_void_p]),
            "jack_activate": (ctypes.c_int, [ctypes.c_void_p]),
            "jack_connect": (ctypes.c_int, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p]),
            "jack_client_close": (ctypes.c_int, [ctypes.c_void_p]),
        }
        for name, (result, arguments) in signatures.items():
            function = getattr(self.jack, name)
            function.restype, function.argtypes = result, arguments
        status = ctypes.c_uint()
        self.client = self.jack.jack_client_open(b"voice_recording_test", 1, ctypes.byref(status))
        assert self.client, "Cannot open local JACK voice source"
        self.port = self.jack.jack_port_register(self.client, b"voice", b"32 bit float mono audio", 2, 0)
        assert self.port
        self.rate = self.jack.jack_get_sample_rate(self.client)
        self.position = 0
        self.callback = self.callback_type(self.process)
        assert self.jack.jack_set_process_callback(self.client, self.callback, None) == 0
        assert self.jack.jack_activate(self.client) == 0
        assert self.jack.jack_connect(self.client, b"voice_recording_test:voice", b"rivendell_0:record_0L") == 0

    def process(self, frames, unused):
        buffer = (ctypes.c_float * frames).from_address(self.jack.jack_port_get_buffer(self.port, frames))
        for index in range(frames):
            buffer[index] = .24 * math.sin(2 * math.pi * 440 * (self.position + index) / self.rate)
        self.position += frames
        return 0

    def close(self):
        self.jack.jack_client_close(self.client)


class UnavailableWaveform(http.server.BaseHTTPRequestHandler):
    """Keep synchronous peak/hash requests local without pretending to run rdxport."""
    protocol_version = "HTTP/1.1"  # Honor libcurl's Expect: 100-continue immediately.

    def do_POST(self):
        self.rfile.read(int(self.headers.get("Content-Length", "0")))
        self.send_response(404)
        self.send_header("Content-Length", "0")
        self.end_headers()

    def log_message(self, *unused):
        pass


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--socket", type=Path, required=True)
    parser.add_argument("--seed", required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--mode", choices=("tracker", "airplay", "airplay-overlap", "record-tracker", "record-airplay"))
    parser.add_argument("--voice-end", type=int)
    parser.add_argument("--voice-segue-end", type=int,
                        help="Place the voice's segue-end marker independently of its audio end")
    parser.add_argument("--music-post", type=int, default=2000)
    parser.add_argument("--drag-incoming-pixels", type=int, default=0)
    args = parser.parse_args()
    assert args.voice_end is None or 1000 <= args.voice_end <= 60000
    assert -50 <= args.drag_incoming_pixels <= 50
    assert not args.drag_incoming_pixels or (args.mode and args.mode.startswith("record-"))
    if args.voice_segue_end is not None:
        assert args.voice_end is not None and 500 < args.voice_segue_end <= args.voice_end
    assert re.fullmatch(r"rivendell_test_[A-Za-z0-9_]+", args.seed)
    assert 0 < args.music_post <= 60000
    music_duration = max(5000, args.music_post + 3000)
    playback_ms = max(8000, (args.voice_end or 4000) + 4000, args.music_post + 6000)
    cfg = Path("/etc/rd.conf")
    original = cfg.read_bytes()
    config = configparser.ConfigParser()
    config.optionxform = str
    config.read_string(original.decode())
    assert config["mySQL"]["Database"].startswith("rivendell_test_")
    assert config["mySQL"]["Hostname"] in ("localhost", "127.0.0.1")
    assert config["AudioStore"]["CaeHostname"] in ("localhost", "127.0.0.1")
    # Refuse to interfere with an already running CAE or JACK server.
    for process in ("caed", "jackd", "jackdbus"):
        assert sp.run(["pgrep", "-x", process], stdout=sp.DEVNULL).returncode == 1, process
    env = dict(os.environ, MYSQL_UNIX_PORT=str(args.socket), QT_QPA_PLATFORM="offscreen",
               no_proxy="localhost,127.0.0.1", NO_PROXY="localhost,127.0.0.1")
    database = "rivendell_test_voice_" + uuid.uuid4().hex[:12]
    args.output.mkdir(parents=True, exist_ok=False)
    mysql = ["mariadb", "--no-defaults", "--protocol=socket",
             "--socket=" + str(args.socket), "-uroot", "-N"]

    def sql(query, db=database):
        return sp.check_output(mysql + [db, "-e", query], env=env, text=True).strip()

    sp.run(mysql + ["-e", "create database `" + database + "`"], env=env, check=True)
    dump = sp.check_output(["mariadb-dump", "--no-defaults", "--protocol=socket",
                            "--socket=" + str(args.socket), "-uroot", args.seed], env=env)
    sp.run(mysql + [database], input=dump, env=env, check=True)
    (args.output / "fixture.json").write_text(json.dumps(
        dict(database=database, seed=args.seed, build=str(args.build),
             schema=sql("select DB from VERSION")), indent=2))
    assert sql("select count(*) from CART where NUMBER in (999996,999997,999998)") == "0"
    assert sql("select count(*) from CUTS where CART_NUMBER in (999996,999997,999998)") == "0"
    station = config["Identity"]["StationName"]
    assert re.fullmatch(r"[A-Za-z0-9_-]+", station)
    sql("update STATIONS set START_JACK='N',HTTP_STATION='localhost' where NAME='" + station + "'")
    # The runner owns JACK and its connections. Never launch copied station
    # startup commands in this disposable fixture.
    sql("delete from JACK_CLIENTS where STATION_NAME='" + station + "'")
    assert sql("select count(*) from USERS where LOGIN_NAME='voice_audio_test'") == "0"
    sql("insert into USERS set LOGIN_NAME='voice_audio_test',PASSWORD=''")
    if args.mode and args.mode.startswith("record-"):
        assert args.voice_end is not None and args.voice_segue_end is None
        assert sql("select count(*) from CART where NUMBER between 999990 and 999994") == "0"
        assert sql("select count(*) from GROUPS where NAME='TSTVOICE'") == "0"
        sql("insert into GROUPS set NAME='TSTVOICE',DEFAULT_LOW_CART=999990,DEFAULT_HIGH_CART=999994,"
            "DEFAULT_CART_TYPE=1,ENFORCE_CART_RANGE='Y',DEFAULT_CUT_LIFE=-1,CUT_SHELFLIFE=-1")
        sql("update SERVICES set TRACK_GROUP='TSTVOICE' where NAME='FGR'")
        sql("update RDLOGEDIT set INPUT_CARD=0,INPUT_PORT=0,OUTPUT_CARD=0,OUTPUT_PORT=0,FORMAT=0,"
            "DEFAULT_CHANNELS=2,ENABLE_SECOND_START='Y',START_CART=0,END_CART=0,"
            "REC_START_CART=0,REC_END_CART=0 where STATION='" + station + "'")
    # A silent preceding cut lets us exercise a third active deck while keeping
    # voice/music captures separately measurable on the alternating output ports.
    for cart, duration, channel in ((999996, 3000, -1), (999997, args.voice_end or 4000, 0), (999998, music_duration, 1)):
        sql("insert into CART set NUMBER=%d,TYPE=1,GROUP_NAME='MUSIC',"
            "TITLE='Synthetic voice post regression',FORCED_LENGTH=%d,AVERAGE_LENGTH=%d,"
            "CUT_QUANTITY=1,PLAY_ORDER=0,VALIDITY=2" % (cart, duration, duration))
        sql("insert into CUTS set CUT_NAME='%d_001',CART_NUMBER=%d,LENGTH=%d,"
            "CODING_FORMAT=0,SAMPLE_RATE=44100,CHANNELS=2,START_POINT=0,END_POINT=%d,"
            "SEGUE_START_POINT=%d,SEGUE_END_POINT=%d,SEGUE_GAIN=0,"
            "TALK_START_POINT=0,TALK_END_POINT=%d,VALIDITY=2" %
            (cart, cart, duration, duration, 500 if channel == 0 else duration,
             duration, args.music_post if channel == 1 else -1))
        with wave.open(str(args.output / (str(cart) + "_001.wav")), "wb") as wav:
            wav.setnchannels(2)
            wav.setsampwidth(2)
            wav.setframerate(44100)
            frames = bytearray()
            for i in range(44100 * duration // 1000):
                value = int(8000 * math.sin(2 * math.pi * (440 + 440 * channel) * i / 44100))
                frames.extend(struct.pack("<hh", value if channel == 0 else 0,
                                          value if channel == 1 else 0))
            wav.writeframes(frames)
    processes = []
    source = None
    http_service = None
    http_thread = None
    log_threads = []

    def launch(command, name, process_env=env):
        if name == "cae.log":
            process = sp.Popen(command, env=process_env, stdout=sp.PIPE,
                               stderr=sp.STDOUT, text=True, start_new_session=True)

            def drain():
                with (args.output / name).open("w") as logfile:
                    for line in process.stdout:
                        logfile.write("%.6f %s" % (time.monotonic(), line))
                        logfile.flush()

            thread = threading.Thread(target=drain, daemon=True)
            thread.start()
            log_threads.append(thread)
            processes.append(process)
            return process
        with (args.output / name).open("w") as logfile:
            process = sp.Popen(command, env=process_env, stdout=logfile,
                               stderr=sp.STDOUT, start_new_session=True)
        processes.append(process)
        return process

    try:
        if args.mode and args.mode.startswith("record-"):
            # RDStation fixes the web-service port at 80. Binding exclusively
            # refuses an existing service; never stop or replace one.
            http_service = http.server.ThreadingHTTPServer(("127.0.0.1", 80), UnavailableWaveform)
            http_thread = threading.Thread(target=http_service.serve_forever, daemon=True)
            http_thread.start()
        config["mySQL"]["Database"] = database
        config["Identity"]["Password"] = uuid.uuid4().hex
        config["Cae"] = {"AudioRoot": str(args.output.resolve())}
        if not config.has_section("Caed"):
            config.add_section("Caed")
        config["Caed"]["EnableMixerLogging"] = "Yes"
        with cfg.open("w") as file:
            config.write(file, space_around_delimiters=False)
        launch(["jackd", "-r", "-d", "dummy", "-r", "44100"], "jack.log")
        time.sleep(1)
        launch([str(args.build / "cae/caed"), "-d"], "cae.log")
        deadline = time.monotonic() + 10
        while True:
            try:
                with socket.create_connection(("127.0.0.1", 5005), timeout=.3):
                    break
            except OSError:
                assert time.monotonic() < deadline, "CAE failed to start"
                time.sleep(.1)
        results = []
        if args.mode and args.mode.startswith("record-"):
            source = JackVoiceSource()
        modes = (args.mode,) if args.mode else ("tracker", "airplay", "airplay-overlap")
        for mode in modes:
            endpoints = (4000,) if mode == "airplay-overlap" else (2000, 2500, 4000)
            if args.voice_end is not None:
                endpoints = (args.voice_end,)
            for endpoint in endpoints:
                name = mode + "-" + str(endpoint)
                capture_path = args.output / (name + ".wav")
                recording = mode.startswith("record-")
                ready_path, go_path = args.output / (name + "-ready.json"), args.output / (name + "-go")
                test_env = dict(env, RD_TEST_DATABASE=database, RD_AUDIO_TEST_MODE=mode,
                                RD_AUDIO_TEST_VOICE_END=str(endpoint),
                                RD_AUDIO_TEST_PLAYBACK_MS=str(playback_ms),
                                RD_AUDIO_TEST_DRAG_PIXELS=str(args.drag_incoming_pixels),
                                RD_AUDIO_TEST_MUSIC_POST=str(args.music_post),
                                RD_AUDIO_TEST_READY_FILE=str(ready_path), RD_AUDIO_TEST_GO_FILE=str(go_path))
                if args.voice_segue_end is not None:
                    test_env["RD_AUDIO_TEST_VOICE_SEGUE_END"] = str(args.voice_segue_end)
                if recording:
                    driver = launch([str(args.build / "tests/voicetrack_audio_test")], name + "-driver.log", test_env)
                    deadline = time.monotonic() + endpoint / 1000 + 20
                    while not ready_path.exists():
                        assert driver.poll() is None, name + " recording driver failed: " + str(driver.returncode)
                        assert time.monotonic() < deadline, name + " recording/save timed out"
                        time.sleep(.05)
                    saved = json.loads(ready_path.read_text())
                    with wave.open(str(args.output / (saved["cut_name"] + ".wav")), "rb") as wav:
                        raw_duration_ms = 1000 * wav.getnframes() / wav.getframerate()
                    assert abs(raw_duration_ms - saved["cut_end_ms"]) < 2, name + " saved end differs from raw recording"
                voice_port = "rivendell_0:playout_1L" if mode in ("airplay-overlap", "record-airplay") else "rivendell_0:playout_0L"
                capture = launch(["jack_rec", "-f", str(capture_path), "-d", str(math.ceil(playback_ms / 1000)), "-b", "16",
                                  voice_port, "rivendell_0:playout_0R"],
                                 name + "-capture.log")
                # Wait for PCM to reach disk, not just for the process to exist.
                # JACK client startup can exceed a fixed sleep under build load.
                deadline = time.monotonic() + 5
                while not capture_path.exists() or capture_path.stat().st_size < 44100:
                    assert capture.poll() is None, "Capture ended before playback"
                    assert time.monotonic() < deadline, "Capture did not start writing PCM"
                    time.sleep(.01)
                if recording:
                    go_path.write_text("play\n")
                else:
                    driver = launch([str(args.build / "tests/voicetrack_audio_test")], name + "-driver.log", test_env)
                assert driver.wait(timeout=playback_ms / 1000 + 3) == 0, name + " driver failed: " + str(driver.returncode)
                assert capture.wait(timeout=10) == 0, name + " capture failed"
                with wave.open(str(capture_path), "rb") as wav:
                    assert wav.getnchannels() == 2 and wav.getsampwidth() == 2
                    rate = wav.getframerate()
                    samples = array.array("h", wav.readframes(wav.getnframes()))
                bounds = []
                for channel in (0, 1):
                    active = [i for i, value in enumerate(samples[channel::2]) if abs(value) > 100]
                    assert active, name + " silent channel " + str(channel)
                    bounds.append((min(active) / rate, max(active) / rate))
                voice_start, voice_end = bounds[0]
                music_start, music_end = bounds[1]
                result = dict(case=name, voice_duration=voice_end - voice_start,
                              voice_audio_end_ms=endpoint,
                              voice_segue_end_ms=args.voice_segue_end if args.voice_segue_end is not None else endpoint,
                              music_delay=music_start - voice_start,
                              voice_after_post=voice_end - music_start - args.music_post / 1000,
                              music_duration=music_end - music_start)
                if recording:
                    result.update(raw_recording_ms=raw_duration_ms, saved_markers=saved,
                                  voice_audio_end_ms=saved["cut_end_ms"],
                                  voice_segue_end_ms=saved["log_segue_end_ms"])
                results.append(result)
                (args.output / "results.json").write_text(json.dumps(
                    dict(database=database, cases=results), indent=2))
                print(json.dumps(result), flush=True)
                expected_voice_ms = min(result["voice_audio_end_ms"], result["voice_segue_end_ms"])
                expected_music_ms = saved["log_segue_start_ms"] - saved["log_start_ms"] if recording else 500
                assert abs(result["voice_duration"] - expected_voice_ms / 1000) < .15, name + " voice cut off"
                assert abs(result["music_delay"] - expected_music_ms / 1000) < .15, name + " transition failed"
                if expected_voice_ms > expected_music_ms + args.music_post:
                    assert result["voice_after_post"] > (expected_voice_ms - expected_music_ms - args.music_post) / 1000 - .2, name + " speech lost after post"
    finally:
        if source is not None:
            source.close()
        for process in reversed(processes):
            if process.poll() is None:
                os.killpg(process.pid, signal.SIGTERM)
                try:
                    process.wait(timeout=3)
                except sp.TimeoutExpired:
                    os.killpg(process.pid, signal.SIGKILL)
                    process.wait()
        cfg.write_bytes(original)
        for thread in log_threads:
            thread.join(timeout=3)
        if http_service is not None:
            http_service.shutdown()
            http_service.server_close()
            http_thread.join()


if __name__ == "__main__":
    main()
