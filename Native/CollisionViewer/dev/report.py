"""Summarize a single captured frame and its restores from the LAB Plus dev log."""
import argparse
from collections import Counter
import os
from pathlib import Path
import re

HEADER = re.compile(
    r"^\d+ State audit op=(\d+) slot=(10|[1-9]) rev=(\d+|import-\d+|none) "
    r"source=(-?\d+) applied=(-?\d+) stage=([\w-]+) (.*)$"
)


def operations(lines, slot=None):
    result = {}
    for line in lines:
        match = HEADER.match(line.rstrip())
        if not match:
            continue
        op, number, revision, source, applied, stage, body = match.groups()
        if slot is not None and int(number) != slot:
            continue
        if stage in ("verify", "control", "before-scalars", "pose"):
            step = re.match(r"step=(0|1|10|60) (.+)$", body)
            if not step:
                continue
            stage, body = (stage, int(step[1])), step[2]
        elif stage not in ("capture", "check", "apply", "sync", "stop"):
            continue
        key = (int(number), revision, int(source), int(op))
        entry = result.setdefault(key, {})
        if applied != "-1":
            entry["applied"] = applied
            if stage == "apply":
                entry["apply_tick"] = applied
        entry[stage] = body
    return result


def field(body, name):
    match = re.search(r"(?:^| )" + re.escape(name) + r"=([^ ]+)", body)
    return match[1] if match else "?"


def sync_clips(entries, op=None, slot=None):
    """Summarize load requests in active scenes, counting each controller lifetime once."""
    seen = set()
    counts = {}
    for (number, revision, source, request), entry in entries.items():
        sync = entry.get("sync", "")
        if revision == "none" or source < 0 or not field(sync, "sync").startswith("active."):
            continue
        path = field(sync, "anim")
        controller = field(sync, "controller").split(":")
        if not path.endswith(".md6anim") or len(controller) != 4 or not all(v.isdigit() for v in controller):
            continue
        # Table indices can change while identity, generation and birth tick stay the same.
        key = tuple(controller[1:])
        repeated = key in seen
        seen.add(key)
        if (op is not None and request != op) or (slot is not None and number != slot):
            continue
        row = counts.setdefault(path, Counter())
        if repeated:
            row["later"] += 1
        elif "stop" in entry:
            row["stopped"] += 1
        elif field(entry.get("apply", ""), "player") == "confirmed" and "apply_tick" in entry:
            row["applied"] += 1
        else:
            row["unknown"] += 1
    lines = ["First observed load per controller in this log. Death and pose are not checked.",
             "applied stopped unknown later clip"]
    for path, row in sorted(counts.items()):
        lines.append(f"{row['applied']:7} {row['stopped']:7} {row['unknown']:7} {row['later']:5} {path}")
    confirmed = sum(row["applied"] > 0 for row in counts.values())
    lines.append(f"Unique clips with confirmed first application: {confirmed}/{len(counts)} observed.")
    return "\n".join(lines)


def compact(body):
    if not body:
        return "no observation"
    main, _, serializer = body.partition(" serializer=")
    if not serializer or not main.startswith("tick="):
        return main
    main, _, action = main.partition(" actionSample=")
    # The first actor example can have a different identity at the next step.
    actor = re.search(r" ai\[(\d+)\]=([^ ]+)", main)
    player, _, actors = main.partition(" ai[")
    hands = player.partition(" hands=")[2].partition(" item=")[0]
    item = player.partition(" item=")[2].partition(" world=")[0]

    def first(section):
        issue = re.search(r"(?:diff|incompatible|missing|skipped)\.[^\s}]+", section)
        return issue[0] if issue else section or "?"

    charge = field(player, "charge").split("->")[-1]
    if re.fullmatch(r"\d+(?:\.\d+)?(?:e[+-]?\d+)?", charge):
        charge = f"{100 * float(charge):.3f}%"
    text = (f"+{field(player, 'elapsed')}t node={field(player, 'node')} charge={charge} "
            f"hands={first(hands)} item={first(item)} world={field(player, 'world')} "
            f"events={field(player, 'events')}")
    if " actionClocks=" in player:
        text += " actionClocks=" + field(player, "actionClocks")
    if actor:
        text += f" ai[{actor[1]}]={first(actors.partition(' hpDelta=')[0].partition(']=')[2])}"
    else:
        text += " ai=" + (field(main, "actorGraphs") if " actorGraphs=" in main else "missing")
    if action:
        if action.startswith("owner="):
            text += " " + " ".join(f"{key}={field(action, key)}" for key in
                                   ("owner", "mode", "canShoot", "allowed", "release", "inhibited", "fireState",
                                    "chargeState", "nextFire", "canAttack", "reloadEnd", "canCharge"))
            if " itemDecl=" in action:
                text += " " + " ".join(f"{key}={field(action, key)}" for key in
                                       ("itemDecl", "primaryMod", "secondaryMod", "moduleProgress"))
            if " eventPercent=" in action:
                text += f" eventPercent={field(action, 'eventPercent')} eventValues={field(action, 'eventValues')}"
        else:
            text += " action=" + action
    return text


def initial_action(entry):
    """Compare only the instant of application. Later convergence cannot hide a reset."""
    start = field(entry.get("check", ""), "tick")
    end = entry.get("applied", "?")
    delay = "?"
    if start.isdecimal() and end.isdecimal() and int(end) >= int(start):
        delay = str(int(end) - int(start))

    body = entry.get(("verify", 0), "").partition(" actionSample=")[0]
    differences = []
    unknown = []
    for key in ("node", "charge", "chargeState"):
        pair = field(body, key).split("->")
        if len(pair) != 2 or not all(re.fullmatch(r"-?\d+(?:\.\d+)?(?:e[+-]?\d+)?", v) for v in pair):
            unknown.append(key)
        elif pair[0] != pair[1]:
            differences.append(key)
    for key, following in (("hands", "item"), ("item", "world")):
        section = body.partition(f" {key}=")[2].partition(f" {following}=")[0].strip()
        if "diff." in section or "incompatible." in section:
            differences.append(key)
        elif section != "match":
            unknown.append(key)

    result = "match"
    if differences:
        result = "diff." + ",".join(differences)
    if unknown:
        result = (result + "/" if differences else "") + "unknown." + ",".join(unknown)
    return f"checkToApplyTicks={delay} step0={result}"


def module_comparison(source, steps):
    """Use a paired control only. Never infer a module from the load destination."""
    def sample(body, key):
        return field(body.partition("actionSample=")[2], key)

    def identity(body):
        return tuple(sample(body, key) for key in ("owner", "itemDecl", "primaryMod", "secondaryMod"))

    target = identity(source)
    if "?" in target or not source:
        return ""

    def delta(body):
        if not body or "?" in identity(body):
            return "-"
        if identity(body) != target:
            return "owner"
        age = field(body, "elapsed")
        progress = sample(source, "moduleProgress")
        actual = sample(body, "moduleProgress")
        duration = sample(source, "moduleDuration")
        if not age.isdecimal() or not duration.isdecimal():
            return "-"
        try:
            progress, actual = float(progress), float(actual)
        except ValueError:
            return "-"
        if not (0 <= actual <= 1 and 0 <= progress <= 1):
            return "-"
        state = sample(source, "chargeState")
        if state == "2" and 0 < progress < 1 and int(duration) > 0:
            expected = min(1, progress * (1 + int(age) / int(duration)))
        elif state == "3" and progress == 1:
            expected = 1
        else:
            return "-"
        error = 100 * (actual - expected)
        return "0.00" if abs(error) < 0.005 else f"{error:.2f}"

    errors = [delta(body) for body in steps]
    return " moduleDeltaPP=" + "/".join(errors) if any(value != "-" for value in errors) else ""


def action_summary(entry, stage, source=""):
    """Report observed values without treating a missing step as a failed restore."""
    if "stop" in entry:
        return "stop " + entry["stop"]
    initial = entry.get(("before-scalars", 0), entry.get(("control", 0), ""))

    def observed(body, key):
        return field(body, key).split("->")[-1]

    def percent(value):
        try:
            scaled = 100 * float(value)
            return "0.00" if abs(scaled) < 0.005 else f"{scaled:.2f}"
        except ValueError:
            return "-"

    steps = [entry.get((stage, step), "") for step in (0, 1, 10, 60)]
    charges = "/".join(percent(observed(body, "charge")) for body in steps)
    errors = "/".join(percent(field(body, "linearChargeDelta")) for body in steps)
    threshold = percent(observed(initial, "eventThreshold"))
    count = observed(initial, "eventParams")
    clocks = field(entry.get("apply", ""), "actionClocks")
    def item(body):
        keys = ("itemDecl", "primaryMod", "secondaryMod")
        return "/".join(field(body, name).rsplit("/", 1)[-1] for name in keys)

    modules = ""
    if any(field(body, "itemDecl") != "?" for body in [initial, *steps]):
        progress = "/".join(percent(field(body, "moduleProgress")) for body in steps)
        modules = (f" item/primary/secondary={item(initial)}->{item(steps[2])}"
                   f" owner={field(entry.get('apply', ''), 'actionOwner')} module%={progress}")
    if stage == "verify":
        modules += module_comparison(source, steps)
    timing = " " + initial_action(entry) if stage == "verify" else ""
    return (f"{stage}{timing} from={observed(initial, 'node')} clocks={clocks} "
            f"priorEvent%={threshold} params={count} charge%={charges} deltaPP={errors}{modules}")


def paired_nodes(control, entry):
    """Show the two actual paths. Divergent controls invalidate later comparisons too."""
    samples, offsets = [], []
    comparable = True
    for step in (0, 1, 10, 60):
        saved = control.get(("control", step), "").partition(" hands=")[0]
        live = entry.get(("verify", step), "").partition(" hands=")[0]
        ages = [field(body, "elapsed") for body in (saved, live)]
        offsets.append(str(int(ages[1]) - int(ages[0])) if all(a.isdecimal() for a in ages) else "-")
        inputs = [field(body, "input").split("->")[-1] for body in (saved, live)]
        if inputs[0] != inputs[1] or any(value == "?" or value.startswith(("missing", "skipped"))
                                         for value in inputs):
            comparable = False
        nodes = [field(body, "node").split("->")[-1] for body in (saved, live)]
        if not all(n.isdecimal() for n in nodes):
            samples.append("-")
        else:
            samples.append(("" if comparable else "*") + "~".join(nodes))
    if all(value == "-" for value in samples):
        return ""
    return " control~load=" + "/".join(samples) + " tickDelta=" + "/".join(offsets)


def report(entries, last=3, op=None, details=False, summary=False):
    focus = next((k for k in reversed(entries) if op is None or k[-1] == op), None)
    if focus is None:
        return "No matching State audit operation."
    number, revision, source, _ = focus
    keys = [k for k in entries if k[:3] == focus[:3] and (op is None or k == focus)]
    capture = next((k for k in keys if "capture" in entries[k]), None)
    loads = [k for k in keys if k != capture]
    lines = [f"Slot {number} rev={revision} source={source} | {len(loads)} load/stop record(s)"]
    control = next((entry for k, entry in entries.items()
                    if k[:3] == focus[:3] and "capture" in entry and revision.isdecimal()), {}) if summary else {}
    if summary:
        lines.append("Steps 0/1/10/60. deltaPP = observed minus linear expectation in percentage points.")
        lines.append("moduleDeltaPP uses paired running/full charges. owner = item or modifier mismatch.")
        if control:
            lines.append("control~load shows node ids at equal step numbers. * = different or missing input "
                         "at this or an earlier sample. tickDelta = load elapsed minus control elapsed.")
    for key in ([capture] if capture else []) + loads[-last:]:
        entry = entries[key]
        stage = "control" if "capture" in entry else "verify"
        if summary:
            comparison = paired_nodes(control, entry) if stage == "verify" and control and "stop" not in entry else ""
            lines.append(f"op={key[-1]} " + action_summary(entry, stage, control.get(("control", 0), "")) + comparison)
            continue
        lines.append(f"op={key[-1]} applied={entry.get('applied', '-')} {stage}")
        for name in ("capture", "check", "apply", "sync", "stop"):
            if name in entry:
                lines.append(f"  {name} {entry[name]}")
        if "stop" in entry:
            continue
        if stage == "verify":
            before = entry.get(("before-scalars", 0), "")
            lines.append("  before " + (before if details and before else compact(before)))
        previous = None
        for step in (0, 1, 10, 60):
            body = entry.get((stage, step), "")
            lines.append(f"  {step:>2}  " + (body if details and body else compact(body)))
            if details and ("pose", step) in entry:
                lines.append("      pose " + entry[("pose", step)])
            serializer = body.partition(" serializer=")[2]
            if not details and serializer and serializer != previous:
                lines.append("      serializer " + serializer)
                previous = serializer
    return "\n".join(lines)


def main():
    default = Path(os.environ.get("LOCALAPPDATA", ".")) / "labplus/viewer-runtime/VulkanViewer.log"
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--log", type=Path, default=default)
    parser.add_argument("--slot", type=int, choices=range(1, 11))
    parser.add_argument("--op", type=int)
    parser.add_argument("--last", type=int, default=3, help="loads of the latest revision to show")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--details", action="store_true", help="include input, charge and all serializer fields")
    mode.add_argument("--summary", action="store_true", help="one line per action, including clock and progress error")
    mode.add_argument("--sync-clips", action="store_true", help="group all scene loads by clip and separate retries")
    args = parser.parse_args()
    if args.last <= 0:
        parser.error("--last must be positive")
    try:
        with args.log.open(encoding="utf-8", errors="replace") as stream:
            if args.sync_clips:
                stages = (" stage=sync ", " stage=apply ", " stage=stop ")
                rows = (line for line in stream if any(tag in line for tag in stages))
                print(sync_clips(operations(rows), args.op, args.slot))
            else:
                print(report(operations(stream, args.slot), args.last, args.op, args.details, args.summary))
    except OSError as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
