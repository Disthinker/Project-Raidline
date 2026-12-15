"""Offline GitHub API fixtures for the main merge evidence gate."""

import io
import json
import os
import sys
import unittest
from pathlib import Path
from typing import TYPE_CHECKING, Any
from unittest import mock

if TYPE_CHECKING or not __package__:
    import verify_merge as gate
else:
    from ci import verify_merge as gate

Record = dict[str, Any]

REPO = "Disthinker/Project-Raidline"
BASE, HEAD, MERGE, TESTED, TREE = (c * 40 for c in "abcde")
DIGEST = {"windows": "5" * 64, "ubuntu": "6" * 64}
RUN = 49457360269


class MergeProofTest(unittest.TestCase):
    def setUp(self) -> None:
        log = mock.patch("sys.stdout", io.StringIO())
        log.start()
        self.addCleanup(log.stop)
        repo = {"id": 42, "full_name": REPO}
        self.env = {
            "GITHUB_EVENT_NAME": "push",
            "GITHUB_SHA": MERGE,
            "GITHUB_REF": "refs/heads/main",
            "GITHUB_REPOSITORY": REPO,
            "GITHUB_WORKFLOW_SHA": MERGE,
            "GITHUB_WORKFLOW_REF": f"{REPO}/.github/workflows/ci.yml@refs/heads/main",
        }
        self.event: Record = {
            "repository": repo,
            "ref": "refs/heads/main",
            "forced": False,
            "before": BASE,
            "after": MERGE,
        }
        self.pr: Record = {
            "number": 244,
            "state": "closed",
            "merged_at": "2026-12-15T04:30:21Z",
            "merge_commit_sha": MERGE,
            "base": {"sha": BASE, "ref": "main", "repo": repo},
            "head": {"sha": HEAD, "ref": "codex/topic", "repo": repo},
        }
        self.merge: Record = {
            "sha": MERGE,
            "parents": [{"sha": BASE}, {"sha": HEAD}],
            "commit": {"tree": {"sha": TREE}},
            "files": [{"filename": "src/game.cpp"}],
        }
        self.tested: Record = {
            "sha": TESTED,
            "parents": [{"sha": BASE}, {"sha": HEAD}],
            "tree": {"sha": TREE},
        }
        ok = {"status": "completed", "conclusion": "success"}
        # PR #244 had the branch head SHA and no linked PR after merge.
        self.run_data: Record = dict(
            ok,
            id=RUN,
            run_attempt=1,
            head_sha=HEAD,
            event="pull_request",
            workflow_id=23,
            path=".github/workflows/ci.yml",
            head_branch="codex/topic",
            repository=repo,
            head_repository=repo,
            pull_requests=[],
            run_started_at="2026-12-15T03:44:04Z",
            updated_at="2026-12-15T04:29:32Z",
        )
        self.jobs: list[Record] = []
        self.artifacts: list[Record] = []
        for platform in DIGEST:
            steps = [
                dict(ok, name=name)
                for name in (
                    "Checkout repository",
                    "Configure CMake",
                    "Build C++ targets",
                    "Run C++ tests",
                    "Run isolated timing checks",
                    "Publish full CI proof",
                )
            ]
            self.jobs.append(
                dict(
                    ok,
                    name=platform.capitalize() + " C++ build and test",
                    run_id=RUN,
                    run_attempt=1,
                    head_sha=HEAD,
                    steps=steps,
                )
            )
            self.artifacts.append(
                {
                    "name": (
                        f"raidline-full-v1-244-1-{platform}-{TESTED}-{DIGEST[platform]}"
                    ),
                    "workflow_run": {
                        "id": RUN,
                        "head_sha": HEAD,
                        "repository_id": 42,
                        "head_repository_id": 42,
                    },
                    "expired": False,
                    "created_at": "2026-12-15T04:25:00Z",
                    "expires_at": "2099-01-01T00:00:00Z",
                    "size_in_bytes": 19,
                }
            )
        self.responses: Record = {
            f"commits/{MERGE}?per_page=100": self.merge,
            f"commits/{MERGE}/pulls": [self.pr],
            "actions/workflows/ci.yml": {
                "path": ".github/workflows/ci.yml",
                "id": 23,
                "state": "active",
            },
            (
                f"actions/workflows/ci.yml/runs?head_sha={HEAD}"
                "&event=pull_request&per_page=100"
            ): {
                "total_count": 1,
                "workflow_runs": [self.run_data],
            },
            f"actions/runs/{RUN}/attempts/1/jobs?per_page=100": {
                "jobs": self.jobs,
                "total_count": 2,
            },
            f"actions/runs/{RUN}/artifacts?per_page=100": {
                "artifacts": self.artifacts,
                "total_count": 2,
            },
            f"git/commits/{TESTED}": self.tested,
        }

    def verify(
        self, platform: str = "windows", digest: str = DIGEST["windows"]
    ) -> None:
        gate.verify_push(
            self.responses.__getitem__, self.env, self.event, platform, digest
        )

    def test_matching_trees_and_both_platforms(self) -> None:
        for platform, digest in DIGEST.items():
            self.verify(platform, digest)
            with self.assertRaisesRegex(ValueError, "environment"):
                self.verify(platform, "7" * 64)

    def test_open_pr_metadata_probe_has_no_main_authority(self) -> None:
        self.pr.update(state="open", merged_at=None, merge_commit_sha=TESTED)
        self.run_data["pull_requests"] = [
            {"number": 244, "base": {"sha": BASE}, "head": {"sha": HEAD}}
        ]
        self.assertEqual(
            gate.verify_pr(self.responses.__getitem__, self.pr, TREE), DIGEST
        )
        with self.assertRaisesRegex(ValueError, "exact PR merge"):
            self.verify()

    def test_cmake_only_permits_provable_additions_to_source_lists(self) -> None:
        entry = {
            "filename": "CMakeLists.txt",
            "changes": 1,
            "additions": 1,
            "deletions": 0,
            "status": "modified",
            "patch": "@@ -3,2 +3,3 @@\n+    src/app.cpp",
        }
        self.merge["files"].append(entry)
        self.verify()
        for change in (
            {"patch": "+    return()"},
            {"changes": 2},
            {"deletions": 1},
            {"previous_filename": "ci/action.yml"},
            {"patch": ""},
        ):
            with (
                mock.patch.dict(entry, change),
                self.assertRaisesRegex(ValueError, "configuration"),
            ):
                self.verify()

    def test_timing_checks_must_run_on_both_platforms_in_the_same_attempt(self) -> None:
        for job in self.jobs:
            steps = job["steps"]
            for conclusion in ("skipped", "failure", "cancelled"):
                with (
                    self.subTest(job=job["name"], result=conclusion),
                    mock.patch.dict(steps[4], {"conclusion": conclusion}),
                ):
                    with self.assertRaisesRegex(ValueError, "incomplete"):
                        self.verify()
            with mock.patch.dict(job, {"steps": steps[:4] + steps[5:]}):
                with self.assertRaisesRegex(ValueError, "incomplete"):
                    self.verify()

    def test_invalid_evidence(self) -> None:
        mutations: list[tuple[Record, str, list[Any]]] = [
            (self.env, "GITHUB_EVENT_NAME", ["pull_request", "workflow_dispatch"]),
            (self.env, "GITHUB_REF", ["refs/heads/topic"]),
            (self.event, "forced", [True]),
            (self.event, "before", [HEAD]),
            (self.pr, "merged_at", [None, "2026-12-14T00:00:00Z"]),
            (self.pr["head"], "repo", [{"id": 777}, None]),
            (self.merge, "parents", [[{"sha": BASE}], [{"sha": HEAD}, {"sha": BASE}]]),
            (
                self.merge,
                "files",
                [
                    [{"filename": "src/code.cpp"}] * 100,
                    [{"filename": "archive", "previous_filename": "ci/run.py"}],
                    [{"filename": ".github/workflows/ci.yml"}],
                ],
            ),
            (self.tested["tree"], "sha", [HEAD]),
            (self.tested, "parents", [[{"sha": BASE}, {"sha": TREE}]]),
            (self.run_data, "workflow_id", [99]),
            (self.run_data, "head_repository", [{"id": 777}]),
            (self.run_data, "event", ["push"]),
            (self.run_data, "conclusion", ["failure", None]),
            (self.run_data, "pull_requests", [[{"number": 1}]]),
            (self.jobs[1], "conclusion", ["cancelled", "skipped"]),
            (self.jobs[0], "run_attempt", [2]),
            (self.jobs[1], "name", [self.jobs[0]["name"]]),
            (self.jobs[0], "steps", [self.jobs[0]["steps"][:-1]]),
            (self.jobs[1]["steps"][2], "conclusion", ["failure"]),
            (self.jobs[0]["steps"][3], "conclusion", ["skipped"]),
            (self.artifacts[0]["workflow_run"], "id", [RUN + 1]),
            (self.artifacts[1], "expired", [True]),
            (
                self.artifacts[1],
                "created_at",
                ["2026-12-14T00:00:00Z", "2026-12-16T00:00:00Z"],
            ),
            (self.artifacts[1], "expires_at", ["2020-01-01T00:00:00Z"]),
            (
                self.artifacts[0],
                "name",
                [
                    self.artifacts[1]["name"],
                    self.artifacts[0]["name"].replace(TESTED, HEAD),
                    self.artifacts[0]["name"].replace("-244-1-", "-244-2-"),
                ],
            ),
        ]
        for item, field, changes in mutations:
            for value in changes:
                with (
                    self.subTest(field=field, value=value),
                    mock.patch.dict(item, {field: value}),
                ):
                    with self.assertRaises((ValueError, KeyError, TypeError)):
                        self.verify()

    def test_missing_or_ambiguous_runs_jobs_and_artifacts(self) -> None:
        for record in self.responses.values():
            if not isinstance(record, dict) or "total_count" not in record:
                continue
            key = next(k for k in record if k != "total_count")
            rows: list[Record]
            for rows in ([], record[key] * 2):
                with (
                    self.subTest(key=key),
                    mock.patch.dict(record, {key: rows, "total_count": len(rows)}),
                ):
                    with self.assertRaises(ValueError):
                        self.verify()

    def test_output_defaults_to_full_on_api_error_or_missing_evidence(self) -> None:
        for error in (
            None,
            TimeoutError(),
            KeyError("missing"),
            OSError("gh unavailable"),
        ):
            output = io.StringIO()
            api = error or (lambda repo, path: self.responses[path])
            with (
                mock.patch.dict(
                    os.environ,
                    dict(self.env, GITHUB_EVENT_PATH="event", GITHUB_OUTPUT="output"),
                ),
                mock.patch.object(
                    sys, "argv", ["verify_merge.py", "windows", DIGEST["windows"]]
                ),
                mock.patch.object(
                    Path,
                    "read_bytes",
                    return_value=json.dumps(self.event).encode(),
                ),
                mock.patch.object(gate, "github", side_effect=api),
                mock.patch(
                    "builtins.open",
                    return_value=mock.MagicMock(__enter__=lambda _: output),
                ),
            ):
                gate.main()
            self.assertEqual(
                output.getvalue(), "reuse=false\n" if error else "reuse=true\n"
            )


if __name__ == "__main__":
    unittest.main()
