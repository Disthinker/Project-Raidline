"""Offline GitHub API fixtures for the main merge evidence gate."""

import io
import json
import os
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
        self.commit = f"{MERGE} {TREE} {BASE} {HEAD}".encode()
        self.diff = b":100644 100644 a b M\0src/game.cpp\0"
        git = mock.patch.object(gate, "git", side_effect=self.git)
        git.start()
        self.addCleanup(git.stop)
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

    def git(self, *args: str) -> bytes:
        if args[0] == "log":
            return self.commit
        self.assertEqual(args[0], "diff")
        self.assertEqual(args[-3:], (BASE, MERGE, "--"))
        self.assertIn("--no-renames", args)
        return self.diff

    def verify(self) -> None:
        self.assertEqual(
            gate.verify_push(self.responses.__getitem__, self.env, self.event), DIGEST
        )

    def test_complete_diff_including_last_path_and_renames(self) -> None:
        self.diff = b"".join(
            f":000000 100644 a b A\0assets/{i}.png\0".encode() for i in range(381)
        )
        self.verify()
        for path in (
            "ci/tool.py",
            ".github/workflows/ci.yml",
            "vcpkg.json",
            "cmake/Options.cmake",
        ):
            with (
                self.subTest(path=path),
                mock.patch.object(
                    self, "diff", self.diff + f":100644 000000 a b D\0{path}\0".encode()
                ),
                self.assertRaisesRegex(ValueError, "configuration"),
            ):
                self.verify()
        for invalid in (
            b"",
            self.diff[:-1],
            self.diff + b"metadata\0",
            b":100644 100644 a b R100\0src/old.cpp\0",
        ):
            with (
                mock.patch.object(self, "diff", invalid),
                self.assertRaises(ValueError),
            ):
                self.verify()

    def test_checkout_and_both_parents_must_match(self) -> None:
        for row in (
            f"{HEAD} {TREE} {BASE} {HEAD}",
            f"{MERGE} {TREE} {BASE}",
            f"{MERGE} {TREE} {HEAD} {BASE}",
        ):
            self.commit = row.encode()
            with self.assertRaisesRegex(ValueError, "checkout"):
                self.verify()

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
        root = "CMakeLists.txt"
        before = (
            b"add_library(raidline_domain STATIC\n    src/dep.h\n    src/a.cpp\n)\n"
            b"include(cmake/RaidlineTests.cmake)\n"
        )
        item = b"    src/supply.cpp\n"
        reg = (
            b"target_sources(BaseUiTests PRIVATE "
            b"tests/test_art.cpp tests/test_weather.cpp)\n"
        )
        after = before.replace(b"    src/a", item + b"    src/a") + reg
        self.assertTrue(gate.source_registration(root, before, after))
        tests = (
            b"raidline_add_tests(BaseUiTests raidline::sdl_client SOURCES\n"
            b"    tests/ui.cpp)\n"
        )
        self.assertTrue(
            gate.source_registration(
                "cmake/RaidlineTests.cmake",
                tests,
                tests.replace(b"    tests/ui", b"    tests/art.cpp\n    tests/ui"),
            )
        )
        for unsafe in (
            before,
            before + item,
            after.replace(b"src/supply.cpp", b"src/supply.h"),
            item + before,
            reg + before,
            before + b"return()\n",
            before + reg.replace(b"PRIVATE", b"PUBLIC"),
            before + reg.replace(b"tests/test_art", b"tests/../src/art"),
            before + reg.replace(b"BaseUiTests", b"raidline_domain"),
            after.replace(b"    src/a.cpp\n", b""),
            after + b"set(CMAKE_BUILD_TYPE Release)\n",
        ):
            with self.subTest(unsafe=unsafe):
                self.assertFalse(gate.source_registration(root, before, unsafe))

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

    def test_only_append_literal_test_to_existing_private_registration(self) -> None:
        first = b"include(cmake/RaidlineTests.cmake)\n"
        old = first + b"target_sources(BaseServiceTests PRIVATE tests/a.cpp)\n"
        new = old.replace(b"a.cpp", b"a.cpp tests/test_player_survival.cpp")
        for changed in (
            new.replace(b"PRIVATE", b"PUBLIC"),
            new.replace(b"BaseService", b"Other"),
            new.replace(b"tests/a.cpp ", b""),
            new.replace(b"test_player_survival", b"a"),
            new.replace(b"tests/a.cpp", b"tests/../a.cpp"),
        ):
            self.assertFalse(gate.source_registration("CMakeLists.txt", old, changed))
        self.assertTrue(gate.source_registration("CMakeLists.txt", old, new))

    def test_retained_windows_full_job_after_linux_download_failure(self) -> None:
        root = f"actions/runs/{RUN}/attempts/"
        self.run_data.update(run_attempt=2, run_started_at="2026-12-15T04:20:00Z")
        for i, job in enumerate(self.jobs):
            job.update(
                run_attempt=2,
                runner_id=i + 11,
                started_at=f"2026-12-15T04:{i + 1}0:01Z",
                completed_at=f"2026-12-15T04:{i + 1}9:01Z",
            )
        earlier = dict(self.jobs[0], run_attempt=1)
        self.responses[root + "2/jobs?per_page=100"] = dict(
            jobs=self.jobs, total_count=2
        )
        self.responses[root + "1/jobs?per_page=100"] = dict(
            jobs=[earlier], total_count=1
        )
        self.artifacts[0]["created_at"] = "2026-12-15T04:14:00Z"
        self.artifacts[1]["name"] = self.artifacts[1]["name"].replace(
            "-244-1-", "-244-2-"
        )
        self.verify()
        for field, value in (
            ("conclusion", "failure"),
            ("runner_id", 999),
            ("steps", []),
            ("completed_at", "2026-12-15T04:18:59Z"),
            ("head_sha", TREE),
        ):
            with (
                mock.patch.dict(earlier, {field: value}),
                self.assertRaises(ValueError),
            ):
                self.verify()
        with (
            mock.patch.dict(self.artifacts[0], created_at="2026-12-15T04:24:00Z"),
            self.assertRaises(ValueError),
        ):
            self.verify()

    def test_invalid_evidence(self) -> None:
        mutations: list[tuple[Record, str, list[Any]]] = [
            (self.env, "GITHUB_EVENT_NAME", ["pull_request", "workflow_dispatch"]),
            (self.env, "GITHUB_REF", ["refs/heads/topic"]),
            (self.event, "forced", [True]),
            (self.event, "before", [HEAD]),
            (self.pr, "merged_at", [None, "2026-12-14T00:00:00Z"]),
            (self.pr["head"], "repo", [{"id": 777}, None]),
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
                output.getvalue(),
                "" if error else "".join(f"{k}={v}\n" for k, v in DIGEST.items()),
            )


if __name__ == "__main__":
    unittest.main()
