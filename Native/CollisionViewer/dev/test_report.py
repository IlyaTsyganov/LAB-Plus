"""Log examples contain synthetic values only."""
import unittest

from report import compact, operations, report


def line(op, body, slot=2, revision="100", source=20, applied=-1):
    return (f"1 State audit op={op} slot={slot} rev={revision} source={source} "
            f"applied={applied} stage={body}\n")


class ObservationReportTests(unittest.TestCase):
    def test_filters_slot_and_revision_and_keeps_control(self):
        stream = [
            line(51, "apply previous", revision="51"),
            line(100, "capture latest"),
            line(100, "control step=0 baseline"),
            line(104, "stop cancelled"),
            line(105, "check compatible"),
            line(105, "apply confirmed", applied=78),
            line(105, "verify step=1 first", applied=78),
            line(107, "capture other", slot=10),
            line(108, "verify step=11 invalid"),
            "truncated line",
        ]
        entries = operations(stream, slot=2)
        text = report(entries, last=1)
        self.assertIn("2 load/stop record(s)", text)
        self.assertIn("baseline", text)
        self.assertIn("op=105 applied=78", text)
        self.assertIn("first", text)
        self.assertIn("no observation", text)
        for token in ("previous", "cancelled", "other", "invalid"):
            self.assertNotIn(token, text)
        cancelled = report(entries, op=104)
        self.assertIn("stop cancelled", cancelled)
        self.assertNotIn("no observation", cancelled)

    def test_action_summary_preserves_missing_steps_and_signed_error(self):
        entries = operations([
            line(50, "before-scalars step=0 node=4->7 eventThreshold=0.25->0.5 eventParams=2->4"),
            line(50, "apply actionClocks=confirmed", applied=60),
            line(50, "verify step=0 charge=0.25->0 linearChargeDelta=-0.25", applied=60),
            line(50, "verify step=10 charge=0.25->0.6 linearChargeDelta=0.01", applied=60),
            line(51, "stop cancelled"),
        ])
        text = report(entries, summary=True)
        self.assertIn("from=7 clocks=confirmed priorEvent%=50.00 params=4", text)
        self.assertIn("charge%=0.00/-/60.00/- deltaPP=-25.00/-/1.00/-", text)
        self.assertIn("op=51 stop cancelled", text)

    def test_owner_and_both_modifiers_do_not_assume_a_secondary_only_module(self):
        entries = operations([
            line(50, "before-scalars step=0 itemDecl=x/first primaryMod=x/a secondaryMod=-"),
            line(50, "apply actionOwner=confirmed", applied=60),
            line(50, "verify step=10 itemDecl=x/second primaryMod=x/b secondaryMod=x/c moduleProgress=0.61",
                 applied=60),
        ])
        text = report(entries, summary=True)
        self.assertIn("item/primary/secondary=first/a/-->second/b/c", text)
        self.assertIn("owner=confirmed module%=-/-/61.00/-", text)

    def test_import_does_not_reuse_capture_id(self):
        entries = operations([
            line(100, "capture original"),
            line(101, "apply confirmed", revision="import-20", applied=34),
            line(101, "verify step=0 missing.live serializer=missing.owner",
                 revision="import-20", applied=34),
        ])
        self.assertNotIn("original", report(entries))
        self.assertIn("missing.live", report(entries))
        self.assertIn("serializer=missing.owner", report(entries, details=True))
        self.assertIn("No matching", report(entries, op=900))

    def test_compact_shows_separate_groups_and_action_deadlines(self):
        sample = ("tick=90 elapsed=5 charge=0.1->0.25 node=3->4 "
                  "hands={action=match route=diff.index(1->2,d=1)} item=skipped.owner "
                  "actionClocks=match world=match events=missing.live ai[3]=incompatible.generation[3](1->2,d=1) "
                  "ai[9]=match hpDelta=0 actionSample=owner=6 canShoot=1 canCharge=234 "
                  "eventPercent=0.5 eventValues=3 serializer=missing.layout")
        text = compact(sample)
        for token in ("25.000%", "3->4", "hands=diff.index", "item=skipped.owner",
                      "ai[3]=incompatible.generation", "canCharge=234", "canShoot=1", "eventValues=3",
                      "actionClocks=match", "eventPercent=0.5"):
            self.assertIn(token, text)
        self.assertNotIn("ai[9]", text)
        self.assertIn("ai=missing.source", compact(
            "tick=78 elapsed=0 actorGraphs=missing.source serializer=missing.owner"))
