"""Reuse a full pull_request check only for its exact two-parent merge on main.

Check the complete local merge diff and read-only GitHub metadata, never PR binaries.
The unchanged workflow names the markers with the PR checkout SHA (not head_sha).
"""

import datetime as dt
import difflib
import json
import os
import re
import subprocess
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


def git(*args: str) -> bytes:
    return subprocess.check_output(["git", "--no-replace-objects", *args], timeout=30)


def source_registration(path: str, before: bytes, after: bytes) -> bool:
    """Accept only literal insertions into existing project source lists."""
    old = before.decode().splitlines(keepends=True)
    new = after.decode().splitlines(keepends=True)
    root = path == "CMakeLists.txt"
    if not root and path != "cmake/RaidlineTests.cmake":
        return False
    opening = (
        r"add_library\(raidline_(domain|simulation|services|sdl_client) STATIC"
        if root
        else r"raidline_add_tests\(\w+ raidline::\w+ (?:TIMED )?SOURCES"
    )
    stem = r"[ \t]+" + ("src" if root else "tests") + r"/(?:\w+/)*\w+\."
    item = stem + "cpp"
    existing = stem + "(?:cpp|h)" if root else item
    target = r"target_sources\(\w+Tests? PRIVATE(?: tests/(?:\w+/)*\w+\.cpp)+\)"
    lines = [line.rstrip("\r\n") for line in old]
    for tag, i, old_end, start, end in difflib.SequenceMatcher(
        None, old, new, autojunk=False
    ).get_opcodes():
        if tag == "equal":
            continue
        if root and tag == "replace" and old_end == i + 1 and end == start + 1:
            # An existing target_sources line can grow without changing its
            # target, visibility, old sources, order or surrounding commands.
            prior, extended = lines[i], new[start].rstrip("\r\n")
            if not (re.fullmatch(target, prior) and re.fullmatch(target, extended)):
                return False
            if not extended.startswith(prior[:-1] + " "):
                return False
            files = extended[:-1].split()[2:]
            if len(files) != len(set(files)):
                return False
            j = i
            while j and re.fullmatch(target, lines[j - 1]):
                j -= 1
            if not j or lines[j - 1] != "include(cmake/RaidlineTests.cmake)":
                return False
            continue
        elif tag != "insert":
            return False
        j = i
        while j and re.fullmatch(existing, lines[j - 1]):
            j -= 1
        added = [s.rstrip("\r\n") for s in new[start:end]]
        if (
            j
            and re.fullmatch(opening, lines[j - 1])
            and all(re.fullmatch(item, s) for s in added)
        ):
            continue
        # Only literal tests immediately following the existing test include.
        j = i
        while j and re.fullmatch(target, lines[j - 1]):
            j -= 1
        if not (
            root
            and j
            and lines[j - 1] == "include(cmake/RaidlineTests.cmake)"
            and all(re.fullmatch(target, s) for s in added)
        ):
            return False
    return old != new


def checked_tree(sha: str, before: str, head: str) -> str:
    """Check the exact checkout, both parents and every path, including deletions."""
    commit, tree, *parents = (
        git("log", "-1", "--format=%H %T %P", "HEAD").decode().split()
    )
    check(commit == sha and parents == [before, head], "unexpected checkout or parents")
    diff = git(
        "diff",
        "--raw",
        "--no-abbrev",
        "--no-renames",
        "--no-ext-diff",
        "--ignore-submodules=none",
        "-z",
        before,
        sha,
        "--",
    )
    fields = diff.split(b"\0")
    check(
        fields.pop() == b"" and fields and len(fields) % 2 == 0,
        "missing or incomplete diff",
    )
    for meta, name in zip(fields[::2], fields[1::2], strict=True):
        path = name.decode()
        check(path, "missing path")
        mode, new_mode, old_id, new_id, status = meta.decode().split()
        check(mode.startswith(":") and status in {"A", "M", "D", "T"}, "bad diff")
        if not path.lower().startswith(PROTECTED):
            continue
        # Rename detection is off so both sides of moves are checked individually.
        check(
            path in ("CMakeLists.txt", "cmake/RaidlineTests.cmake")
            and (mode, new_mode, status) == (":100644", "100644", "M")
            and source_registration(
                path, git("cat-file", "blob", old_id), git("cat-file", "blob", new_id)
            ),
            "CI or build configuration changed",
        )
    print(f"Checked {len(fields) // 2} paths against {before}")
    return tree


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
    proof_intervals = {}
    historical: dict[int, list[Record]] = {}
    for platform, name in JOBS.items():
        (job,) = (j for j in jobs if j["name"] == name)
        verify_job(job, run)
        number = attempt
        earliest, latest = (
            timestamp(run["run_started_at"]),
            timestamp(run["updated_at"]),
        )
        if attempt > 1:
            # GitHub copies successful jobs into reruns with new job IDs but
            # unchanged runner and timestamps. Identify the ORIGINAL execution.
            start, finish = timestamp(job["started_at"]), timestamp(job["completed_at"])
            check(start <= finish <= latest, "invalid job times")
            if start < earliest:
                check(finish <= earliest and attempt <= 6, "ambiguous retry history")
                for n in range(attempt - 1, 0, -1):
                    if n not in historical:
                        historical[n] = records(
                            api(f"{root}/attempts/{n}/jobs?per_page=100"), "jobs"
                        )
                    (original,) = (j for j in historical[n] if j["name"] == name)
                    if original["started_at"] != job["started_at"]:
                        break
                    verify_job(original, {**run, "run_attempt": n})
                    check(
                        original["completed_at"] == job["completed_at"]
                        and original["steps"] == job["steps"]
                        and original["runner_id"] == job["runner_id"],
                        "changed retained job",
                    )
                    number = n
                check(number < attempt, "unproven retained job")
            earliest, latest = start, finish
        proof_intervals[platform] = (number, earliest, latest)

    artifacts = records(api(f"{root}/artifacts?per_page=100"), "artifacts")
    prefix = f"raidline-full-v1-{pr['number']}-"
    digests, commits = {}, set()
    for artifact in artifacts:
        if not artifact["name"].startswith(prefix):
            continue
        proof = re.fullmatch(
            prefix + rf"([1-9][0-9]*)-(windows|ubuntu)-({SHA})-({DIGEST})",
            artifact["name"],
        )
        if proof is None:
            raise ValueError("malformed proof")
        ordinal, platform, sha, digest = proof.groups()
        expected, earliest, latest = proof_intervals[platform]
        if int(ordinal) != expected:
            check(int(ordinal) < expected, "unexpected proof from another attempt")
            continue
        owner = artifact["workflow_run"]
        check(
            owner["id"] == run["id"]
            and owner["head_sha"] == head["sha"]
            and owner["repository_id"] == owner["head_repository_id"] == repo_id,
            "artifact from another run",
        )
        check(
            earliest <= timestamp(artifact["created_at"]) <= latest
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


def verify_push(api: Api, env: Mapping[str, str], event: Record) -> dict[str, str]:
    repo, sha = env["GITHUB_REPOSITORY"], env["GITHUB_SHA"]
    check(
        env["GITHUB_EVENT_NAME"] == "push"
        and env["GITHUB_REF"] == event["ref"] == "refs/heads/main"
        and env["GITHUB_WORKFLOW_REF"] == f"{repo}/{WORKFLOW}@refs/heads/main"
        and env["GITHUB_WORKFLOW_SHA"] == event["after"] == sha
        and re.fullmatch(SHA, sha)
        and event["forced"] is False
        and event["repository"]["full_name"] == repo,
        "not an eligible main push",
    )
    (pr,) = api(f"commits/{sha}/pulls")
    check(
        pr["state"] == "closed"
        and pr["merged_at"]
        and pr["merge_commit_sha"] == sha
        and pr["base"]["repo"]["id"] == event["repository"]["id"]
        and pr["base"]["sha"] == event["before"],
        "not the exact PR merge on the preceding main",
    )
    tree = checked_tree(sha, event["before"], pr["head"]["sha"])
    return verify_pr(api, pr, tree)


def main() -> None:
    try:
        event = json.loads(Path(os.environ["GITHUB_EVENT_PATH"]).read_bytes())
        repo = os.environ["GITHUB_REPOSITORY"]
        digests = verify_push(lambda path: github(repo, path), os.environ, event)
    except Exception as error:
        reason = str(error) if type(error) is ValueError else type(error).__name__
        print(f"Running full C++ CI: {reason}")
        return
    with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as output:
        for platform, digest in digests.items():
            print(f"{platform}={digest}", file=output)


if __name__ == "__main__":
    main()
