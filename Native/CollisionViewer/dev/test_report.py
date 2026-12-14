"""Log examples contain synthetic values only."""
import unittest

from report import compact, module_comparison, operations, report, sync_clips


def line(op, body, slot=2, revision="100", source=20, applied=-1):
    return (f"1 State audit op={op} slot={slot} rev={revision} source={source} "
            f"applied={applied} stage={body}\n")


class ObservationReportTests(unittest.TestCase):
    def test_sync_clips_separates_retries_even_when_the_table_row_moves(self):
        first = "sync sync=active.melee controller=8:45:45:10 anim=first.md6anim"
        retry = "sync sync=active.finishing controller=6:45:45:10 anim=first.md6anim"
        entries = operations([
            line(1, first, revision="none", source=-1),
            line(1, "stop previous slot kept", revision="none", source=-1),
            line(2, first), line(2, "stop timeout"),
            line(3, retry, slot=4), line(3, "apply player=confirmed", slot=4, applied=30),
        ])
        self.assertIn("0 0 0 1 first.md6anim", " ".join(sync_clips(entries, op=3).split()))
        self.assertIn("0 0 0 1 first.md6anim", " ".join(sync_clips(entries, slot=4).split()))
        text = " ".join(sync_clips(entries).split())
        self.assertIn("0 1 0 1 first.md6anim", text)
        self.assertIn("0/1 observed", text)

    def test_sync_clips_counts_first_applications_and_incomplete_records(self):
        sync = "sync sync=active.melee controller=8:9:9:10 anim=first.md6anim"
        entries = operations([
            line(1, sync), line(1, "apply player=confirmed", applied=60),
            line(2, sync.replace(":10 ", ":11 ")), line(2, "apply player=confirmed", applied=80),
            line(3, "sync sync=master controller=8:9:9:20 anim=other.md6anim"),
            line(4, "sync sync=active.melee controller=8:9:9:21 anim=second.md6anim"),
            line(5, "sync sync=active.melee controller=8:9:10:22 anim=third.md6anim"),
            line(5, "apply player=skipped", applied=90),
            line(6, "sync sync=active.melee controller=8:9:10:24 anim=truncated"),
            line(7, "sync sync=active.melee controller=8:9:10:25 anim=third.md6anim"),
            line(7, "apply player=confirmed"), line(7, "verify step=1 partial", applied=91),
        ])
        text = " ".join(sync_clips(entries).split())
        self.assertIn("2 0 0 0 first.md6anim", text)
        self.assertIn("0 0 1 0 second.md6anim", text)
        self.assertIn("0 0 2 0 third.md6anim", text)
        self.assertIn("1/3 observed", text)
        self.assertNotIn("other.md6anim", text)

    def test_sync_probe_belongs_to_the_rejected_operation(self):
        entries = operations([line(31, "sync sync=master participants=2 node=5"),
                              line(31, "stop guarded"), line(32, "stop unavailable")])
        self.assertIn("sync=master participants=2 node=5", report(entries, op=31, details=True))
        self.assertNotIn("participants", report(entries, op=32, details=True))

    def test_decoded_frames_stay_with_their_own_sample(self):
        stream = [
            line(20, "capture baseline"),
            line(20, "control step=0 saved"),
            line(20, "pose step=0 blendTick=20"),
            line(21, "apply confirmed", applied=60),
            line(21, "verify step=1 live", applied=60),
            line(21, "pose step=1 blendTick=64", applied=60),
            line(21, "pose step=2 ignored", applied=60),
        ]
        entries = operations(stream)
        detail = report(entries, details=True)
        self.assertIn("pose blendTick=20", detail)
        self.assertIn("pose blendTick=64", detail)
        self.assertNotIn("ignored", detail)
        self.assertNotIn("blendTick", report(entries))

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

    def test_late_convergence_cannot_hide_a_first_step_reset(self):
        aligned = "tick=90 node=8->8 charge=0.66->0.66 chargeState=2->2 hands=match item=match world=match"
        entries = operations([
            line(51, "check tick=20"),
            line(51, "apply actionOwner=confirmed", applied=90),
            line(51, "verify step=0 tick=90 node=8->9 charge=0.66->0 chargeState=2->0 "
                     "hands={action=diff.node(8->9)} item={id=diff.count(1->2)} world=match "
                     "actionSample=owner=123 chargeState=2", applied=90),
            line(51, "verify step=10 " + aligned, applied=90),
            line(52, "check tick=90"),
            line(52, "verify step=0 " + aligned, applied=90),
        ])
        text = report(entries, summary=True)
        self.assertIn("op=51 verify checkToApplyTicks=70 step0=diff.node,charge,chargeState,hands,item", text)
        self.assertIn("op=52 verify checkToApplyTicks=0 step0=match", text)

    def test_missing_first_sample_or_backwards_tick_is_inconclusive(self):
        entries = operations([
            line(51, "check tick=91"),
            line(51, "verify step=1 node=3->3", applied=90),
            line(52, "verify step=0 tick=90 node=3->3 charge=missing.live chargeState=2->2 "
                     "hands=skipped.owner item=match world=diff.id", applied=90),
        ])
        text = report(entries, summary=True)
        self.assertIn("op=51 verify checkToApplyTicks=? step0=unknown.node,charge,chargeState,hands,item", text)
        self.assertIn("op=52 verify checkToApplyTicks=? step0=unknown.charge,hands", text)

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

    def test_module_progress_error_uses_source_mode_clock_and_identity(self):
        def sample(elapsed, progress, secondary="mod", state=2):
            return (f"tick=55 elapsed={elapsed} actionSample=owner=123 itemDecl=item primaryMod=- "
                    f"secondaryMod={secondary} chargeState={state} moduleProgress={progress} moduleDuration=25")

        entries = operations([
            line(100, "capture temporary"),
            line(100, "control step=0 " + sample(0, .25)),
            line(101, "verify step=0 " + sample(0, 0)),
            line(101, "verify step=1 " + sample(10, .35, "other")),
            line(101, "verify step=10 " + sample(20, .45)),
            line(101, "verify step=60 " + sample(90, 1, state=3)),
            line(102, "verify step=0 " + sample(0, 0), revision="import-20"),
        ])
        self.assertIn("moduleDeltaPP=-25.00/owner/0.00/0.00", report(entries, op=101, summary=True))
        self.assertNotIn("moduleDeltaPP=", report(entries, op=102, summary=True))

    def test_full_charge_and_discharge_are_separate_measurements(self):
        sample = ("tick=51 elapsed=0 actionSample=owner=123 itemDecl=item primaryMod=- "
                  "secondaryMod=mod chargeState=3 moduleProgress=1 moduleDuration=25")
        zero = sample.replace("moduleProgress=1", "moduleProgress=0")
        self.assertEqual(module_comparison(sample, [zero, "", sample, ""]), " moduleDeltaPP=-100.00/-/0.00/-")
        self.assertEqual(module_comparison(sample.replace("chargeState=3", "chargeState=4"), [zero]), "")
        self.assertEqual(module_comparison(sample, [sample.replace("moduleProgress=1", "moduleProgress=nan")]), "")

    def test_control_path_keeps_time_and_input_divergence_after_nodes_converge(self):
        entries = operations([
            line(100, "capture original"),
            line(100, "control step=0 elapsed=0 input=none->none node=12->12"),
            line(100, "control step=1 elapsed=70 input=none->attack node=12->14"),
            line(100, "control step=10 elapsed=500 input=none->none node=12->15"),
            line(101, "verify step=0 elapsed=0 input=none->none node=12->11"),
            line(101, "verify step=1 elapsed=74 input=none->none node=12->11"),
            line(101, "verify step=10 elapsed=450 input=none->none node=12->15"),
            line(101, "verify step=60 elapsed=2000 input=none->none node=12->15"),
            line(102, "verify step=0 elapsed=0 input=none->none node=12->11", revision="import-20"),
        ])
        self.assertIn("control~load=12~11/*14~11/*15~15/- tickDelta=0/4/-50/-",
                      report(entries, op=101, summary=True))
        self.assertNotIn("control~load=", report(entries, op=102, summary=True))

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
