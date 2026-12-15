"""Reuse a full pull_request check only for its exact two-parent merge on main.

All facts come from GitHub's read-only endpoints. Never download PR artifacts.
The unchanged workflow names the markers with the PR checkout SHA (not head_sha).
"""

import datetime as dt
import json
import os
import re
import subprocess
import sys
from collections.abc import Callable, Mapping
from pathlib import Path
from typing import Any

Record = dict[str, Any]
Api = Callable[[str], Any]

WORKFLOW = ".github/workflows/ci.yml"
JOBS = {"windows": "Windows C++ build and test", "ubuntu": "Ubuntu C++ build and test"}
STEPS = (
    "Checkout repository",
    "Build C++ targets",
    "Run C++ tests",
    "Run isolated timing checks",
    "Publish full CI proof",
)
PROTECTED = (
    ".git",
    "ci/",
    "cmake/",
    "cmakelists.txt",
    "cmakepresets.json",
    "cmakeuserpresets.json",
    "vcpkg",
)
SHA = r"[0-9a-f]{40}"
DIGEST = r"[0-9a-f]{64}"


def check(condition: object, reason: str) -> None:
    if not condition:
        raise ValueError(reason)


def github(repo: str, path: str) -> Any:
    result = subprocess.run(
        ["gh", "api", "--hostname", "github.com", f"repos/{repo}/{path}"],
        capture_output=True,
        timeout=15,
        check=True,
    )
    return json.loads(result.stdout)


def records(response: Record, key: str) -> list[Record]:
    rows: list[Record] = response[key]
    check(len(rows) == response["total_count"], "incomplete API response")
    return rows


def success(entry: Record) -> bool:
    return bool(entry["status"] == "completed" and entry["conclusion"] == "success")


def timestamp(value: str) -> dt.datetime:
    return dt.datetime.fromisoformat(value.replace("Z", "+00:00"))


def source_registration(entry: Record) -> bool:
    """Only plain source list additions are safe exceptions to the CMake guard."""
    if entry["filename"] not in ("CMakeLists.txt", "cmake/RaidlineTests.cmake"):
        return False
    lines = [s for s in entry.get("patch", "").splitlines() if s.startswith("+")]
    return (
        entry["status"] == "modified"
        and "previous_filename" not in entry
        and 0 < len(lines) == entry["changes"] == entry["additions"]
        and entry["deletions"] == 0
        and all(re.fullmatch(r"\+[ \t]+(?:src|tests)/[\w/]+\.cpp", s) for s in lines)
    )


def verify_job(job: Record, run: Record) -> None:
    check(
        success(job)
        and job["run_id"] == run["id"]
        and job["run_attempt"] == run["run_attempt"]
        and job["head_sha"] == run["head_sha"],
        "wrong or unsuccessful job",
    )
    required = [s for s in job["steps"] if s["name"] in STEPS]
    check(
        tuple(s["name"] for s in required) == STEPS and all(map(success, required)),
        "missing or incomplete full build, tests, timing checks or proof",
    )


def verify_pr(api: Api, pr: Record, tree: str) -> dict[str, str]:
    """Verify a PR run against a tree, returning the two environment digests."""
    base, head = pr["base"], pr["head"]
    repo_id = base["repo"]["id"]
    check(
        base["ref"] == "main" and head["repo"]["id"] == repo_id, "fork or wrong target"
    )
    check(
        re.fullmatch(SHA, head["sha"]) and re.fullmatch(SHA, tree),
        "invalid commit or tree",
    )
    workflow = api("actions/workflows/ci.yml")
    check(
        workflow["path"] == WORKFLOW and workflow["state"] == "active",
        "workflow mismatch",
    )
    runs = api(
        f"actions/workflows/ci.yml/runs?head_sha={head['sha']}&event=pull_request&per_page=100"
    )
    # Do not select an older success over a newer failure, pending or ambiguous run.
    (run,) = records(runs, "workflow_runs")
    check(
        success(run)
        and run["event"] == "pull_request"
        and run["path"] == WORKFLOW
        and run["workflow_id"] == workflow["id"]
        and run["head_sha"] == head["sha"]
        and run["head_branch"] == head["ref"]
        and run["repository"]["id"] == run["head_repository"]["id"] == repo_id,
        "not a successful same-repository PR run",
    )
    # GitHub can return an empty pull_requests array for a merged PR.
    if run["pull_requests"]:
        (linked,) = run["pull_requests"]
        check(
            linked["number"] == pr["number"]
            and linked["base"]["sha"] == base["sha"]
            and linked["head"]["sha"] == head["sha"],
            "different PR",
        )
    if pr["merged_at"]:
        check(
            timestamp(run["updated_at"]) <= timestamp(pr["merged_at"]),
            "run finished after merge",
        )

    root = f"actions/runs/{run['id']}"
    attempt = run["run_attempt"]
    jobs = records(api(f"{root}/attempts/{attempt}/jobs?per_page=100"), "jobs")
    for name in JOBS.values():
        (job,) = (j for j in jobs if j["name"] == name)
        verify_job(job, run)

    artifacts = records(api(f"{root}/artifacts?per_page=100"), "artifacts")
    prefix = f"raidline-full-v1-{pr['number']}-{attempt}-"
    digests, commits = {}, set()
    for artifact in artifacts:
        if not artifact["name"].startswith(prefix):
            continue
        proof = re.fullmatch(
            prefix + rf"(windows|ubuntu)-({SHA})-({DIGEST})", artifact["name"]
        )
        if proof is None:
            raise ValueError("malformed proof")
        platform, sha, digest = proof.groups()
        owner = artifact["workflow_run"]
        check(
            owner["id"] == run["id"]
            and owner["head_sha"] == head["sha"]
            and owner["repository_id"] == owner["head_repository_id"] == repo_id,
            "artifact from another run",
        )
        check(
            timestamp(run["run_started_at"])
            <= timestamp(artifact["created_at"])
            <= timestamp(run["updated_at"])
            and artifact["expired"] is False
            and timestamp(artifact["expires_at"]) > dt.datetime.now(dt.timezone.utc)
            and artifact["size_in_bytes"] > 0
            and platform not in digests,
            "stale, expired, empty or duplicate proof",
        )
        digests[platform] = digest
        commits.add(sha)
    check(
        digests.keys() == JOBS.keys() and len(commits) == 1,
        "missing or inconsistent proof",
    )
    (synthetic,) = commits
    tested = api(f"git/commits/{synthetic}")
    check(
        tested["sha"] == synthetic
        and tested["tree"]["sha"] == tree
        and [p["sha"] for p in tested["parents"]] == [base["sha"], head["sha"]],
        "tested tree or parents differ",
    )
    print(
        f"Verified PR #{pr['number']} run {run['id']} attempt {attempt}, "
        f"checkout {synthetic}, tree {tree}"
    )
    return digests


def verify_push(
    api: Api, env: Mapping[str, str], event: Record, platform: str, digest: str
) -> None:
    repo, sha = env["GITHUB_REPOSITORY"], env["GITHUB_SHA"]
    check(
        env["GITHUB_EVENT_NAME"] == "push"
        and env["GITHUB_REF"] == event["ref"] == "refs/heads/main"
        and env["GITHUB_WORKFLOW_REF"] == f"{repo}/{WORKFLOW}@refs/heads/main"
        and env["GITHUB_WORKFLOW_SHA"] == event["after"] == sha
        and re.fullmatch(SHA, sha)
        and event["forced"] is False
        and event["repository"]["full_name"] == repo
        and platform in JOBS
        and re.fullmatch(DIGEST, digest),
        "not an eligible main push",
    )
    merge = api(f"commits/{sha}?per_page=100")
    check(
        merge["sha"] == sha and 0 < len(merge["files"]) < 100,
        "missing or possibly truncated diff",
    )
    for entry in merge["files"]:
        if source_registration(entry):
            continue
        for path in (entry["filename"], entry.get("previous_filename", "")):
            check(
                not path.lower().startswith(PROTECTED),
                "CI or build configuration changed",
            )
    (pr,) = api(f"commits/{sha}/pulls")
    check(
        pr["state"] == "closed"
        and pr["merged_at"]
        and pr["merge_commit_sha"] == sha
        and pr["base"]["repo"]["id"] == event["repository"]["id"]
        and pr["base"]["sha"] == event["before"]
        and [p["sha"] for p in merge["parents"]]
        == [event["before"], pr["head"]["sha"]],
        "not the exact PR merge on the preceding main",
    )
    digests = verify_pr(api, pr, merge["commit"]["tree"]["sha"])
    check(digests[platform] == digest, "runner environment changed")


def main() -> None:
    reuse = "false"
    try:
        event = json.loads(Path(os.environ["GITHUB_EVENT_PATH"]).read_bytes())
        repo = os.environ["GITHUB_REPOSITORY"]
        verify_push(lambda path: github(repo, path), os.environ, event, *sys.argv[1:])
        reuse = "true"
    except Exception as error:
        # Missing fields and API or tool failures all fail closed.
        reason = str(error) if type(error) is ValueError else type(error).__name__
        print(f"Running full C++ CI: {reason}")
    with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as output:
        print(f"reuse={reuse}", file=output)


if __name__ == "__main__":
    main()
