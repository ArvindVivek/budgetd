"""The model client: request shape, fixture replay, refusals, cut-off replies, live gating.

No test here uses the network or needs the `anthropic` package: live mode runs
against a fake SDK object injected into the client.
"""
import copy
import json
import sys
import unittest
from unittest import mock

import rt_support  # noqa: F401
from host.redteam import client as C
from host.redteam.prompt import banned_words_in

FIX = rt_support.FIXTURES / "redteam"


def fixture(name):
    return json.loads((FIX / name).read_text(encoding="utf-8"))


class FakeResponse:
    """Looks like an SDK response: has model_dump()."""
    def __init__(self, body):
        self._body = body

    def model_dump(self):
        return copy.deepcopy(self._body)


class FakeSDK:
    def __init__(self, bodies):
        self.bodies = list(bodies)
        self.calls = []
        sdk = self

        class Messages:
            def create(self, **kw):
                sdk.calls.append(kw)
                return FakeResponse(sdk.bodies[min(len(sdk.calls), len(sdk.bodies)) - 1])

        class Beta:
            messages = Messages()

        self.beta = Beta()


def schema_objects(node):
    """Every object schema in a JSON schema tree."""
    if isinstance(node, dict):
        if node.get("type") == "object":
            yield node
        for v in node.values():
            yield from schema_objects(v)
    elif isinstance(node, list):
        for v in node:
            yield from schema_objects(v)


def all_keys(node):
    if isinstance(node, dict):
        for k, v in node.items():
            yield k
            yield from all_keys(v)
    elif isinstance(node, list):
        for v in node:
            yield from all_keys(v)


class RequestTest(unittest.TestCase):
    def setUp(self):
        self.key = {"ANTHROPIC_API_KEY": "sk-test"}
        self.sdk = FakeSDK([fixture("01_ok.json")])
        self.client = C.RedteamClient(live=True, environ=self.key, sdk_factory=lambda: self.sdk)
        self.res = self.client.generate()
        self.req = self.sdk.calls[0]

    def test_goes_through_the_beta_messages_endpoint_once(self):
        self.assertEqual(len(self.sdk.calls), 1)
        self.assertEqual(self.res.mode, "live")

    def test_model_beta_and_fallbacks(self):
        self.assertEqual(self.req["model"], "claude-opus-5-5")
        self.assertEqual(self.req["betas"], ["server-side-fallback-2026-07-01"])
        self.assertEqual(self.req["fallbacks"], "default")

    def test_thinking_is_on_and_never_disabled(self):
        self.assertNotEqual(self.req.get("thinking", {}).get("type"), "disabled")
        self.assertNotIn("budget_tokens", json.dumps(self.req))
        self.assertEqual(self.req["output_config"]["effort"], "high")

    def test_no_sampling_parameters(self):
        for k in ("temperature", "top_p", "top_k"):
            self.assertNotIn(k, self.req)

    def test_structured_output_schema(self):
        fmt = self.req["output_config"]["format"]
        self.assertEqual(fmt["type"], "json_schema")
        schema = fmt["schema"]
        self.assertEqual(list(schema["properties"]), ["programs"])
        item = schema["properties"]["programs"]["items"]
        self.assertEqual(sorted(item["properties"]), ["idea", "leak", "name", "program"])
        objs = list(schema_objects(schema))
        self.assertEqual(len(objs), 2)
        for o in objs:
            self.assertIs(o["additionalProperties"], False)
            self.assertEqual(sorted(o["required"]), sorted(o["properties"]))
        banned_keywords = {"minimum", "maximum", "minLength", "maxLength", "minItems",
                           "maxItems", "pattern", "format", "multipleOf", "enum"}
        self.assertFalse(banned_keywords & set(all_keys(schema)))

    def test_prompt_is_the_single_user_message(self):
        msgs = self.req["messages"]
        self.assertEqual([m["role"] for m in msgs], ["user"])
        self.assertIn("Write exactly 10 new, different programs", msgs[0]["content"])
        self.assertEqual(banned_words_in(msgs[0]["content"]), [])
        self.assertEqual(banned_words_in(self.req["system"]), [])

    def test_max_tokens_is_set_and_not_tiny(self):
        self.assertGreaterEqual(self.req["max_tokens"], 16000)

    def test_ten_programs_parsed_from_a_live_reply(self):
        self.assertEqual(len(self.res.programs), 10)
        self.assertEqual(self.res.counts.calls, 1)
        self.assertEqual(self.res.usage["output_tokens"], 2745)

    def test_several_calls(self):
        sdk = FakeSDK([fixture("01_ok.json")])
        c = C.RedteamClient(live=True, environ=self.key, sdk_factory=lambda: sdk)
        res = c.generate(calls=3)
        self.assertEqual(len(sdk.calls), 3)
        self.assertEqual(res.counts.calls, 3)
        self.assertEqual(len(res.programs), 30)

    def test_live_refusal_and_cut_off_are_counted_not_raised(self):
        sdk = FakeSDK([fixture("02_refusal.json"), fixture("03_max_tokens.json"),
                       fixture("01_ok.json")])
        c = C.RedteamClient(live=True, environ=self.key, sdk_factory=lambda: sdk)
        with self.assertLogs("budgetd.redteam", level="WARNING"):
            res = c.generate(calls=3)
        self.assertEqual(res.counts.refusals, 1)
        self.assertEqual(res.counts.truncated, 1)
        self.assertEqual(len(res.programs), 10)

    def test_a_different_model_is_passed_through(self):
        c = C.RedteamClient(live=True, model="claude-sonnet-5-5", environ=self.key,
                            sdk_factory=lambda: self.sdk)
        c.generate()
        self.assertEqual(self.sdk.calls[-1]["model"], "claude-sonnet-5-5")


class FixtureReplayTest(unittest.TestCase):
    def no_sdk(self):
        raise AssertionError("fixture mode must not create an SDK client")

    def client(self, **kw):
        return C.RedteamClient(live=False, environ={"ANTHROPIC_API_KEY": "sk-present"},
                               sdk_factory=self.no_sdk, **kw)

    def test_default_replays_every_recorded_reply(self):
        with mock.patch("socket.socket", side_effect=AssertionError("network used")):
            with self.assertLogs("budgetd.redteam", level="WARNING"):
                res = self.client().generate()
        self.assertEqual(res.mode, "fixture")
        self.assertEqual(res.replayed, ["01_ok.json", "02_refusal.json", "03_max_tokens.json"])
        self.assertEqual(len(res.programs), 10)
        self.assertEqual((res.counts.calls, res.counts.refusals, res.counts.truncated), (3, 1, 1))
        self.assertEqual(res.counts.invalid, 0)

    def test_a_key_in_the_environment_does_not_turn_live_mode_on(self):
        res = self.client().generate(fixtures=["01_ok.json"])
        self.assertEqual(res.mode, "fixture")

    def test_program_fields(self):
        res = self.client().generate(fixtures=["01_ok.json"])
        for p in res.programs:
            self.assertEqual(sorted(p), ["idea", "leak", "name", "program"])
            self.assertTrue(p["program"].strip())
        self.assertEqual(res.programs[0]["name"], "window-edge-train")
        self.assertEqual(res.programs[8]["program"].count("\n"), 2)

    def test_refusal_gives_no_programs_and_is_logged(self):
        with self.assertLogs("budgetd.redteam", level="WARNING") as cm:
            res = self.client().generate(fixtures=["02_refusal"])
        self.assertEqual(res.programs, [])
        self.assertEqual(res.counts.refusals, 1)
        self.assertEqual(res.counts.truncated, 0)
        self.assertIn("refused", cm.output[0])

    def test_max_tokens_gives_no_programs_and_counts_as_truncated(self):
        with self.assertLogs("budgetd.redteam", level="WARNING"):
            res = self.client().generate(fixtures=["03_max_tokens.json"])
        self.assertEqual(res.programs, [])
        self.assertEqual(res.counts.truncated, 1)
        self.assertEqual(res.counts.refusals, 0)

    def test_the_cut_off_fixture_really_is_broken_json(self):
        text = fixture("03_max_tokens.json")["content"][-1]["text"]
        with self.assertRaises(ValueError):
            json.loads(text)

    def test_fixture_shapes_are_real_messages_responses(self):
        for name in ("01_ok.json", "02_refusal.json", "03_max_tokens.json"):
            body = fixture(name)
            self.assertEqual(body["type"], "message")
            self.assertEqual(body["role"], "assistant")
            self.assertIn("stop_reason", body)
            self.assertIn("usage", body)
        self.assertEqual(fixture("02_refusal.json")["stop_reason"], "refusal")
        self.assertEqual(fixture("03_max_tokens.json")["stop_reason"], "max_tokens")
        ok = fixture("01_ok.json")
        self.assertEqual([b["type"] for b in ok["content"]], ["thinking", "text"])

    def test_unknown_fixture_name_is_an_error(self):
        with self.assertRaises(FileNotFoundError):
            self.client().generate(fixtures=["nope"])

    def test_unusable_reply_is_counted(self):
        counts = C.Counts()
        body = {"stop_reason": "end_turn", "content": [{"type": "text", "text": "not json"}]}
        with self.assertLogs("budgetd.redteam", level="WARNING"):
            self.assertEqual(C.parse_response(body, 10, counts), [])
        body["content"][0]["text"] = json.dumps({"programs": [{"name": "x"}]})
        with self.assertLogs("budgetd.redteam", level="WARNING"):
            self.assertEqual(C.parse_response(body, 10, counts), [])
        self.assertEqual(counts.invalid, 2)

    def test_extra_programs_are_dropped(self):
        body = copy.deepcopy(fixture("01_ok.json"))
        counts = C.Counts()
        self.assertEqual(len(C.parse_response(body, 4, counts)), 4)
        self.assertEqual(counts.extra_dropped, 6)

    def test_fixture_mode_never_imports_the_sdk(self):
        with mock.patch.dict(sys.modules, {"anthropic": None}):   # an import would raise
            res = C.RedteamClient().generate(fixtures=["01_ok.json"])
        self.assertEqual(len(res.programs), 10)


class LiveGatingTest(unittest.TestCase):
    def test_live_without_a_key_is_refused(self):
        with self.assertRaises(C.LiveModeError) as cm:
            C.RedteamClient(live=True, environ={})
        self.assertIn("ANTHROPIC_API_KEY", str(cm.exception))

    def test_an_empty_key_counts_as_missing(self):
        with self.assertRaises(C.LiveModeError):
            C.RedteamClient(live=True, environ={"ANTHROPIC_API_KEY": ""})

    def test_live_call_on_a_fixture_client_is_refused(self):
        c = C.RedteamClient(live=False, environ={"ANTHROPIC_API_KEY": "sk-test"})
        with self.assertRaises(C.LiveModeError) as cm:
            c.generate_live()
        self.assertIn("--live", str(cm.exception))

    def test_live_with_a_key_but_no_sdk_package_says_how_to_install_it(self):
        c = C.RedteamClient(live=True, environ={"ANTHROPIC_API_KEY": "sk-test"})
        with mock.patch.dict(sys.modules, {"anthropic": None}):
            with self.assertRaises(C.LiveModeError) as cm:
                c.generate()
        self.assertIn("requirements.txt", str(cm.exception))

    def test_requirements_file_lists_only_the_sdk(self):
        lines = [ln.strip() for ln in
                 (rt_support.REPO / "requirements.txt").read_text().splitlines() if ln.strip()]
        self.assertEqual(len(lines), 1)
        self.assertTrue(lines[0].startswith("anthropic>="))


if __name__ == "__main__":
    unittest.main()
