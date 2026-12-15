"""One process inventory for start, status, stop and the consistent backup check."""
import json
import os
import subprocess
import sys
from contextlib import contextmanager
from pathlib import Path

import channels

ROOT = Path(__file__).resolve().parent
PIDS = ROOT / "pids.json"
# Shared with the FreeBSD consistent backup, independent of the checkout.
BACKUP_LOCK = Path("/var/run/m2dev-consistent.lock")


def programs(count):
    count_available = len(set(channels.CHANNEL_MAP) - {99})
    if not 0 <= count <= count_available:
        raise ValueError(f"expected 0 (all) or 1..{count_available} channels")
    result = {"db": "db", "auth": "auth"}
    for ch, cores in sorted(channels.CHANNEL_MAP.items()):
        if ch != 99 and count and ch > count:
            continue
        for core in sorted(cores):
            result[f"channel{ch}_core{core}"] = f"channel{ch}/core{core}"
    return result


def executable(name):
    return "./game_auth" if name == "auth" else "./" + name


@contextmanager
def exclusive(path=ROOT / ".m2dev.lock"):
    # No pid-file removal or wait on a stale lock after a crash.
    if os.name == "nt":
        yield
        return
    import fcntl
    with path.open("a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        yield


def publish(entries):
    # Preserve the old JSON shape, including partial starts, for operators and stop.py.
    data = {"channel": []}
    for name, pid in entries.items():
        row = {"name": name, "pid": pid}
        if name in ("db", "auth"):
            data[name] = row
        else:
            data["channel"].append(row)
    tmp = PIDS.with_suffix(".json.tmp")
    tmp.write_text(json.dumps(data, indent=2), encoding="utf8")
    os.replace(tmp, PIDS)


def _unique_fields(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError("duplicate key in pid file")
        result[key] = value
    return result


def read_pids():
    try:
        data = json.loads(PIDS.read_text(encoding="utf8"), object_pairs_hook=_unique_fields)
    except FileNotFoundError:
        return {}
    if not isinstance(data, dict) or set(data) - {"db", "auth", "channel"}:
        raise ValueError("invalid pid file")
    known = programs(0)
    result = {}
    for key, section in data.items():
        rows = section if key == "channel" else [section]
        if not isinstance(rows, list):
            raise ValueError("invalid channel list")
        for row in rows:
            if not isinstance(row, dict):
                raise ValueError("invalid pid entry")
            name, pid = row.get("name"), row.get("pid")
            if (not isinstance(name, str) or name not in known or name in result
                    or key != (name if name in ("db", "auth") else "channel")
                    or type(pid) is not int or pid <= 1 or pid in result.values()):
                raise ValueError("invalid or duplicate process identity")
            result[name] = pid
    return result


class MissingExecutablePath(RuntimeError):
    def __init__(self, pids):
        self.pids = frozenset(pids)
        super().__init__(f"missing executable path for running PIDs: {sorted(self.pids)}")


def local_binaries(candidates):
    # install.py links every server executable to one of these two files.
    # A matching argv from a different installation must not authorize a signal.
    paths = {os.fsencode((ROOT / "share" / "bin" / n).resolve()): n for n in ("db", "game")}
    result = subprocess.run(["/usr/bin/procstat", "-a", "-b"], stdout=subprocess.PIPE, check=True, timeout=5)
    found = {}
    missing = set(candidates)
    self_seen = False
    for line in result.stdout.splitlines():
        fields = line.split(None, 3)
        if not fields or not fields[0].isdigit():
            continue
        pid = int(fields[0])
        if len(fields) != 4 or not fields[3].startswith(b"/"):
            if pid in candidates:
                raise MissingExecutablePath({pid})
            continue
        missing.discard(pid)
        self_seen |= pid == os.getpid()
        if fields[3] in paths:
            found[pid] = paths[fields[3]]
    if not self_seen:
        raise RuntimeError("executable inventory incomplete")
    # procstat may omit a row on lookup failure. Only accept an intervening exit
    # if a fresh process list confirms that the candidate is gone.
    if missing:
        missing.intersection_update(process_names())
        if missing:
            raise MissingExecutablePath(missing)
    return found


def process_names():
    # A failed ps must never mean "stopped". Also notice untracked processes
    # (e.g. interrupted startup), but never signal them.
    result = subprocess.run(["/bin/ps", "-ax", "-o", "pid=", "-o", "args="],
                            stdout=subprocess.PIPE, check=True, timeout=5)
    known = {executable(n).encode(): n for n in programs(0)}
    seen = {}
    self_seen = False
    for line in result.stdout.splitlines():
        parts = line.split(None, 2)
        if not parts:
            continue
        pid = int(parts[0])
        self_seen |= pid == os.getpid()
        if len(parts) > 1 and parts[1] in known:
            seen[pid] = known[parts[1]]
    if not self_seen:
        raise RuntimeError("process list incomplete")
    return seen


def snapshot():
    seen = process_names()
    if sys.platform.startswith("freebsd"):
        local = local_binaries(seen)
        for pid, binary in local.items():
            if pid not in seen or (binary == "db") != (seen[pid] == "db"):
                raise RuntimeError(f"unidentified m2dev process {pid}")
        return {pid: seen[pid] for pid in local}
    return seen


def inventory(entries):
    seen = snapshot()
    live = {name: pid for name, pid in entries.items() if seen.get(pid) == name}
    extra = {pid: name for pid, name in seen.items() if live.get(name) != pid}
    return live, extra


def status(count, stopped=False):
    live, extra = inventory(read_pids())
    if not live and not extra:
        print("m2dev is not running.")
        return 0 if stopped else 1
    expected = set(programs(count))
    full = not extra and set(live) == expected
    print("m2dev is running:" if full else "m2dev is incomplete:")
    for name, pid in live.items():
        print(pid, name)
    if expected - live.keys():
        print("missing:", ", ".join(sorted(expected - live.keys())))
    for pid, name in extra.items():
        print("untracked:", pid, name)
    return 0 if full and not stopped else 2


def run_locked(fn, *, starting=False):
    try:
        with exclusive():
            if starting and sys.platform.startswith("freebsd"):
                with exclusive(BACKUP_LOCK):
                    return fn()
            return fn()
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as err:
        print(f"m2dev: {err}", file=sys.stderr)
        return 3


if __name__ == "__main__":
    if len(sys.argv) != 3 or sys.argv[1] not in ("status", "stopped"):
        sys.exit("usage: service_state.py status|stopped CHANNELS")
    sys.exit(run_locked(lambda: status(int(sys.argv[2]), sys.argv[1] == "stopped")))
