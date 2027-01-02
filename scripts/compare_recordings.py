"""Compares recordings, to check that a new game version didn't break the recorder.

A beta update often breaks one kind of event while everything else keeps working, and
nothing in the game tells you. Compare a new recording with an older good one:

    python scripts/compare_recordings.py old.binpb.gz new.binpb.gz

With one file it only prints that file's numbers. Needs: pip install protobuf
Exits with code 1 if something that the first recording has is missing from the last one.
"""

import gzip
import sys
from collections import Counter
from pathlib import Path

import statsgate_pb2 as sg


def load(path):
    session = sg.ClientStatSession()
    with gzip.open(path, "rb") as file:
        session.ParseFromString(file.read())
    return session


def count(session):
    """Returns event counts by name. Builds are also split by producer, and magnet pushes by target."""
    counts = Counter()
    for event in session.event_stream:
        kind = event.WhichOneof("event_type")
        if kind is None:
            counts["(unknown or removed event type)"] += 1
            continue
        counts[kind] += 1
        if kind == "build_event":
            build = event.build_event
            step = sg.BuildEventType.Name(build.type).removeprefix("BUILD_EVENT_TYPE_").lower()
            producer = sg.ProducerType.Name(build.producer).removeprefix("PRODUCER_TYPE_").lower()
            counts[f"  {producer} {step}"] += 1
        elif kind == "magnet_force":
            target = sg.MagnetTarget.Name(event.magnet_force.magnet_target).removeprefix("MAGNET_TARGET_").lower()
            counts[f"  {target}"] += 1
        elif kind == "unit_destroyed":
            kill = event.unit_destroyed
            if not kill.killer_odf and not kill.victim_odf:
                counts["  blank"] += 1
    return counts


def missing_ticks(session):
    ticks = [e.update_tick.tick for e in session.event_stream if e.WhichOneof("event_type") == "update_tick"]
    return ticks[-1] - ticks[0] + 1 - len(set(ticks)) if ticks else 0


def sort_key(name, totals):
    # Keep the indented lines under the event they belong to
    parents = {"queue": "build_event", "build": "build_event", "cancel": "build_event", "unspecified": "magnet_force",
               "blank": "unit_destroyed", "object": "magnet_force", "ordnance": "magnet_force"}
    if not name.startswith("  "):
        return (-totals[name], name, "")
    parent = parents.get(name.replace("_", " ").split()[-1], "")
    return (-totals[parent], parent, name)


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)

    names = [Path(path).name.removesuffix(".binpb.gz") for path in sys.argv[1:]]
    sessions = [load(path) for path in sys.argv[1:]]
    counts = [count(session) for session in sessions]
    totals = sum(counts, Counter())
    minutes = [max(s.header.last_tick / (s.header.tick_rate or 20) / 60, 1 / 60) for s in sessions]

    def row(name, cells):
        print(f"{name:<34}" + "".join(f"{cell:>24}" for cell in cells))

    row("", names)
    row("map", [s.header.map for s in sessions])
    row("players", [len(s.header.players) for s in sessions])
    row("minutes", [f"{m:.1f}" for m in minutes])
    row("missing ticks", [missing_ticks(s) for s in sessions])
    row("result", [sg.Outcome.Name(s.header.game_outcome).removeprefix("OUTCOME_").lower() for s in sessions])
    print("\nevents (per minute)")
    for name in sorted(totals, key=lambda n: sort_key(n, totals)):
        row(name, [f"{c[name]} ({c[name] / m:.1f})" for c, m in zip(counts, minutes)])

    if len(sessions) < 2:
        return

    gone = [name for name in totals if counts[0][name] and not counts[-1][name] and name != "  blank"]
    if gone:
        print("\nIn the first recording but not in the last one:")
        for name in sorted(gone):
            print(f"  {name.strip()} ({counts[0][name]} before)")
        print("This is either something nobody did in that match, or something the update broke.")
        sys.exit(1)
    print("\nEvery kind of event in the first recording is also in the last one.")


if __name__ == "__main__":
    main()
