"""Local A-58/A-61 tests. No game processes, real signals or backup operations."""
import contextlib
import io
import json
import os
import shutil
from pathlib import Path, PurePosixPath
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "server"))
import service_state as state
import start
import stop


class ServiceTests(unittest.TestCase):
    def setUp(self):
        patches = contextlib.ExitStack()
        self.addCleanup(patches.close)
        self.mock = lambda target, **kw: patches.enter_context(patch(target, **kw))
        self.mock("os.name", new="posix")
        self.signal = self.mock("os.kill")
        self.mock("time.sleep")
        self.mock("subprocess.run", side_effect=AssertionError("unexpected shell call"))
        self.mock("subprocess.Popen", side_effect=AssertionError("unexpected spawn"))
        self.output = patches.enter_context(contextlib.redirect_stdout(io.StringIO()))
        patches.enter_context(contextlib.redirect_stderr(self.output))
        self.expected = dict(zip(state.programs(1), range(101, 107)))
        self.live = {}
        self.record = {}
        self.mock("service_state.read_pids", side_effect=lambda: dict(self.record))
        self.mock("service_state.publish", side_effect=self.publish)
        self.mock("service_state.snapshot", side_effect=lambda: dict(self.live))
        self.real_spawn = start.start_process
        self.spawn = self.mock("start.start_process", side_effect=self.launch)

    def publish(self, entries):
        self.record = dict(entries)

    def launch(self, name, directory):
        pid = self.expected[name]
        self.live[pid] = name
        return Mock(pid=pid, poll=Mock(return_value=None))

    def test_start_full_and_duplicate(self):
        self.assertEqual(len(state.programs(0)), 15)
        self.assertEqual(len(state.programs(1)), 6)
        self.assertEqual(start.start(1), 0)
        self.assertEqual(self.record, self.expected)
        self.assertNotEqual(state.status(1, stopped=True), 0)
        self.assertNotEqual(start.start(1), 0)
        self.assertEqual(self.spawn.call_count, 6)

    def test_loss_of_any_one_process_blocks_start_and_backup(self):
        self.assertEqual(start.start(1), 0)
        for name, pid in self.expected.items():
            with self.subTest(missing=name):
                self.live.pop(pid)
                self.assertEqual(state.status(1), 2)
                self.assertEqual(state.status(1, stopped=True), 2)
                self.assertNotEqual(start.start(1), 0)
                self.assertEqual(self.spawn.call_count, 6)
                self.assertEqual(self.record, self.expected)
                self.live[pid] = name
        self.assertEqual(state.status(1), 0)
        self.signal.assert_not_called()

    def test_no_children_and_partial(self):
        for failing in self.expected:
            self.live.clear()
            self.record.clear()
            def fail(name, directory):
                if name == failing:
                    raise FileNotFoundError(name)
                return self.launch(name, directory)
            self.spawn.side_effect = fail
            self.assertNotEqual(start.start(1), 0)
            self.assertNotEqual(state.status(1), 0)
            self.assertEqual(state.status(1, stopped=True) == 0, not self.live)
            self.assertEqual(len(self.record), list(self.expected).index(failing))
        self.assertNotIn("The server is running!", self.output.getvalue())

    def test_exited_child(self):
        self.spawn.side_effect = None
        self.spawn.return_value = Mock(pid=101, poll=Mock(return_value=0))
        self.assertNotEqual(start.start(1), 0)
        self.assertEqual(self.spawn.call_count, 1)

    def test_db_lost_at_final_check(self):
        def lose_db(name, directory):
            child = self.launch(name, directory)
            if name == "channel99_core1":
                self.live.pop(101)
            return child
        self.spawn.side_effect = lose_db
        self.assertNotEqual(start.start(1), 0)
        self.assertEqual(len(self.live), 5)
        self.assertNotEqual(state.status(1, stopped=True), 0)
        self.assertNotIn("The server is running!", self.output.getvalue())

    def test_process_replaced_before_signal(self):
        self.record = {"db":101}
        state.snapshot.side_effect = [{101:"db"}, {101:"db"}, {101:"db"}, {}, {}]
        self.assertEqual(stop.stop(), 0)
        self.assertIn("skipping", self.output.getvalue())
        self.signal.assert_not_called()

    def test_daemon_session(self):
        # Exercise the actual Popen options without starting anything.
        with patch("subprocess.Popen") as popen:
            self.real_spawn("auth", "auth")
            popen.assert_called_once_with(["./game_auth"], cwd=state.ROOT/"channels"/"auth",
                                          start_new_session=True, stdin=subprocess.DEVNULL,
                                          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    def test_missing_pid_record(self):
        self.live = {101: "db"}
        self.assertNotEqual(start.start(1), 0)
        self.assertNotEqual(state.status(1, stopped=True), 0)
        with self.assertRaises(RuntimeError):
            stop.stop()
        self.signal.assert_not_called()

    def test_stale_pid(self):
        self.record = self.expected.copy()
        self.assertNotEqual(state.status(1), 0)
        self.assertEqual(state.status(1, stopped=True), 0)
        self.live = {101: "db"}
        self.assertNotEqual(state.status(1), 0)
        self.assertNotEqual(state.status(1, stopped=True), 0)
        self.signal.side_effect = lambda pid, sig: self.live.pop(pid)
        self.assertEqual(stop.stop(), 0)
        self.assertEqual(self.signal.call_count, 1)
        self.assertEqual(self.signal.call_args.args[0], 101)

    def test_untracked_process_prevents_any_signal(self):
        start.start(1)
        self.live[170] = "channel1_core1"
        self.assertNotEqual(state.status(1), 0)
        self.assertNotEqual(state.status(1, stopped=True), 0)
        with self.assertRaises(RuntimeError):
            stop.stop()
        self.signal.assert_not_called()

    def test_stop_order(self):
        start.start(1)
        self.signal.side_effect = lambda pid, sig: self.live.pop(pid)
        self.assertEqual(stop.stop(), 0)
        self.assertEqual([c.args[0] for c in self.signal.call_args_list], [103,104,105,106,102,101])
        self.assertEqual(state.status(1, stopped=True), 0)

    def simulate_missing_path(self, pid, *, persistent=False):
        start.start(1)
        initial = state.snapshot.side_effect
        def observe():
            if self.signal.call_count == 1:
                if not persistent:
                    state.snapshot.side_effect = initial
                output = f"{os.getpid()} python 1 /usr/local/bin/python3\n".encode()
                with patch("subprocess.run", return_value=Mock(stdout=output)), \
                        patch.object(state, "process_names", return_value={pid: "channel1_core1"}):
                    state.local_binaries({pid})
            return initial()
        state.snapshot.side_effect = observe
        self.signal.side_effect = lambda target, sig: self.live.pop(target)

    def test_path_temporarily_missing_after_signal(self):
        self.simulate_missing_path(103)
        self.assertEqual(stop.stop(), 0)
        self.assertEqual([c.args[0] for c in self.signal.call_args_list], [103,104,105,106,102,101])

    def test_missing_path_for_unsignalled_pid(self):
        self.simulate_missing_path(104)
        with self.assertRaises(RuntimeError):
            stop.stop()
        self.assertEqual(self.signal.call_count, 1)
        self.assertIn(101, self.live)

    def test_missing_path_cannot_extend_deadline(self):
        self.simulate_missing_path(103, persistent=True)
        clock = self.mock("time.monotonic", return_value=0)
        self.mock("time.sleep", side_effect=lambda _: setattr(clock, "return_value", 31))
        with self.assertRaises(RuntimeError):
            stop.stop()
        self.assertEqual(self.signal.call_count, 1)
        self.assertIn(101, self.live)

    def test_timeout_does_not_stop_db(self):
        start.start(1)
        # Let the whole channel group receive SIGTERM, then stall while waiting.
        clock = self.mock("time.monotonic", return_value=0)
        def stall(seconds):
            clock.return_value = 31
        self.mock("time.sleep", side_effect=stall)
        with self.assertRaisesRegex(RuntimeError, "30s"):
            stop.stop()
        self.assertEqual(self.signal.call_count, 4)
        self.assertIn(101, self.live)

    def test_deadline_expires_before_first_signal(self):
        start.start(1)
        self.mock("time.monotonic", side_effect=[0, 31])
        with self.assertRaisesRegex(RuntimeError, "30s"):
            stop.stop()
        self.signal.assert_not_called()

    def test_deadline_expires_before_db_signal(self):
        self.record = {"db": 101}
        self.live = {101: "db"}
        self.mock("time.monotonic", side_effect=[0, 1, 2, 31])
        with self.assertRaisesRegex(RuntimeError, "30s"):
            stop.stop()
        self.signal.assert_not_called()

    def test_signal_failed(self):
        start.start(1)
        self.signal.side_effect = PermissionError()
        with self.assertRaises(PermissionError):
            stop.stop()
        self.assertEqual(self.signal.call_count, 1)

    def test_cannot_observe(self):
        state.snapshot.side_effect = subprocess.CalledProcessError(1, "ps")
        self.mock("service_state.exclusive", return_value=contextlib.nullcontext())
        self.assertNotEqual(state.run_locked(lambda: state.status(1, stopped=True)), 0)
        self.assertNotEqual(state.run_locked(stop.stop), 0)
        self.signal.assert_not_called()


    def test_windows_stop_filters_by_image(self):
        self.record = self.expected
        with patch("os.name", "nt"), patch("subprocess.run") as run:
            self.assertEqual(stop.stop(), 0)
            images = [c.args[0][-1] for c in run.call_args_list]
            self.assertEqual(len(images), 6)
            self.assertEqual(images[-2:], ["IMAGENAME eq game_auth.exe", "IMAGENAME eq db.exe"])
            self.assertIn("IMAGENAME eq channel1_core1.exe", images)

    def test_bad_channel_limit(self):
        with self.assertRaises(ValueError):
            state.programs(5)
        self.spawn.assert_not_called()
        state.publish.assert_not_called()

    def test_partial_pid_write_is_not_success(self):
        db = self.launch("db", "db")
        auth = self.launch("auth", "auth")
        self.live.clear()
        def launch(name, directory):
            child = db if name == "db" else auth
            self.live[child.pid] = name
            return child
        auth.terminate.side_effect = lambda: self.live.pop(auth.pid)
        self.spawn.side_effect = launch
        def write(entries):
            if "auth" in entries:
                raise OSError("storage full")
            self.publish(entries)
        state.publish.side_effect = write
        with self.assertRaisesRegex(OSError, "storage full"):
            start.start(1)
        self.assertEqual(self.spawn.call_count, 2)
        auth.terminate.assert_called_once()
        auth.wait.assert_called_once_with(timeout=30)
        db.terminate.assert_not_called()
        self.assertEqual(self.record, {"db": db.pid})
        self.assertNotEqual(state.status(1, stopped=True), 0)
        self.assertNotEqual(start.start(1), 0)
        self.signal.side_effect = lambda pid, sig: self.live.pop(pid)
        self.assertEqual(stop.stop(), 0)

    def test_backup_blocks_start_before_pid_write(self):
        with patch.object(sys, "platform", "freebsd15"), patch.object(state, "exclusive") as lock:
            lock.side_effect = [contextlib.nullcontext(), BlockingIOError("backup active")]
            self.assertEqual(state.run_locked(lambda: start.start(1), starting=True), 3)
            self.spawn.assert_not_called()
            state.publish.assert_not_called()

    def test_channel_returns_before_db_signal(self):
        start.start(1)
        def terminate(pid, sig):
            self.live.pop(pid)
            if pid == 102:
                self.live[103] = "channel1_core1"
        self.signal.side_effect = terminate
        with self.assertRaises(RuntimeError):
            stop.stop()
        self.assertIn(101, self.live)

    def test_pid_replacement_on_final_db_check(self):
        self.record = {"db":101}
        state.snapshot.side_effect = [{101:"db"}, {101:"db"}, {101:"db"},
                                      {101:"db", 202:"auth"}, {202:"auth"}]
        with self.assertRaises(RuntimeError):
            stop.stop()
        self.signal.assert_not_called()


class ShellTests(unittest.TestCase):
    """Execute the actual rc functions and backup gate in isolation with fake commands."""
    @classmethod
    def setUpClass(cls):
        git_bash = Path(os.environ.get("ProgramFiles", "C:/Program Files")) / "Git/bin/bash.exe"
        cls.shell = str(git_bash) if os.name == "nt" and git_bash.is_file() else shutil.which("sh")
        if not cls.shell:
            raise unittest.SkipTest("requires a POSIX shell")

    def run_shell(self, body):
        result = subprocess.run([self.shell, "-c", body], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_rc_return_codes_and_restart(self):
        rc = (state.ROOT.parent / "deploy/freebsd/rc.d/m2dev").read_text(encoding="utf8")
        functions = rc[rc.index("m2dev_start()"):rc.index('run_rc_command "$1"')]
        self.assertIn('restart_cmd="m2dev_restart"', rc)
        self.assertEqual(functions.count("/usr/local/bin/python3 -B "), 4)
        self.run_shell(functions.replace("/usr/local/bin/python3", "fake_python") + """
set -eu
m2dev_dir=.
m2dev_channels=1
m2dev_log=/dev/null
fake_python() {
    [ "$1" = -B ] || return 99
    case "$2" in
        start.py) [ "$3" = 1 ] || return 98 ;;
        stop.py) [ "$#" = 2 ] || return 97 ;;
        service_state.py) [ "$4" = 1 ] || return 96 ;;
        *) return 95 ;;
    esac
    return "$code"
}
for cmd in m2dev_status m2dev_stopped m2dev_stop m2dev_start; do
    for code in 0 1 2 3; do
        result=0
        "$cmd" || result=$?
        [ "$result" = "$code" ] || exit 1
    done
done
m2dev_stopped() { return 2; }
m2dev_stop() { return 3; }
m2dev_start() { exit 42; }
if m2dev_restart; then exit 1; fi
m2dev_stop() { return 0; }
m2dev_start() { started=yes; }
m2dev_restart
[ "$started" = yes ]
""")

    def test_backup_gate(self):
        script = (state.ROOT.parent / "deploy/freebsd/backup/m2dev-backup.sh").read_text(encoding="utf8")
        gate = script.split('|| fail "MariaDB is not running"', 1)[1].split("# The dump is smaller", 1)[0]
        path = state.BACKUP_LOCK.as_posix()
        self.assertEqual(gate.count("exec 4>>" + path), 1)
        self.assertIn("lockf -t 0 4", gate)
        self.assertIn("service m2dev stopped", gate)
        self.run_shell("""
set -eu
fail() { exit 21; }
lockf() { [ "$*" = "-t 0 4" ] || exit 90; : >&4; return "$busy"; }
service() { [ "$*" = "m2dev stopped" ] || exit 91; [ "$busy" = 0 ] || exit 92; return "$code"; }
check() (
""" + gate.replace(path, "/dev/null") + """
    if [ "$MODE" = consistent ]; then : >&4; fi
    exit 0
)
MODE=consistent
for busy in 0 1; do
    for code in 0 1 2 3; do
        result=0
        check || result=$?
        if [ "$busy$code" = 00 ]; then [ "$result" = 0 ]; else [ "$result" = 21 ]; fi
    done
done
MODE=hot
check
""")


class InventoryTests(unittest.TestCase):
    def test_procstat_local_binary_with_wrong_role(self):
        pid = os.getpid()
        local = PurePosixPath("/fixture/share/bin")
        with patch.object(sys, "platform", "freebsd15"), patch("subprocess.run") as command, \
                patch.object(Path, "resolve", lambda p: local / p.name):
            command.side_effect = [
                Mock(stdout=f"{pid} python\n43 ./db\n".encode()),
                Mock(stdout=f"{pid} python 1 /usr/bin/python\n43 game 1 {local/'game'}\n".encode())]
            with self.assertRaisesRegex(RuntimeError, "unidentified"):
                state.snapshot()

    def test_missing_procstat_row(self):
        me = os.getpid()
        mine = f"{me} python\n".encode()
        ps = mine + b"43 ./db\n"
        paths = f"{me} python 1 /usr/local/bin/python3\n".encode()
        with patch.object(sys, "platform", "freebsd15"), patch("subprocess.run") as command:
            command.side_effect = [Mock(stdout=ps), Mock(stdout=paths), Mock(stdout=ps)]
            with self.assertRaises(RuntimeError):
                state.snapshot()
            # The candidate may legitimately exit between the two system commands.
            command.side_effect = [Mock(stdout=ps), Mock(stdout=paths), Mock(stdout=mine)]
            self.assertEqual(state.snapshot(), {})

    def test_publish_and_replace_failure(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(state, "PIDS", Path(tmp) / "pids.json"):
            self.assertEqual(state.read_pids(), {})
            entries = {"db": 101, "auth": 102, "channel1_core1": 103}
            state.publish(entries)
            self.assertEqual(state.read_pids(), entries)
            with patch("os.replace", side_effect=OSError("disk error")), self.assertRaises(OSError):
                state.publish({})
            self.assertEqual(state.read_pids(), entries)
            state.publish({})
            self.assertEqual(state.read_pids(), {})

    def test_duplicate_json_key(self):
        with patch.object(Path, "read_text", return_value='{"channel":[],"channel":[]}'):
            with self.assertRaises(ValueError):
                state.read_pids()

    def test_real_json_parser(self):
        for bad in [{"db":{"name":"db","pid":0}}, {"auth":{"name":"db","pid":42}},
                    {"db":{"name":"db","pid":42},"auth":{"name":"auth","pid":42}},
                    {"channel":[{"name":"random","pid":42}]}, {"channel":False}]:
            with patch.object(Path,"read_text",return_value=json.dumps(bad)), self.assertRaises(ValueError):
                state.read_pids()
        valid = {"channel":[{"name":"channel99_core1","pid":71}],"auth":{"name":"auth","pid":5}}
        with patch.object(Path,"read_text",return_value=json.dumps(valid)):
            self.assertEqual(state.read_pids(),{"channel99_core1":71,"auth":5})

    def test_process_path_and_argv(self):
        pid = os.getpid()
        ps = f"{pid} python\n43 ./db\n44 ./game_auth (game)\n45 ./db\n46 sleep 300\n"
        local = PurePosixPath("/fixture/share/bin")
        paths = (f"PID COMM OSREL PATH\n{pid} python 1 /usr/local/bin/python3\n"
                 f"43 db 1 {local/'db'}\n44 game 1 {local/'game'}\n45 db 1 /other/db\n")
        def posix_binary(path):
            return local / path.name
        with patch.object(sys, "platform", "freebsd15"), patch("subprocess.run") as command, \
                patch.object(Path, "resolve", posix_binary):
            command.side_effect = [Mock(stdout=ps.encode()),Mock(stdout=os.fsencode(paths))]
            self.assertEqual(state.snapshot(), {43:"db",44:"auth"})
            unidentified = paths.replace(str(local/"db"), "-")
            command.side_effect = [Mock(stdout=ps.encode()), Mock(stdout=os.fsencode(unidentified))]
            with self.assertRaises(RuntimeError):
                state.snapshot()
            command.side_effect = [Mock(stdout=ps.encode()), Mock(stdout=b"")]
            with self.assertRaises(RuntimeError):
                state.snapshot()
            command.side_effect = [Mock(stdout=b"")]
            with self.assertRaises(RuntimeError):
                state.snapshot()


if __name__ == "__main__":
    unittest.main()
