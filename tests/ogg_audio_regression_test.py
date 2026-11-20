#!/usr/bin/env python3
"""Real-audio regression coverage for Rivendell Ogg/Vorbis conversion.

Set RD_OGG_AUDIO_TEST=1 to run this test. It requires a configured rdconvert
with access to the disposable test database, FFmpeg with libvorbis encoding,
and FFprobe. RDCONVERT_CMD may contain a command plus fixed arguments.
"""

import json
import math
import os
import shutil
import shlex
import subprocess
import sys
import tempfile
import wave
from pathlib import Path


RATE = 48000


class TestFailure(RuntimeError):
    pass


def skip(message):
    print(f"SKIP: {message}")
    raise SystemExit(77)


def run(command, binary=False, timeout=120):
    try:
        return subprocess.run(
            command,
            check=True,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=not binary,
            timeout=timeout,
        )
    except subprocess.CalledProcessError as exc:
        detail = exc.stderr if isinstance(exc.stderr, str) else ""
        raise TestFailure(f"command failed ({exc.returncode}): {' '.join(command)}\n{detail}") from exc
    except subprocess.TimeoutExpired as exc:
        raise TestFailure(f"command timed out: {' '.join(command)}") from exc


def converter_command():
    configured = os.environ.get("RDCONVERT_CMD")
    if configured:
        command = shlex.split(configured)
    else:
        command = [os.environ.get("RDCONVERT_BIN", "../utils/rdconvert/rdconvert")]
    if not command:
        skip("RDCONVERT_CMD is empty")
    executable = command[0]
    if os.path.sep in executable:
        if not Path(executable).is_file() or not os.access(executable, os.X_OK):
            skip(f"rdconvert executable is unavailable: {executable}")
    elif shutil.which(executable) is None:
        skip(f"rdconvert executable is unavailable in PATH: {executable}")
    return command


def require_ffmpeg():
    for program in ("ffmpeg", "ffprobe"):
        if shutil.which(program) is None:
            skip(f"{program} is required")
    encoders = run(["ffmpeg", "-hide_banner", "-encoders"]).stdout
    if "libvorbis" not in encoders:
        skip("FFmpeg libvorbis encoder is required")


def write_wav(path, channels, frames):
    """Write deterministic PCM16 with a distinctive final tail."""
    pcm = bytearray()
    for frame in range(frames):
        for channel in range(channels):
            if frame >= frames - 64:
                sample = -30000 + ((frame - (frames - 64)) * 421) + channel * 79
            else:
                sample = int(22000 * math.sin(2.0 * math.pi * (311 + channel * 97) * frame / RATE))
            pcm.extend(int(sample).to_bytes(2, byteorder="little", signed=True))
    with wave.open(str(path), "wb") as output:
        output.setnchannels(channels)
        output.setsampwidth(2)
        output.setframerate(RATE)
        output.writeframes(pcm)
    return bytes(pcm)


def encode_ffmpeg(source, destination):
    run([
        "ffmpeg", "-v", "error", "-xerror", "-y", "-i", str(source),
        "-c:a", "libvorbis", "-q:a", "4", str(destination),
    ])
    if not destination.is_file() or destination.stat().st_size == 0:
        raise TestFailure(f"FFmpeg did not create Ogg input: {destination}")


def ffprobe_audio(path):
    result = run([
        "ffprobe", "-v", "error", "-show_format", "-show_streams", "-of", "json", str(path),
    ])
    try:
        probe = json.loads(result.stdout)
    except json.JSONDecodeError as exc:
        raise TestFailure(f"ffprobe returned invalid JSON for {path}") from exc
    streams = [stream for stream in probe.get("streams", []) if stream.get("codec_type") == "audio"]
    if len(streams) != 1:
        raise TestFailure(f"expected one audio stream in {path}, got {len(streams)}")
    return {"format": probe.get("format", {}), "stream": streams[0]}


def decode_ffmpeg_pcm(path, channels):
    # -xerror makes CRC/decode errors fatal instead of advisory diagnostics.
    result = run([
        "ffmpeg", "-v", "error", "-xerror", "-i", str(path), "-map", "0:a:0",
        "-f", "s16le", "-acodec", "pcm_s16le", "-",
    ], binary=True)
    pcm = result.stdout
    if not isinstance(pcm, bytes):
        raise TestFailure(f"FFmpeg did not return PCM for {path}")
    frame_width = channels * 2
    if len(pcm) % frame_width:
        raise TestFailure(f"decoded PCM for {path} is not frame aligned")
    return pcm


def convert(command, source, destination, channels, start_ms=None, end_ms=None,
            quality=None, destination_format=0):
    arguments = command + [
        f"--destination-file={destination}",
        f"--destination-format={destination_format}",
        f"--destination-channels={channels}",
        f"--destination-sample-rate={RATE}",
    ]
    if start_ms is not None:
        arguments.append(f"--start-point={start_ms}")
    if end_ms is not None:
        arguments.append(f"--end-point={end_ms}")
    if quality is not None:
        arguments.append(f"--quality={quality}")
    arguments.append(str(source))
    environment = os.environ.copy()
    environment["QT_QPA_PLATFORM"] = "offscreen"
    try:
        completed = subprocess.run(
            arguments,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            timeout=120,
            env=environment,
        )
    except subprocess.TimeoutExpired as exc:
        raise TestFailure(f"rdconvert timed out: {' '.join(arguments)}") from exc
    if completed.returncode != 0:
        raise TestFailure(
            f"rdconvert failed ({completed.returncode}): {' '.join(arguments)}\n{completed.stderr}"
        )
    # Do not trust a zero exit status: validate existence and decode below.
    if not destination.is_file() or destination.stat().st_size == 0:
        raise TestFailure(f"rdconvert exited successfully without output: {destination}")


def require_exact_pcm(label, actual, expected, channels):
    frame_width = channels * 2
    if len(actual) != len(expected):
        raise TestFailure(
            f"{label}: expected {len(expected) // frame_width} frames, "
            f"got {len(actual) // frame_width}"
        )
    if actual != expected:
        differing_sample = next(
            (index for index, (left, right) in enumerate(zip(actual, expected)) if left != right),
            None,
        )
        sample_offset = differing_sample - (differing_sample % 2)
        actual_sample = int.from_bytes(actual[sample_offset:sample_offset + 2],
                                       byteorder="little", signed=True)
        expected_sample = int.from_bytes(expected[sample_offset:sample_offset + 2],
                                         byteorder="little", signed=True)
        raise TestFailure(
            f"{label}: PCM differs at byte {differing_sample} "
            f"(actual {actual_sample}, expected {expected_sample})"
        )


def require_decoder_equivalent(label, actual, expected, channels):
    """Allow the one-LSB rounding difference between libvorbis and FFmpeg."""
    frame_width = channels * 2
    if len(actual) != len(expected):
        raise TestFailure(
            f"{label}: expected {len(expected) // frame_width} frames, "
            f"got {len(actual) // frame_width}"
        )
    for offset in range(0, len(actual), 2):
        actual_sample = int.from_bytes(actual[offset:offset + 2],
                                       byteorder="little", signed=True)
        expected_sample = int.from_bytes(expected[offset:offset + 2],
                                         byteorder="little", signed=True)
        if abs(actual_sample-expected_sample)>1:
            raise TestFailure(
                f"{label}: PCM differs by more than one quantization level at "
                f"sample {offset // 2} (actual {actual_sample}, "
                f"expected {expected_sample})"
            )


def same_packet_window(path):
    """Return a whole-millisecond range strictly inside one Vorbis packet."""
    result = run([
        "ffprobe", "-v", "error", "-select_streams", "a:0", "-show_packets",
        "-show_entries", "packet=pts_time,duration_time", "-of", "json", str(path),
    ])
    packets = json.loads(result.stdout).get("packets", [])
    for packet in packets:
        if "pts_time" not in packet or "duration_time" not in packet:
            continue
        start = float(packet["pts_time"])
        end = start + float(packet["duration_time"])
        first_ms = math.ceil((start + 0.001) * 1000.0)
        last_ms = math.floor((end - 0.001) * 1000.0)
        if last_ms - first_ms >= 2:
            return first_ms, first_ms + 1
    raise TestFailure(f"could not select a same-packet range from {path}")


def decode_case(command, directory, name, channels, frames, ranges):
    source_wav = directory / f"{name}.wav"
    source_ogg = directory / f"{name}.ogg"
    write_wav(source_wav, channels, frames)
    encode_ffmpeg(source_wav, source_ogg)
    if source_ogg.read_bytes().count(b"OggS") < (4 if ranges else 2):
        raise TestFailure(f"{name}: Ogg fixture does not have the required pages")

    input_probe = ffprobe_audio(source_ogg)
    if input_probe["stream"].get("codec_name") != "vorbis":
        raise TestFailure(f"{name}: fixture is not Vorbis")
    reference = decode_ffmpeg_pcm(source_ogg, channels)
    full_wav = directory / f"{name}-full.wav"
    convert(command, source_ogg, full_wav, channels)
    actual = decode_ffmpeg_pcm(full_wav, channels)
    require_decoder_equivalent(f"{name} full decode",actual,reference,channels)

    if not ranges:
        return
    range_specs = [
        (217, 1049, "nonpacket"),
        (*same_packet_window(source_ogg), "same-packet"),
    ]
    for start_ms, end_ms, label in range_specs:
        start_frame = start_ms * RATE // 1000
        end_frame = end_ms * RATE // 1000
        expected = actual[start_frame * channels * 2:end_frame * channels * 2]
        output = directory / f"{name}-{label}.wav"
        convert(command, source_ogg, output, channels, start_ms, end_ms)
        require_exact_pcm(
            f"{name} {label} range {start_ms}-{end_ms}ms",
            decode_ffmpeg_pcm(output, channels), expected, channels,
        )


def encode_case(command, directory, name, channels, frames, quality):
    source = directory / f"{name}-encode.wav"
    output = directory / f"{name}-encoded.ogg"
    expected = write_wav(source, channels, frames)
    convert(command, source, output, channels, quality=quality,
            destination_format=5)
    probe = ffprobe_audio(output)
    format_name = probe["format"].get("format_name", "")
    if "ogg" not in format_name or probe["stream"].get("codec_name") != "vorbis":
        raise TestFailure(f"{name}: rdconvert output is not Ogg/Vorbis")
    decoded = decode_ffmpeg_pcm(output, channels)
    # libvorbis at its documented low quality output has a leading short packet
    # that FFmpeg omits, while libvorbis preserves every granule.  Decode it
    # through the production path to prove final-frame preservation there;
    # FFmpeg remains the independent CRC and compatibility decoder.
    roundtrip = directory / f"{name}-roundtrip.wav"
    convert(command, output, roundtrip, channels)
    roundtrip_pcm = decode_ffmpeg_pcm(roundtrip, channels)
    if len(roundtrip_pcm) != len(expected):
        raise TestFailure(
            f"{name} quality {quality}: encoded Ogg lost final samples; expected {len(expected) // (channels * 2)} "
            f"frames, got {len(roundtrip_pcm) // (channels * 2)}"
        )
    if quality > 0 and len(decoded) != len(expected):
        raise TestFailure(
            f"{name} quality {quality}: FFmpeg decoded {len(decoded) // (channels * 2)} frames; "
            f"expected {len(expected) // (channels * 2)}"
        )
    duration = float(probe["format"].get("duration", "nan"))
    expected_duration = frames / RATE
    if not math.isfinite(duration) or abs(duration - expected_duration) > (1.0 / RATE):
        raise TestFailure(f"{name} quality {quality}: expected duration {expected_duration}, got {duration}")
    return output.stat().st_size


def main():
    if os.environ.get("RD_OGG_AUDIO_TEST") != "1":
        skip("set RD_OGG_AUDIO_TEST=1 with a disposable rdconvert database")
    require_ffmpeg()
    command = converter_command()
    with tempfile.TemporaryDirectory(prefix="rivendell-ogg-audio-") as temporary:
        directory = Path(temporary)
        # Two seconds catches the historical valid-input truncation. The long
        # fixture spans several Ogg pages and exercises both trim paths.
        decode_case(command, directory, "mono-short", 1, RATE * 2, False)
        decode_case(command, directory, "stereo-long", 2, RATE * 8, True)
        # Verify the UI quality scale maps 0, 5 and 10 into accepted Vorbis
        # qualities without losing the final granule's samples.
        quality_0_size = encode_case(command, directory, "mono-quality-0", 1,
                                     RATE * 2, 0)
        encode_case(command, directory, "mono-quality-minus-1", 1,
                    RATE * 2, -1)
        encode_case(command, directory, "stereo-quality-5", 2, RATE * 8, 5)
        quality_10_size = encode_case(command, directory, "mono-quality-10", 1,
                                      RATE * 2, 10)
        if quality_0_size == quality_10_size:
            raise TestFailure("quality 0 and 10 produced identical Ogg sizes")
    print("PASS: Ogg/Vorbis rdconvert real-audio regression")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except TestFailure as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        raise SystemExit(1)
