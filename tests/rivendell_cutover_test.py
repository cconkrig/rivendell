#!/usr/bin/env python3
"""Offline replay of the December 22 cutover. Never run station commands."""
from pathlib import Path
import re
import sys
import unittest
from unittest.mock import Mock, call, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import rivendell_cutover as rd


LOG = "FGR-2026_12_22"
LIVE = rd.State(LOG, 638, 773, "Y", rd.MANUAL)
STOPPED = rd.State(LOG, 639, 774, "N", rd.MANUAL)
LOADED = STOPPED._replace(line=638)
AUTO = LOADED._replace(mode=rd.AUTO)
PAIR = (10539, 638, 774, 45033)
OLD = ("a" * 32, "100")
NEW = ("b" * 32, "200")
START = ("log engine: started audio cart: Line: 638  Cart: 10539  "
         "Cut: 1 Pos: 0  Serial: 25393  Card: 0  Port: 0")
END = ("log engine: finished event: Line: 638  Cart: 10539  "
       "Cut: 1  Serial: 0  Card: 0  Port: 0")


class CutoverTest(unittest.TestCase):
    def mock(self, name, **kwargs):
        obj = patch.object(rd, name, **kwargs)
        self.addCleanup(obj.stop)
        return obj.start()

    def setUp(self):
        self.mock("os")
        self.mock("sp")
        self.mock("report")
        self.clock = self.mock("time")
        self.seconds = 0
        self.clock.monotonic.side_effect = lambda: self.seconds
        self.clock.sleep.side_effect = self.advance
        self.command = self.mock("output", side_effect=self.station)
        self.state = self.mock("state", return_value=LOADED)
        self.pair = self.mock("audio_pair", return_value=PAIR)
        self.launch = self.mock("launch", return_value=Mock(pid=321))
        self.launch.return_value.poll.return_value = None
        self.rml = self.mock("rml")
        self.unit = NEW
        self.messages = {"201": "cae started", "202": "started"}
        self.sockets = ('*:5005 users:(("caed",pid=201,fd=11))\n'
                        '*:5006 users:(("ripcd",pid=202,fd=10))')
        self.ports = set(rd.PLAYOUT)
        self.ports.add("stereo_tool.C.101.2:in_000")
        self.finish = END
        self.healthy = True
        self.loaded = True
        self.air = ""

    def advance(self, seconds):
        self.seconds += seconds

    def station(self, *args, **kwargs):
        if args[0] == "systemctl":
            invocation, main = self.unit
            return (f"ActiveState=active\nMainPID={main}\n"
                    f"InvocationID={invocation}")
        if args[0] == "pgrep":
            if args[-1] in ("caed", "ripcd"):
                self.assertEqual(args[2:4], ("-P", self.unit[1]))
            return {"caed": "201", "ripcd": "202", "rdairplay": self.air,
                    "stereo_tool": "101"}[args[-1]]
        if args[:3] == (*rd.SUDO, "ss"):
            return self.sockets
        if args[0] == "jack_lsp":
            return "\n".join(self.ports)
        if args == ("python3", rd.ROUTES, "--check"):
            return '{"healthy":true}' if self.healthy else ""
        self.assertEqual(args[:len(rd.JOURNAL)], rd.JOURNAL)
        if "--show-cursor" in args:
            return "-- cursor: position"
        process = next(s[5:] for s in args if s.startswith("_PID="))
        if process == "123":
            if "finished event" in args[-1]:
                self.assertIn("--after-cursor=position", args)
                self.assertNotIn("-n1", args)
                msg = self.finish
            else:
                msg = START
        elif process == "321":
            self.assertIn("--after-cursor=position", args)
            if "loaded log" in args[-1]:
                msg = f"loaded log '{LOG}' in Main Log" if self.loaded else ""
            else:
                msg = START.replace("10539", "45033")
        else:
            self.assertIn("_SYSTEMD_INVOCATION_ID=" + self.unit[0], args)
            msg = self.messages[process]
        return msg if re.search(args[-1], msg) else ""

    def test_deck_serial_reset_or_original(self):
        with patch.object(rd, "pid", return_value="123"):
            for serial in ("0", "25393"):
                self.finish = END.replace("Serial: 0", "Serial: " + serial)
                self.state.side_effect = [LIVE, LIVE, STOPPED, STOPPED]
                rd.wait_for_end("123", LIVE, PAIR)
        self.assertLess(self.seconds, 0.3)

    def test_unrelated_or_missing_finish(self):
        for msg in ("", END.replace("10539", "99999"),
                    END.replace("638", "637"),
                    END.replace("Cut: 1", "Cut: 2"),
                    END.replace("Serial: 0", "Serial: 99")):
            self.finish = msg
            self.state.side_effect = [LIVE, STOPPED]
            with self.assertRaisesRegex(RuntimeError, "matching finish"):
                rd.wait_for_end("123", LIVE, PAIR)

    def test_wrong_next_id(self):
        self.state.side_effect = [LIVE, STOPPED._replace(id=775)]
        with self.assertRaisesRegex(RuntimeError, "transition"):
            rd.wait_for_end("123", LIVE, PAIR)

    def test_still_active_old_engine(self):
        self.unit = OLD
        self.assertIsNone(rd.engine(OLD))
        self.assertEqual(self.command.call_count, 1)
        self.assert_blocked("new CAE")

    def test_both_startup_messages_required(self):
        for process in self.messages:
            with patch.dict(self.messages, {process: ""}):
                self.assertIsNone(rd.engine(OLD))

    def test_listener_belongs_to_old_daemon(self):
        self.sockets = self.sockets.replace("pid=201", "pid=101")
        self.assertIsNone(rd.engine(OLD))

    def test_missing_right_channel(self):
        self.ports.remove("rivendell_0:playout_0R")
        self.assert_blocked("new CAE")

    def assert_blocked(self, reason):
        with self.assertRaisesRegex(RuntimeError, reason):
            rd.resume(LIVE, PAIR, OLD, "101")
        self.launch.assert_not_called()
        self.rml.assert_not_called()

    def test_saved_log_edit_blocks_launch(self):
        self.pair.return_value = (10539, 638, 888, 45033)
        self.assert_blocked("Saved log changed")

    def test_no_play_without_log_routes_or_correct_row(self):
        for healthy, loaded, row in ((False, True, LOADED),
                                     (True, False, LOADED),
                                     (True, True, STOPPED)):
            self.healthy, self.loaded = healthy, loaded
            self.state.return_value = row
            with self.assertRaisesRegex(RuntimeError, "loaded log"):
                rd.resume(LIVE, PAIR, OLD, "101")
        self.rml.assert_not_called()

    def test_no_duplicate_play_if_confirmation_missing(self):
        self.state.side_effect = [LOADED, AUTO] + [AUTO] * 55
        with self.assertRaisesRegex(RuntimeError, "playback"):
            rd.resume(LIVE, PAIR, OLD, "101")
        self.assertEqual(self.rml.call_args_list,
                         [call("PM 2 1!"), call("PN 1!")])

    def test_changed_cursor_after_auto(self):
        self.state.side_effect = [LOADED, AUTO, AUTO._replace(id=775)]
        with self.assertRaisesRegex(RuntimeError, "before Play"):
            rd.resume(LIVE, PAIR, OLD, "101")
        self.rml.assert_called_once_with("PM 2 1!")

    def test_restart_then_one_play_at_saved_position(self):
        self.state.side_effect = [LOADED, AUTO, AUTO,
                                  AUTO._replace(running="Y")]

        def delayed(*args, **kwargs):
            self.unit = OLD if self.seconds < 1 else NEW
            self.messages["201"] = "cae started" if self.seconds >= 6 else ""
            return self.station(*args, **kwargs)

        self.command.side_effect = delayed
        self.launch.side_effect = lambda *_: self.checked_launch()
        rd.resume(LIVE, PAIR, OLD, "101")
        self.launch.assert_called_once_with("rdairplay", f"--log1={LOG}:638")
        self.assertEqual(self.rml.call_args_list,
                         [call("PM 2 1!"), call("PN 1!")])
        self.assertLess(self.seconds, 6.2)

    def checked_launch(self):
        self.assertGreaterEqual(self.seconds, 6)
        return self.launch.return_value

    def test_check_mode_and_auto_guard(self):
        self.air = "123"
        self.state.return_value = LIVE._replace(mode=rd.AUTO)
        rd.cutover(None)
        with self.assertRaisesRegex(RuntimeError, "Manual"):
            rd.cutover(["dpkg"])
        rd.os.kill.assert_not_called()
        rd.sp.run.assert_not_called()
        self.launch.assert_not_called()
        self.rml.assert_not_called()

    def prepare_install(self):
        self.air = "123"
        self.state.side_effect = [LIVE, LIVE, LIVE, STOPPED, STOPPED,
                                  LOADED, AUTO, AUTO,
                                  AUTO._replace(running="Y")]
        self.mock("aux_modes", side_effect=[["2", "1"], ["3", "3"],
                                            ["2", "1"]])
        self.mock("open", create=True)

        def exit_air(pid, sig):
            self.assertEqual(pid, 123)
            self.assertEqual(sig, rd.signal.SIGTERM)
            self.air = ""

        rd.os.kill.side_effect = exit_air

    def test_failed_install_never_launches(self):
        self.prepare_install()
        rd.sp.run.side_effect = RuntimeError("installer failed")
        with self.assertRaisesRegex(RuntimeError, "installer failed"):
            rd.cutover(["dpkg"])
        self.assertTrue(rd.sp.run.call_args.kwargs["check"])
        self.launch.assert_not_called()
        self.rml.assert_not_called()

    def test_full_cutover(self):
        self.prepare_install()

        def install(*args, **kwargs):
            self.assertFalse(self.air)
            self.unit = ("c" * 32, "300")

        rd.sp.run.side_effect = install
        rd.cutover(["dpkg"])
        self.launch.assert_called_once_with("rdairplay", f"--log1={LOG}:638")
        self.assertEqual(self.rml.call_args_list,
                         [call("PM 2 1!"), call("PN 1!"),
                          call("PM 2 2!"), call("PM 1 3!")])


if __name__ == "__main__":
    unittest.main()
