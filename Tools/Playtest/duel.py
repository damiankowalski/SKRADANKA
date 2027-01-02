#!/usr/bin/env python3
"""Two players over the network, on one computer (docs/Multiplayer.md).

    python3 Tools/Playtest/duel.py play --role thief              # you in a window against a bot
    python3 Tools/Playtest/duel.py both                           # two windows side by side, nobody but you
    python3 Tools/Playtest/duel.py match --seeds 10               # bots against bots, no windows, and a report
    python3 Tools/Playtest/duel.py match --seeds 10 --ping 120 --jitter 15 --loss 2
    python3 Tools/Playtest/duel.py match --seeds 10 --ping 120 --no-rewind   # blows judged by the server's present
    python3 Tools/Playtest/duel.py rejoin                         # a match with a code; a player's program dies and is started again
    python3 Tools/Playtest/duel.py drive --role guard             # the window played from a script, with screenshots
    python3 Tools/Playtest/duel.py report out/duel/20261227-0100  # the report again, from the runs

Every match is three processes: a server and two clients, talking UDP over 127.0.0.1. --ping, --jitter and --loss make both
clients' lines worse on purpose. A match runs in real time, so a series takes as long as it plays. Standard library only.
"""

import argparse
import bisect
import concurrent.futures
import datetime
import json
import math
import os
import platform
import secrets
import signal
import socket
import statistics
import subprocess
import sys
import time
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SCENES = {"lab": "Scenes/DuelLab.pscene", "house": "Scenes/DuelHouse.pscene"}
ROLES = ("guard", "thief")
REWIND = 0.2        # Scripts/Pvp/Rules.lua, blow_rewind: provisional
ROUNDS = 2          # a match: the roles swap after a round
WOUNDS = 3          # the last one kills
BOT = "Scripts/Pvp/Bots/Player"
# What a drive (DemoProject/Drives/Duel<Role>.jsonl) plays against.
DRIVE_BOT = "Scripts/Pvp/Bots/Dummy"
UNITS = 65536       # Scripts/Pvp/Rules.lua: view angles in a full turn
SECOND = 60         # ticks
TICK = 1 / SECOND
GAP = 0.25          # seconds without a record: the time between two rounds, not a movement
SAME = 0.001        # metres: closer than this, client and server agree
# Where they start in a drive, "x z yaw", so that a drive has little to walk.
DRIVE_PLACES = {"lab": {"guard": ",locks=6,spawn_guard=-3.5 4 0", "thief": ",locks=6,spawn_thief=10.5 14.5 0,spawn_guard=14 0 90"},
                "house": {"thief": ",locks=0,spawn_thief=8 -19 180,spawn_guard=40 25 90"}}
SHOP_PLACES = {"guard": ",locks=0,spawn_guard=4.3 -4.1 0,spawn_thief=-19 12 0", "thief": ",locks=0,spawn_thief=3.0 3.6 70,spawn_guard=19 -10 180"} # --with-shop, on the first map
DRIVE_TIME = 180    # seconds a drive may take
STARTUP_TIME = 60   # seconds a match may take on top of its round before it is given up


# ---------------------------------------------------------------------------------------------- running

def runtime_path(config):
    return ROOT / "build" / config / "bin" / ("PenumbraRuntime.exe" if os.name == "nt" else "PenumbraRuntime")


def free_port():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
        probe.bind(("127.0.0.1", 0))
        return probe.getsockname()[1]


def usable_port(wanted):
    """The port asked for, or a free one when none was asked for or somebody (an old server left running) holds it."""
    if not wanted:
        return free_port()
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
        try:
            probe.bind(("127.0.0.1", wanted))
            return wanted
        except OSError:
            port = free_port()
            print(f"Port {wanted} is taken, perhaps by a game left running: using {port} instead")
            return port


def base_command(args):
    return [str(args.runtime or runtime_path(args.config)), "--project", str(ROOT / "DemoProject"), "--scene", SCENES[args.map]]


def line_options(args, seed):
    if not (args.ping or args.jitter or args.loss):
        return []
    return ["--net-ping", str(args.ping), "--net-jitter", str(args.jitter), "--net-loss", str(args.loss), "--net-seed", str(seed)]


def server_command(args, port, matches, seed=1, values=""):
    rewind = "" if args.rewind else ",blow_rewind=0"
    if args.shop:
        rewind += ",shop=1"
    if not args.timed:
        rewind += ",timed=0,choose=1" if args.choose else ",timed=0"
    command = base_command(args)
    if args.server_program:
        command[0] = str(args.server_program)
    return command + ["--headless", "--no-render", "--server", str(port), "--seed", str(seed),
                                 "--set", f"matches={matches},round_time={args.round_time}{rewind}{args.set and "," + args.set}{values}"]


def bot_command(args, port, role, seed, quits, bot=BOT, places=""):
    values = f"bot_seed={seed * 2 + ROLES.index(role)},net_quit={'true' if quits else 'false'}{args.set and ',' + args.set}{places}"
    return base_command(args) + ["--headless", "--no-render", "--connect", f"127.0.0.1:{port}", "--role", role, "--bot", bot,
                                 "--seed", str(seed), "--set", values] + line_options(args, seed * 2 + ROLES.index(role))


def window_command(args, port, role, position=None, size=None, values=""):
    command = base_command(args) + ["--connect", f"127.0.0.1:{port}", "--role", role] + line_options(args, 1 + ROLES.index(role))
    values = ",".join(filter(None, (args.set, values.strip(","))))
    if values:
        command += ["--set", values]
    if position:
        command += ["--window-position", f"{position[0]},{position[1]}"]
    if size:
        command += ["--width", str(size[0]), "--height", str(size[1])]
    return command


def stop(processes):
    for process in processes:
        if process.poll() is None:
            process.terminate()
    for process in processes:
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()


def wait_for_server(process, log, timeout=30):
    """Waits until the server's log says it listens; False when it ended or took too long."""
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if "Server listening" in log.read_text(encoding="utf-8", errors="replace"):
            return True
        if process.poll() is not None:
            return False
        time.sleep(0.05)
    return False


def run_match(args, folder, seed):
    """One match of three processes. Returns { seed, exits, errors, wall, timed_out }."""
    folder.mkdir(parents=True, exist_ok=True)
    port = free_port()
    started = time.monotonic()
    processes, logs, timed_out = {}, {}, False

    def start(name, command):
        logs[name] = folder / f"{name}.log"
        with open(logs[name], "wb") as output:
            processes[name] = subprocess.Popen(command + ["--playtest-out", str(folder / f"{name}.jsonl")], stdout=output, stderr=output)

    try:
        start("server", server_command(args, port, 1, seed))
        if wait_for_server(processes["server"], logs["server"]):
            for role in ROLES:
                start(role, bot_command(args, port, role, seed, quits=True))
        deadline = started + ROUNDS * (args.round_time + 20) + STARTUP_TIME
        while any(p.poll() is None for p in processes.values()):
            if time.monotonic() > deadline:
                timed_out = True
                break
            time.sleep(0.1)
    finally:
        stop(processes.values())
    errors = []
    for name, log in logs.items():
        errors += [f"{name}: {line.strip()}" for line in log.read_text(encoding="utf-8", errors="replace").splitlines()
                   if "[error]" in line.lower() or "[critical]" in line.lower()]
    return {"seed": seed, "exits": {name: p.returncode for name, p in processes.items()}, "errors": errors[:10],
            "timed_out": timed_out, "wall": round(time.monotonic() - started, 1)}


def run_series(args):
    out = Path(args.out) if args.out else ROOT / "out" / "duel" / datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
    out.mkdir(parents=True, exist_ok=True)
    seeds = range(args.first_seed, args.first_seed + args.seeds)
    print(f"{len(seeds)} matches of {ROUNDS} rounds of up to {args.round_time:g} s, {args.jobs} at a time; "
          f"ping {args.ping:g} ms, jitter {args.jitter:g} ms, loss {args.loss:g}%")
    started = time.monotonic()
    runs = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        futures = [pool.submit(run_match, args, out / "runs" / f"seed{seed:03d}", seed) for seed in seeds]
        for done, future in enumerate(concurrent.futures.as_completed(futures), 1):
            runs.append(future.result())
            print(f"  {done}/{len(seeds)}", flush=True)
    meta = {"date": datetime.datetime.now().isoformat(timespec="seconds"), "commit": git_commit(), "config": args.config,
            "platform": f"{platform.system()} {platform.machine()}", "ping": args.ping, "jitter": args.jitter, "loss": args.loss,
            "rewind": REWIND if args.rewind else 0,
            "round_time": args.round_time, "jobs": args.jobs, "wall": round(time.monotonic() - started, 1),
            "runs": sorted(runs, key=lambda run: run["seed"])}
    (out / "series.json").write_text(json.dumps(meta, indent=2), encoding="utf-8")
    report, ok = write_report(out)
    print(report.read_text(encoding="utf-8"))
    print(f"Report: {report}")
    return 0 if ok else 1


def git_commit():
    try:
        done = subprocess.run(["git", "describe", "--always", "--dirty"], cwd=ROOT, capture_output=True, text=True)
        return done.stdout.strip() or "?"
    except OSError:
        return "?"


# ---------------------------------------------------------------------------------------------- measuring

def load_lines(path):
    lines = []
    try:
        for line in Path(path).read_text(encoding="utf-8").splitlines():
            try:
                lines.append(json.loads(line))
            except json.JSONDecodeError:
                pass  # the last line of a process that was stopped
    except OSError:
        pass
    return lines


def middle_and_worst(values, scale, digits=0):
    return f"{statistics.median(values) * scale:.{digits}f} / {max(values) * scale:.{digits}f}"


def blow_lines(blows, by, rewind):
    """What the report says about one side's blows; blows: the server's `blow` lines."""
    name, seen = {"guard": ("the sword", "thief"), "thief": ("the blackjack", "guard")}[by]
    blows = [b for b in blows if b["by"] == by]
    if not blows:
        return [f"* Blows of {name}: 0"]
    failed = [b for b in blows if not b["ok"]]
    why = ", ".join(f"{why} {n}" for why, n in Counter(b["why"] for b in failed).most_common())
    lines = [f"* Blows of {name}: {len(blows)}, of them without effect {len(failed)} = {100 * len(failed) / len(blows):.0f}%{f' ({why})' if why else ''}; "
             + (f"judged by what the striker saw, at most {rewind * 1000:g} ms back" if rewind else "judged by the server's present"),
             f"* When such a blow reached the server, the {seen} on the striker's screen was this old: "
             f"{middle_and_worst([b['said'] for b in blows], 1000)} ms (median / most)"
             + (f"; older than the {rewind * 1000:g} ms allowed in {sum(b['said'] > rewind for b in blows)} of {len(blows)}" if rewind else "")]
    hits = [b for b in blows if b["ok"]]
    if hits:
        lines.append(f"* At the hits the {seen} really was {middle_and_worst([b['distance_now'] for b in hits], 100)} cm away (median / most), "
                     f"{middle_and_worst([b['distance'] for b in hits], 100)} cm where he was judged; "
                     f"{sum(not b['ok_now'] for b in hits)} of {len(hits)} would have missed by the server's present")
    return lines


def percentile(values, share):
    if not values:
        return None
    ordered = sorted(values)
    return ordered[min(len(ordered) - 1, int(share * len(ordered)))]


def between(times, points, when):
    """The position at a time, between the two samples around it; None outside them."""
    i = bisect.bisect_left(times, when)
    if i < len(times) and times[i] == when:
        return points[i]
    if i == 0 or i == len(times) or times[i] - times[i - 1] > GAP:
        return None
    t = (when - times[i - 1]) / (times[i] - times[i - 1])
    return [a + (b - a) * t for a, b in zip(points[i - 1], points[i])]


def turned(a, b):
    d = (b - a) % UNITS
    return min(d, UNITS - d) * 360 / UNITS


def measure(server, clients):
    """What one match's records say. server: the server's lines; clients: { role: lines }."""
    played = [line for line in server if line["type"] == "tick"]
    result = next((line for line in server if line["type"] == "result"), None)
    end = next((line for line in server if line["type"] == "end"), {})
    # In the first round a player has the role he came for, in the second the other one.
    starts = [line["tick"] for line in server if line["type"] == "choosing"]
    swap = starts[1] if len(starts) > 1 else math.inf
    match = {"winner": result["winner"] if result else None, "rounds": [line for line in server if line["type"] == "round_end"],
             "joined": all(any(line["type"] == "joined" for line in clients.get(role, [])) for role in ROLES),
             "blows": [line for line in server if line["type"] == "blow"],
             "takes": sum(line["type"] == "take" for line in server), "stashes": sum(line["type"] == "stash" for line in server), "roles": {}}
    for role in ROLES:
        lines = clients.get(role, [])
        other = ROLES[1 - ROLES.index(role)]
        ticks = [dict(tick, **{role: tick[other], other: tick[role]}) if tick["tick"] >= swap else tick for tick in played]
        # His own character: where his screen had it for an input against where the server put it for the same input.
        # Not what he sent before he had heard that a round had begun: he was still where the last one had left him.
        own = [line for line in lines if line["type"] == "own" and line.get("phase", "playing") == "playing"]
        truth = {tick[role][0]: tick[role][1:4] for tick in ticks}
        errors = [math.dist(line["at"], truth[line["seq"]]) for line in own if line["seq"] in truth]
        # The rival: against where he was at the moment shown (interpolation) and where he is now on the server (age).
        times = [tick["tick"] * TICK for tick in ticks]
        clocks = [tick["clock"] for tick in ticks]
        moments = [[time] for time in times]
        points = [tick[other][1:4] for tick in ticks]
        drawn, behind, age = [], [], []
        for line in lines:
            if line["type"] != "rival":
                continue
            then, now = between(times, points, line["time"]), between(clocks, points, line["clock"])
            if then and now:
                drawn.append(math.dist(line["at"], then))
                behind.append(math.dist(line["at"], now))
                age.append((between(clocks, moments, line["clock"])[0] - line["time"]) * 1000)
        # Over a second: in a single tick the physics may also push him a centimetre or two off a wall's corner.
        speeds = [math.hypot(b[role][1] - a[role][1], b[role][3] - a[role][3]) for a, b in zip(ticks, ticks[SECOND:])
                  if b["tick"] == a["tick"] + SECOND]
        steps = [turned(a[role][4], b[role][4]) if b["tick"] == a["tick"] + 1 else 0 for a, b in zip(ticks, ticks[1:])]
        looked = {tick[role][0]: tick[role][4] for tick in ticks}
        views = [turned(line["yaw"], looked[line["seq"]]) for line in own if "yaw" in line and line["seq"] in looked]
        # Standing still at the end of a round, and the walk back to the start, are no corrections of a mistake.
        corrections = [line["size"] for line in lines if line["type"] == "correction" and line["phase"] == "playing"
                       and SAME < line["size"] <= 1.5]
        last = next((line for line in reversed(lines) if line["type"] == "end"), {})
        stats, seconds = last.get("stats") or {}, max(len(ticks) * TICK, 1e-9)
        match["roles"][role] = {
            "errors": errors, "drawn": drawn, "behind": behind, "age": age,
            "speed": max(speeds, default=0), "turn": max(steps, default=0) * SECOND, "views": views,
            "starved": sum(tick[role][5] for tick in ticks), "ticks": len(ticks),
            "jumps": corrections,
            "seen": next((line["winner"] for line in lines if line["type"] == "seen_result"), None),
            "rtt": last.get("rtt"), "up": stats.get("bytes_sent"), "down": stats.get("bytes_received"), "seconds": seconds}
    match["server_end"] = end
    return match


def problems_of(run, match):
    """Why a match does not count as played; empty when it does."""
    problems = list(run["errors"])
    if run["timed_out"]:
        problems.append("stopped: it took too long")
    problems += [f"{name} ended with exit code {code}" for name, code in run["exits"].items() if code != 0]
    if len(run["exits"]) < 3:
        problems.append("the server did not start")
    elif not match["joined"]:
        problems.append("a player did not get in")
    if match["winner"] is None or len(match["rounds"]) != ROUNDS:
        problems.append(f"no result ({len(match['rounds'])} rounds played)")
    for role, values in match["roles"].items():
        if match["winner"] is not None and values["seen"] != match["winner"]:
            problems.append(f"the first {role} saw winner {values['seen']}, the server decided {match['winner']}")
        if match["winner"] is not None and not values["errors"]:
            problems.append(f"nothing to compare for the first {role}")
    return problems


# ---------------------------------------------------------------------------------------------- report

def centimetres(value):
    return "-" if value is None else f"{value * 100:.1f}"


def write_report(out):
    out = Path(out)
    meta = json.loads((out / "series.json").read_text(encoding="utf-8"))
    matches = []
    for run in meta["runs"]:
        folder = out / "runs" / f"seed{run['seed']:03d}"
        match = measure(load_lines(folder / "server.jsonl"), {role: load_lines(folder / f"{role}.jsonl") for role in ROLES})
        matches.append((run, match, problems_of(run, match)))
    good = [match for _, match, problems in matches if not problems]
    rounds = [r for match in good for r in match["rounds"]]
    outcomes = Counter(r["ending"] for r in rounds)

    lines = ["# Duel: bots over the network", "",
             f"{meta['date']} · commit `{meta['commit']}` · {meta['platform']} · build {meta['config']} · added to each player's line: "
             f"ping {meta['ping']:g} ms, jitter up to {meta['jitter']:g} ms each way, loss {meta['loss']:g}% each way", "",
             f"* Played to the end without a problem: **{len(good)} of {len(matches)}** ({meta['wall']:g} s, {meta['jobs']} at a time)",
             f"* Rounds: {len(rounds)}, at most {meta['round_time']:g} s each. The thief was killed in {outcomes['killed']}, got away in "
             f"{outcomes['escaped']}, ran out of time in {outcomes['time']}"]
    if rounds:
        lengths, scores = [r["t"] for r in rounds], [r["score"] for r in rounds]
        lines += [f"* Length of a round: {min(lengths):.1f} / {statistics.mean(lengths):.1f} / {max(lengths):.1f} s (min / mean / max); "
                  f"score {min(scores)} / {statistics.mean(scores):.0f} / {max(scores)}; ordered targets brought out {sum(r['targets'] for r in rounds)}",
                  f"* Wounds {sum(r['wounds'] for r in rounds)}, things taken {sum(match['takes'] for match in good)}, "
                  f"stashes used {sum(match['stashes'] for match in good)}, matches drawn {sum(match['winner'] == 0 for match in good)}"]
    blows = [b for match in good for b in match["blows"]]
    lines += blow_lines(blows, "guard", meta.get("rewind", 0)) + blow_lines(blows, "thief", meta.get("rewind", 0))
    lines += ["", "The bots test the rules and the network. No conclusion about balance.", "",
              "| | Guard first | Thief first |", "|---|---|---|"]

    def pooled(role, key):
        return [value for match in good for value in match["roles"][role][key]]

    def total(role, key):
        return sum(match["roles"][role][key] or 0 for match in good)

    def row(label, value):
        lines.append(f"| {label} | " + " | ".join(value(role) for role in ROLES) + " |")

    def spread(role, key, scale=100, digits=1):
        values = pooled(role, key)
        if not values:
            return "-"
        return " / ".join(f"{v * scale:.{digits}f}" for v in (statistics.median(values), percentile(values, 0.95), max(values)))

    if good:
        def disagree(role):
            errors = pooled(role, "errors")
            return f"{sum(e > SAME for e in errors)} of {len(errors)} ({100 * sum(e > SAME for e in errors) / len(errors):.2f}%)"
        row("Own position, client against server: median / 95% / worst, cm", lambda role: spread(role, "errors"))
        row("Ticks on which they disagreed (over 1 mm)", disagree)
        row("Corrections felt: how many, the largest, cm",
            lambda role: f"{len(pooled(role, 'jumps'))}, {centimetres(max(pooled(role, 'jumps'), default=0))}")
        row("Inputs that came too late", lambda role: f"{total(role, 'starved')} of {total(role, 'ticks')}")
        row("Rival as drawn against where he was then: median / 95% / worst, cm", lambda role: spread(role, "drawn"))
        row("Rival as drawn is this old: median / 95% / worst, ms", lambda role: spread(role, "age", 1, 0))
        row("Rival as drawn against where he is now: median / 95% / worst, cm", lambda role: spread(role, "behind", 100, 0))
        row("Fastest second on the server, m/s", lambda role: f"{max(match['roles'][role]['speed'] for match in good):.2f}")
        row("Own view off: how many inputs, the worst, degrees", lambda role: f"{sum(v > 0 for v in pooled(role, 'views'))} of "
            f"{len(pooled(role, 'views'))}, {max(pooled(role, 'views'), default=0):.2f}")
        row("Fastest turn on the server, degrees a second", lambda role: f"{max(match['roles'][role]['turn'] for match in good):.0f}")
        row("Round trip measured, ms (median)",
            lambda role: f"{statistics.median([match['roles'][role]['rtt'] or 0 for match in good]):.0f}")
        row("Sent / received, kB a second", lambda role: " / ".join(
            f"{total(role, key) / 1000 / sum(match['roles'][role]['seconds'] for match in good):.1f}" for key in ("up", "down")))
    lines += ["", "| Seed | Winner (1: guard first) | Rounds: ending, seconds, score | Own position off at worst, cm (guard, thief) | Problems |", "|---|---|---|---|---|"]
    for run, match, problems in matches:
        worst = ", ".join(centimetres(max(match["roles"][role]["errors"], default=None)) for role in ROLES)
        after = "; ".join(f"{r['ending']} {r['t']:.0f} s {r['score']}" for r in match["rounds"]) or "-"
        lines.append(f"| {run['seed']} | {'-' if match['winner'] is None else match['winner']} | {after} | {worst} | {'; '.join(problems) or '-'} |")
    report = out / "report.md"
    report.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return report, len(good) == len(matches)


# ---------------------------------------------------------------------------------------------- playing

def play(args, roles):
    """A server, a window for each role in `roles`, a bot for the rest; over when a window is closed."""
    port = usable_port(args.port)
    folder = ROOT / "out" / "duel" / "play"
    folder.mkdir(parents=True, exist_ok=True)
    processes, windows, bots = [], [], []

    def start(name, command):
        with open(folder / f"{name}.log", "wb") as output:
            processes.append(subprocess.Popen(command, stdout=output, stderr=output))
        return processes[-1]

    try:
        server = start("server", server_command(args, port, 0))
        if not wait_for_server(server, folder / "server.log"):
            sys.exit(f"the server did not start: see {folder / 'server.log'}")
        for i, role in enumerate(roles):
            layout = ((10 + i * (args.width + 10), 60), (args.width, args.width * 10 // 9)) if len(roles) > 1 else (None, None)
            windows.append(start(role, window_command(args, port, role, *layout)))
        for role in ROLES:
            if role not in roles:
                bots.append(start(role, bot_command(args, port, role, int(time.time()) % 100000, quits=False)))
        print(f"Playing on 127.0.0.1:{port}. Close {'a' if len(roles) > 1 else 'the'} window to end. Logs: {folder}")
        while all(window.poll() is None for window in windows) and server.poll() is None:
            time.sleep(0.2)
            for bot in [bot for bot in bots if bot.poll() is not None]:
                print(f"The other player ended by himself (exit code {bot.returncode}): close the window and start again. Logs: {folder}")
                bots.remove(bot)
    except KeyboardInterrupt:
        pass
    finally:
        stop(processes)


def drive(args):
    """A server, a bot, and the other player's client played from DemoProject/Drives/Duel<Role>.jsonl; its exit code."""
    folder = Path(args.out) if args.out else ROOT / "out" / "duel" / "drive"
    folder.mkdir(parents=True, exist_ok=True)
    port, other = free_port(), ROLES[1 - ROLES.index(args.role)]
    script = ROOT / "DemoProject" / "Drives" / f"Duel{'Shop' if args.with_shop else 'House' if args.map == 'house' else ''}{args.role.capitalize()}.jsonl"
    places = SHOP_PLACES.get(args.role) if args.with_shop else DRIVE_PLACES[args.map].get(args.role)
    if places is None:
        print(f"there is no drive for the {args.role} on that map")
        return 1
    processes = []

    def start(name, command):
        log = folder / f"{args.role}-{name}.log"
        with open(log, "wb") as output:
            processes.append(subprocess.Popen(command, stdout=output, stderr=output, cwd=ROOT))
        return processes[-1], log

    args.shop = args.shop and args.with_shop
    args.timed = True  # the drives try the countdown too
    try:
        server, log = start("server", server_command(args, port, 0, values=f",choose_time=60{places}"))
        if not wait_for_server(server, log):
            print(f"the server did not start: see {log}")
            return 1
        command = window_command(args, port, args.role, values=places[1:]) + ["--drive", str(script)]
        if args.headless:
            command += ["--headless", "--no-render"]
        player, log = start("player", command)
        start("bot", bot_command(args, port, other, 1, quits=False, bot=DRIVE_BOT, places=places))
        try:
            code = player.wait(timeout=DRIVE_TIME)
        except subprocess.TimeoutExpired:
            print("stopped: it took too long")
            code = 1
    finally:
        stop(processes)
    text = log.read_text(encoding="utf-8", errors="replace").splitlines()
    print("\n".join(line for line in text if "drive: " in line or "[error]" in line.lower() or "[critical]" in line.lower()))
    return code


def rejoin(args):
    """A match as on the internet, on this computer: everybody gives the match's code; one who does not is refused; the thief's program
    is killed in the middle of a round and started again. 0 when the match is played to its end all the same."""
    folder = Path(args.out) if args.out else ROOT / "out" / "duel" / "rejoin"
    folder.mkdir(parents=True, exist_ok=True)
    port, code = free_port(), secrets.token_hex(8)
    processes, failures = [], []

    def start(name, command, given=code):
        log = folder / f"{name}.log"
        env = {key: value for key, value in os.environ.items() if key != "PENUMBRA_MATCH_CODE"}
        if given:
            env["PENUMBRA_MATCH_CODE"] = given
        with open(log, "wb") as output:
            processes.append(subprocess.Popen(command, stdout=output, stderr=output, env=env))
        return processes[-1], log

    def says(log, text, seconds):
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            if text in log.read_text(encoding="utf-8", errors="replace"):
                return True
            time.sleep(0.1)
        failures.append(f"{log.name} does not say '{text}'")
        return False

    try:
        server, log = start("server", server_command(args, port, 1, values=",wait_time=0") + ["--log", str(folder / "server-own.log"), "--log-megabytes", "1"])
        if not wait_for_server(server, log):
            print(f"the server did not start: see {log}")
            return 1
        stranger, _ = start("stranger", bot_command(args, port, "thief", 3, quits=True), given="not-the-code")
        says(folder / "stranger.log", "the server refused us: code", 120) # a debug build takes half a minute to start
        start("guard", bot_command(args, port, "guard", 1, quits=True))
        thief, _ = start("thief", bot_command(args, port, "thief", 1, quits=True))
        if says(log, "round 1 starts", 120):
            time.sleep(1)
            thief.kill()
            says(log, "thief left", 15)
            start("thief-again", bot_command(args, port, "thief", 1, quits=True))
            says(log, "thief is back", 40)
        deadline = time.monotonic() + ROUNDS * (args.round_time + 20) + STARTUP_TIME
        for process in processes:
            if process not in (stranger, thief):
                try:
                    if process.wait(timeout=max(1, deadline - time.monotonic())) != 0:
                        failures.append(f"{Path(process.args[0]).name} ended with exit code {process.returncode}")
                except subprocess.TimeoutExpired:
                    failures.append("the match does not end")
                    break
        says(log, "round 2 over", 1)
        says(log, "the match is over", 1)
    finally:
        stop(processes)
    for log in folder.glob("*.log*"):
        if code in log.read_text(encoding="utf-8", errors="replace"):
            failures.append(f"the code is in {log.name}")
    print("\n".join(failures) or "refused without the code, gone, back, and played to the end")
    return 1 if failures else 0


# ---------------------------------------------------------------------------------------------- main

def main():
    parser = argparse.ArgumentParser(description="Two players over the network on one computer (docs/Multiplayer.md).")
    commands = parser.add_subparsers(dest="command", required=True)
    line = argparse.ArgumentParser(add_help=False)
    line.add_argument("--map", choices=sorted(SCENES), help="house: thirteen rooms round a courtyard, in a garden (the default); lab: nine rooms (the default of drive)")
    line.add_argument("--ping", type=float, default=0, help="milliseconds added to each player's round trip")
    line.add_argument("--jitter", type=float, default=0, help="milliseconds: up to this much more, each way")
    line.add_argument("--loss", type=float, default=0, help="percent of datagrams lost, each way")
    line.add_argument("--no-rewind", dest="rewind", action="store_false",
                      help="judge a blow by where the other one is when it reaches the server, not by what the striker saw")
    line.add_argument("--timed", action="store_true",
                      help="as in a match online: 20 s at most to choose what to steal, 3 s of countdown, 6 s between rounds (else chance draws them and nobody waits)")
    line.add_argument("--choose", action="store_true", help="the thief chooses what to steal, within 20 s (else chance draws it)")
    line.add_argument("--no-shop", dest="shop", action="store_false", help="nobody buys anything before a round: both start with a fixed kit")
    line.add_argument("--round-time", type=float, default=480, help="seconds a round lasts at most")
    line.add_argument("--set", default="", help="values of the match for the server and the bots, a=1,b=2: lamp=0 (the guard has none), bolts=0, locks=0 (none at first), "
                                                "bot_guard=camp, bot_guard=lock, bot_thief=snuff (Scripts/Pvp/Bots/Player.lua)")
    line.add_argument("--config", default="release", help="build to use: build/<config>/bin")
    line.add_argument("--server-program", type=Path, help="this program for the server, such as PenumbraServer (docs/Multiplayer.md, The server alone)")
    line.add_argument("--runtime", help="this PenumbraRuntime instead of --config's")
    one = commands.add_parser("play", parents=[line], help="you in a window against a bot")
    one.add_argument("--role", choices=ROLES, default="thief")
    one.add_argument("--port", type=int, default=0)
    two = commands.add_parser("both", parents=[line], help="two windows side by side")
    two.add_argument("--width", type=int, default=720, help="of each window")
    two.add_argument("--port", type=int, default=0)
    match = commands.add_parser("match", parents=[line], help="bots against bots, and a report")
    match.add_argument("--seeds", type=int, default=10)
    match.add_argument("--first-seed", type=int, default=1)
    match.add_argument("--jobs", type=int, default=2, help="matches at a time (three processes each, in real time)")
    match.add_argument("--out", help="output folder (default out/duel/<date-time>)")
    driven = commands.add_parser("drive", parents=[line], help="a player's window played from a script (DemoProject/Drives)")
    driven.add_argument("--role", choices=ROLES, default="thief")
    driven.add_argument("--with-shop", action="store_true", help="the script buys something first")
    driven.add_argument("--headless", action="store_true", help="without a window or pictures (CTest)")
    driven.add_argument("--out", help="folder for the logs (default out/duel/drive)")
    back = commands.add_parser("rejoin", parents=[line], help="a match with a code, in which a player's program dies and is started again")
    back.add_argument("--out", help="folder for the logs (default out/duel/rejoin)")
    again = commands.add_parser("report", help="write a series' report again")
    again.add_argument("folder")
    args = parser.parse_args()
    if args.command != "report":
        args.map = args.map or ("lab" if args.command == "drive" else "house")
    # Stopped from outside (a terminal closed, a task ended): leave through the `finally`s, which stop what was started.
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(1))
    if hasattr(signal, "SIGHUP"):
        signal.signal(signal.SIGHUP, lambda *_: sys.exit(1))
    if args.command == "report":
        print(write_report(args.folder)[0])
        return 0
    if not Path(base_command(args)[0]).exists():
        sys.exit(f"{base_command(args)[0]} not found: build it first (Tools/Build.sh {args.config})")
    if args.command == "match":
        return run_series(args)
    if args.command == "drive":
        return drive(args)
    if args.command == "rejoin":
        return rejoin(args)
    play(args, ROLES if args.command == "both" else (args.role,))
    return 0


if __name__ == "__main__":
    sys.exit(main())
