#!/usr/bin/env python3
"""Supervised Debian update for the main Rivendell desktop.

Run --check first. Only --apply installs packages and controls playout.
See docs/cybercomp-cutover.md for the operator procedure.
"""
import argparse
from datetime import datetime
import os
from pathlib import Path
import re
import signal
import socket
import subprocess as sp
import sys
import time
from typing import NamedTuple


SUDO = ("sudo", "-n")
JOURNAL = (*SUDO, "journalctl", "-b", "-q", "--no-pager", "-o", "cat")
ROUTES = "/usr/local/libexec/rivendell-audio-routing.py"
PLAYOUT = {"rivendell_0:playout_0L", "rivendell_0:playout_0R"}
AUTO, MANUAL = 2, 3


def report(message):
    print(datetime.now().isoformat(timespec="milliseconds"), message,
          flush=True)


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def output(*args, optional=False):
    result = sp.run(args, text=True, stdout=sp.PIPE, timeout=3)
    if optional and result.returncode == 1:
        return ""
    result.check_returncode()
    return result.stdout.strip()


def wait_for(description, check, seconds):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        result = check()
        if result and time.monotonic() < deadline:
            return result
        time.sleep(0.1)
    raise RuntimeError("Timed out waiting for " + description)


def pid(name, parent=None):
    options = ("-P", parent) if parent else ("-u", str(os.getuid()))
    value = output("pgrep", "-x", *options, name, optional=True)
    require(not value or value.isdigit(), "Multiple processes for " + name)
    return value


def service():
    fields = output("systemctl", "show", "rivendell", "-p", "ActiveState",
                    "-p", "InvocationID", "-p", "MainPID")
    unit = dict(line.split("=", 1) for line in fields.splitlines())
    if (unit["ActiveState"] == "active" and unit["MainPID"] != "0"
            and re.fullmatch("[0-9a-f]{32}", unit["InvocationID"])):
        return unit["InvocationID"], unit["MainPID"]


def engine(previous=None):
    # A Type=simple unit goes active before rdservice's startup delay.
    # kill -0 from the desktop user also fails for a *running* root daemon.
    current = service()
    if not current or (previous and current[0] == previous[0]):
        return
    invocation, parent = current
    cae, ripc = pid("caed", parent), pid("ripcd", parent)
    if not cae or not ripc:
        return

    # Both daemons bind before initialization is complete.
    for process, message in ((cae, "cae started"), (ripc, "started")):
        if not output(*JOURNAL, "_SYSTEMD_INVOCATION_ID=" + invocation,
                      "_PID=" + process, "-n1", "-g", "^" + message + "$",
                      optional=True):
            return
    sockets = output(*SUDO, "ss", "-Hltpn",
                     "( sport = :5005 or sport = :5006 )").splitlines()
    for port, process in ((5005, cae), (5006, ripc)):
        if not any(f":{port} " in s and f"pid={process}," in s
                   for s in sockets):
            return
    ports = set(output("jack_lsp", optional=True).splitlines())
    if PLAYOUT <= ports and service() == current:
        return current, ports


def routes_ready():
    return bool(output("python3", ROUTES, "--check", optional=True))


class State(NamedTuple):
    log: str
    line: int
    id: int
    running: str
    mode: int


def sql(query):
    rows = output(*SUDO, "mariadb", "-NB", "Rivendell", "-e", query)
    require(rows and "\n" not in rows, "Missing or ambiguous log row")
    return rows.split("\t")


def state():
    log, line, key, running, mode = sql("""
        SELECT m.CURRENT_LOG,m.LOG_LINE,m.LOG_ID,m.RUNNING,o.OP_MODE
        FROM LOG_MACHINES m JOIN LOG_MODES o USING(STATION_NAME,MACHINE)
        WHERE m.STATION_NAME='rivendell' AND m.MACHINE=0
        AND NOT EXISTS (SELECT 1 FROM LOG_MACHINES
          WHERE STATION_NAME='rivendell' AND MACHINE IN (1,2)
          AND RUNNING='Y')""")
    require(re.fullmatch(r"[\w.-]+", log) and log != "NULL",
            "Expected a station log with a simple name")
    return State(log, int(line), int(key), running, int(mode))


def audio_pair(now):
    # A held-over event can offset the live index from the saved COUNT.
    values = sql(f"""
        SELECT a.CART_NUMBER,b.COUNT,b.LINE_ID,b.CART_NUMBER
        FROM LOG_LINES a JOIN LOG_LINES b ON b.LOG_NAME=a.LOG_NAME
          AND b.COUNT=a.COUNT+1
        JOIN CART c ON c.NUMBER=b.CART_NUMBER AND c.TYPE=1
        WHERE a.LOG_NAME='{now.log}' AND a.LINE_ID={now.id}
          AND a.TYPE=0 AND b.TYPE=0""")
    return tuple(map(int, values))


def event(action, line, cart):
    return (rf"^log engine: {action}: Line: +{line} +Cart: +{cart} "
            rf"+Cut: +([0-9]+) .*Serial: +([0-9]+) ")


def journal_position():
    cursor = output(*JOURNAL, "-n0", "--show-cursor")
    require(cursor.startswith("-- cursor: "), "Missing journal cursor")
    return "--after-cursor=" + cursor.split()[-1]


def messages(air, pattern, *filters):
    # -g with -n1 reads backwards, including when a cursor was supplied.
    options = filters or ("-n1",)
    return output(*JOURNAL, "_PID=" + air, *options, "-g", pattern,
                  optional=True)


def wait_for_end(air, now, pair):
    cart, line, key, upcoming = pair
    start = event("started audio cart", now.line, cart)
    last = messages(air, "^log engine: started audio cart:")
    match = re.search(start, last)
    require(match, "Cannot confirm current audio cart")
    cut, serial = match.groups()
    after = journal_position()
    finish = event("finished event", now.line, cart)

    def ended():
        current = state()
        if current == now:
            return False
        require((current.log, current.id, current.running, current.mode)
                == (now.log, key, "N", MANUAL), "Unexpected log transition")
        return True

    def finished():
        # CleanupEvent can report serial zero after the deck resets.
        done = re.search(finish, messages(air, finish, after))
        return (done and done[1] == cut and done[2] in ("0", serial))

    require(state() == now, "Current event changed before monitoring")
    report(f"Waiting for cart {cart} to end in Manual")
    wait_for("stopped log", ended, 3600)
    wait_for("matching finish", finished, 3)
    require(pid("rdairplay") == air and audio_pair(now) == pair and ended(),
            "RDAirPlay or saved log changed")
    report(f"Resume {now.log} row {line}, ID {key}, cart {upcoming}")


def launch(name, *args):
    with open(name + ".log", "ab") as log:
        return sp.Popen(["/usr/bin/" + name, *args], cwd=Path.home(),
                        start_new_session=True, stdin=sp.DEVNULL,
                        stdout=log, stderr=sp.STDOUT)


def reconnect_stereo(old, ports):
    if any(re.fullmatch(rf"stereo_tool\.C\.{old}\.\d+:in_000", port)
           for port in ports):
        return
    # JACK can disappear while the old Stereo Tool window stays open.
    current = pid("stereo_tool")
    if current == old:
        os.kill(int(old), signal.SIGTERM)
        wait_for("detached Stereo Tool to exit",
                 lambda: not pid("stereo_tool"), 4)
    if not pid("stereo_tool"):
        launch("stereo_tool")


def rml(command):
    output("rmlsend", "--to-host=127.0.0.1", "--to-port=5859", command)


def resume(now, pair, previous, stereo):
    replacement, ports = wait_for("new CAE, RIPC and JACK",
                                  lambda: engine(previous), 35)
    report("New audio engine ready")
    require(audio_pair(now) == pair, "Saved log changed during install")
    _, line, key, cart = pair
    target = State(now.log, line, key, "N", MANUAL)
    reconnect_stereo(stereo, ports)
    checked = engine(previous)
    require(not pid("rdairplay") and checked and checked[0] == replacement,
            "Unexpected RDAirPlay or lost audio engine")
    after = journal_position()
    client = launch("rdairplay", f"--log1={now.log}:{line}")
    air = str(client.pid)

    def ready():
        require(client.poll() is None and service() == replacement,
                "RDAirPlay or service exited")
        loaded = "^loaded log '" + re.escape(now.log) + "' in Main Log$"
        return (messages(air, loaded, after) and state() == target
                and routes_ready())

    wait_for("loaded log, saved ID and audio routes", ready, 20)
    rml("PM 2 1!")
    auto = target._replace(mode=AUTO)
    wait_for("Automatic mode on the queued cart",
             lambda: state() == auto, 3)
    require(client.poll() is None and service() == replacement
            and routes_ready() and state() == auto,
            "Client, service, routes or queue changed before Play")
    rml("PN 1!")
    started = event("started audio cart", line, cart)
    playing = auto._replace(running="Y")
    wait_for("playback of the queued cart",
             lambda: messages(air, started, after) and state() == playing, 5)
    require(routes_ready(), "Audio routing lost after Play")
    report(f"Automatic, confirmed cart {cart} playing")


def aux_modes():
    values = sql("""
        SELECT GROUP_CONCAT(OP_MODE ORDER BY MACHINE) FROM LOG_MODES
        WHERE STATION_NAME='rivendell' AND MACHINE IN (1,2)""")
    require(re.fullmatch("[123],[123]", values[0]), "Check Aux log modes")
    return values[0].split(",")


def packages():
    names = {"rivendell" + suffix for suffix in
             ("", "-dev", "-importers", "-opsguide", "-select",
              "-webapi", "-webget")}
    files = sorted(Path.cwd().glob("*.deb"))
    manifest = Path("SHA256SUMS").read_text().splitlines()
    require(len(files) == len(manifest) == len(names) and
            {p.name for p in files} == {s[66:] for s in manifest},
            "Expected a complete seven-package release and SHA256SUMS")
    sp.run(["sha256sum", "--check", "--strict", "--quiet", "SHA256SUMS"],
           check=True)
    versions = set()
    for path in files:
        name = output("dpkg-deb", "-f", path, "Package")
        require(name in names, "Unexpected or duplicate package " + name)
        names.remove(name)
        versions.add(output("dpkg-deb", "-f", path, "Version"))
    require(len(versions) == 1, "Mixed package versions")
    version = versions.pop()
    installed = output("dpkg-query", "-W", "-f=${Version}", "rivendell")
    compare = ["dpkg", "--compare-versions", version, "gt", installed]
    require(sp.run(compare).returncode == 0,
            "Delivery must be newer than " + installed)
    command = [*SUDO, "env", "DEBIAN_FRONTEND=noninteractive", "dpkg",
               "--force-confold"]
    sp.run([*command, "--dry-run", "-i", *files], check=True)
    report(f"Staged {installed} -> {version}")
    return [*command, "-i", *files]


def cutover(install):
    air, stereo = pid("rdairplay"), pid("stereo_tool")
    baseline = engine()
    require(air and stereo and baseline and routes_ready(),
            "Check RDAirPlay, Stereo Tool, CAE, RIPC and routing")
    previous, _ = baseline
    now = state()
    report(f"Engine and routes ready, {now.log} ID {now.id}, "
           f"running={now.running}, mode={now.mode}")
    if not install:
        return

    require(now.running == "Y" and now.mode == MANUAL,
            "Begin in Manual while a single audio cart is playing")
    auxiliary = aux_modes()
    pair = audio_pair(now)
    wait_for_end(air, now, pair)
    require(service() == previous, "Service changed before install")
    os.kill(int(air), signal.SIGTERM)
    wait_for("RDAirPlay exit", lambda: not pid("rdairplay"), 4)
    report("Installing packages")
    with open("install.log", "ab") as log:
        sp.run(install, stdout=log, stderr=sp.STDOUT, check=True)
    resume(now, pair, previous, stereo)

    # Unified mode can start both idle Aux logs in the main log's mode.
    for index, mode in enumerate(aux_modes()):
        if mode != auxiliary[index]:
            rml(f"PM {auxiliary[index]} {index + 2}!")
    wait_for("previous Aux modes", lambda: aux_modes() == auxiliary, 3)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_mutually_exclusive_group(required=True)
    modes.add_argument("--check", action="store_true",
                       help="inspect running station without changing it")
    modes.add_argument("--apply", type=Path, metavar="DIRECTORY",
                       help="install a staged release at a Manual stop")
    args = parser.parse_args()
    require(socket.gethostname() == "rivendell" and os.getuid() == 1000
            and Path.home() == Path("/home/rd"), "Run as rd on rivendell")
    os.umask(0o077)
    os.environ.update(DISPLAY=":0", XAUTHORITY="/home/rd/.Xauthority",
                      XDG_RUNTIME_DIR="/run/user/1000",
                      DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/1000/bus",
                      LANG="en_US.UTF-8", JACK_PROMISCUOUS_SERVER="audio",
                      JACK_NO_START_SERVER="1")
    if args.check:
        cutover(None)
    else:
        os.chdir(args.apply)
        cutover(packages())


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, RuntimeError, sp.SubprocessError) as exc:
        sys.exit(f"Cutover halted. Check playout and logs. {exc}")
