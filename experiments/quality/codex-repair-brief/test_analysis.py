import unittest

import analysis


def row(seconds, accepted=True, inp=80, cache=64, out=20):
    metrics = analysis.token_metrics({"input_tokens": inp, "cached_input_tokens": cache, "output_tokens": out})
    metrics.update(packet_seconds=.1, agent_seconds=seconds-1, end_to_end_seconds=seconds)
    return {"accepted": accepted, "metrics": metrics}


class RepairExperiment(unittest.TestCase):
    def test_failures_are_charged(self):
        result = analysis.summary([row(10), row(5, accepted=False, inp=60, cache=34, out=5)])
        self.assertEqual(result["accepted"], 1)
        self.assertEqual(result["metrics"]["total_tokens"]["per_accepted"], 165)
        self.assertEqual(result["metrics"]["uncached_input_plus_output"]["per_accepted"], 67)
        self.assertEqual(result["metrics"]["end_to_end_seconds"]["per_accepted"], 15)
        self.assertIsNone(analysis.summary([row(5, False)])["metrics"]["total_tokens"]["per_accepted"])

    def test_inclusive_gate_and_independent_constraints(self):
        def decide(brief, plain=None):
            arms = {"plain": analysis.summary(plain or [row(100)]), "brief": analysis.summary(brief)}
            return analysis.gate(arms, {"deep": arms})["met"]
        self.assertTrue(decide([row(85)]))
        self.assertFalse(decide([row(85.001)]))
        self.assertFalse(decide([row(84, inp=81)]))
        self.assertFalse(decide([row(40), row(40, False)], [row(100), row(100)]))

    def test_incomplete_usage_and_unobserved_cases(self):
        unknown = row(80, cache=None)
        arms = {"plain": analysis.summary([row(100)]), "brief": analysis.summary([unknown])}
        self.assertIsNone(arms["brief"]["metrics"]["uncached_input_tokens"]["total"])
        self.assertFalse(analysis.gate(arms, {"deep": arms})["met"])
        empty = analysis.summary([row(8, False)])
        self.assertFalse(analysis.gate(arms, {"deep": {"plain": empty, "brief": empty}})["met"])


if __name__ == "__main__":
    unittest.main()
