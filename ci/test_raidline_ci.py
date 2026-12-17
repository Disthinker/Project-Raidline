"""Offline checks for CTest accounting, fresh reports and bounded reruns."""

import json
import os
import subprocess
import tempfile
import unittest
from pathlib import Path
from typing import TYPE_CHECKING
from unittest import mock

if TYPE_CHECKING or not __package__:
    import raidline_ci as ci
    import verify_merge
else:
    from . import raidline_ci as ci
    from . import verify_merge

TRACE = "file.cpp:143: Failure\nExpected: (samples[142]) <= (3.0), actual: 3.275 vs 3"
NAME = "ExampleTest.Deadline"
GOOD = '<testcase name="test" status="run"/>'
FAILED = (
    f'<testcase name="{NAME}" status="fail"><failure/><system-out>'
    + TRACE.replace("<", "&lt;")
    + "</system-out></testcase>"
)


def suite(body: str, failures: int = 0) -> str:
    return f'<testsuite tests="1" failures="{failures}">{body}</testsuite>'


class CheckTests(unittest.TestCase):
    def setUp(self) -> None:
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name).resolve()
        for key in ("LOG", "REPLAY", "BUILD"):
            self.enterContext(mock.patch.object(ci, key, root / key))
        ci.LOG.mkdir()
        ci.BUILD.mkdir()
        self.enterContext(
            mock.patch.dict(
                os.environ,
                {
                    "GITHUB_RUN_ID": "100",
                    "GITHUB_RUN_ATTEMPT": "1",
                    "GITHUB_REPOSITORY": "local/example",
                    "GITHUB_SHA": "1" * 40,
                    "GITHUB_WORKFLOW_SHA": "2" * 40,
                    "RUNNER_OS": "Windows",
                    "CI_ENV_DIGEST": "3" * 64,
                    "GITHUB_OUTPUT": str(root / "output"),
                },
            )
        )
        (ci.LOG / "functional.xml").write_text(suite(GOOD))
        (ci.LOG / "timing.xml").write_text(suite(FAILED, 1))

    def test_accounting(self) -> None:
        self.assertFalse(ci.report(ci.LOG / "functional.xml", ["test"]))
        self.assertEqual(ci.report(ci.LOG / "timing.xml", [NAME]), [NAME])
        path = ci.LOG / "incomplete.xml"
        for row in [
            GOOD + GOOD,
            "",
            GOOD.replace("run", "notrun"),
            GOOD.replace('test"', 'other"'),
            '<testcase name="test" status="run"><skipped/></testcase>',
        ]:
            path.write_text(suite(row))
            with self.assertRaises(ValueError):
                ci.report(path, ["test"])

    def test_isolation(self) -> None:
        prop = [
            {"name": "RUN_SERIAL", "value": True},
            {"name": "LABELS", "value": ["raidline_timing"]},
        ]
        case = {"name": NAME, "properties": prop, "command": ["Test"]}
        regular = {"name": "control", "properties": [], "command": ["Test"]}
        with mock.patch.object(
            subprocess,
            "check_output",
            side_effect=lambda *_: json.dumps({"tests": [regular, case]}),
        ):
            self.assertEqual(ci.inventory(), ({"control": ["Test"]}, {NAME: ["Test"]}))
            prop.pop()
            with self.assertRaises(ValueError):
                ci.inventory()

    def test_assertion_selection(self) -> None:
        self.assertTrue(ci.time_failure(TRACE))
        self.assertTrue(ci.time_failure(TRACE.replace(": Failure\n", ": error: ")))
        self.assertFalse(
            ci.time_failure(TRACE + "\nfile:44: Failure\nExpected equality")
        )
        self.assertFalse(
            ci.time_failure(TRACE + "\n" + TRACE.replace("samples[142]", "n"))
        )
        self.assertFalse(ci.time_failure("process aborted"))

    def test_replay_provenance_and_integrity(self) -> None:
        name = "PerfTests" + (".exe" if os.name == "nt" else "")
        exe = ci.BUILD / name
        exe.write_bytes(b"fixture")
        ci.make_replay(
            [NAME],
            {
                NAME: [
                    str(exe),
                    "--gtest_filter=" + NAME,
                    "--gtest_also_run_disabled_tests",
                ]
            },
        )
        steps = [
            {"name": name, "status": "completed", "conclusion": "success"}
            for name in (
                "Checkout repository",
                "Build C++ targets",
                "Run C++ tests",
                "Upload timing retry",
            )
        ]
        steps.append({"name": "Run isolated timing checks", "conclusion": "failure"})
        job = {
            "name": verify_merge.JOBS["windows"],
            "run_id": 100,
            "run_attempt": 1,
            "conclusion": "failure",
            "steps": steps,
        }
        with mock.patch.object(
            verify_merge, "github", return_value={"total_count": 1, "jobs": [job]}
        ):
            with self.assertRaises(ValueError):
                ci.validate_replay()
            os.environ["GITHUB_RUN_ATTEMPT"] = "2"
            self.assertEqual(ci.validate_replay(), {NAME: name})
            for key in (
                "GITHUB_SHA",
                "CI_ENV_DIGEST",
                "GITHUB_RUN_ID",
                "GITHUB_WORKFLOW_SHA",
            ):
                with (
                    mock.patch.dict(os.environ, {key: "bad"}),
                    self.assertRaises(ValueError),
                ):
                    ci.validate_replay()
            steps[2]["conclusion"] = "skipped"
            with self.assertRaises(ValueError):
                ci.validate_replay()
            steps[2]["conclusion"] = "success"
            (ci.REPLAY / name).write_bytes(b"wrong")
            with self.assertRaises(ValueError):
                ci.validate_replay()

    def test_path_and_argument_rejection(self) -> None:
        with self.assertRaises(ValueError):
            ci.check_case("A.*", "PerfTests")
        with self.assertRaises(ValueError):
            ci.check_case(NAME, "../PerfTests")


if __name__ == "__main__":
    unittest.main()
