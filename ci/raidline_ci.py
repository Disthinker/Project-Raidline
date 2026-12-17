"""Build identity, complete CTest partitions and bounded performance replay."""

import hashlib
import json
import os
import platform
import re
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET
from collections.abc import Collection
from pathlib import Path
from typing import TYPE_CHECKING

Tests = dict[str, list[str]]

BUILD = Path("build").resolve()
LOG = Path("ci-logs")
TIMING = "^raidline_timing$"


def require(ok: object, message: str) -> None:
    if not ok:
        raise ValueError(message)


def output(name: str, value: str | int) -> None:
    with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as stream:
        print(f"{name}={value}", file=stream)


def digest(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def fingerprint() -> None:
    # Missing image details must not match another machine by accident.
    facts = {
        k: os.environ.get(k, "")
        for k in (
            "ImageOS",
            "ImageVersion",
            "RUNNER_ARCH",
            "RUNNER_OS",
            "BUILD_TYPE",
            "VCPKG_BASELINE",
        )
    }
    facts["platform"] = platform.machine()
    for tool in ("cmake", "ctest", "ninja", "cl" if os.name == "nt" else "g++"):
        location = shutil.which(tool)
        if location is None:
            raise FileNotFoundError(tool)
        facts[tool] = digest(Path(location))
    facts["vcpkg"] = digest(
        Path(os.environ["VCPKG_INSTALLATION_ROOT"])
        / ("vcpkg.exe" if os.name == "nt" else "vcpkg")
    )
    if os.name == "nt":
        facts["vs"] = os.environ.get("VCToolsVersion", "")
        facts["sdk"] = os.environ.get("WindowsSDKVersion", "")
    else:
        facts["packages"] = hashlib.sha256(
            subprocess.check_output(["dpkg-query", "-W"])
        ).hexdigest()
    if not all(facts.values()):
        print("Incomplete runner metadata; cross-run verification unavailable.")
        facts["nonce"] = os.urandom(16).hex()
    value = hashlib.sha256(json.dumps(facts, sort_keys=True).encode()).hexdigest()
    LOG.mkdir(exist_ok=True)
    (LOG / "environment.json").write_text(json.dumps(facts, indent=2), encoding="utf8")
    output("digest", value)
    output("previous", int(os.environ["GITHUB_RUN_ATTEMPT"]) - 1)
    print("Environment digest", value)


def inventory() -> tuple[Tests, Tests]:
    listing = json.loads(
        subprocess.check_output(
            ["ctest", "--test-dir", str(BUILD), "--show-only=json-v1"]
        )
    )
    regular: Tests = {}
    timed: Tests = {}
    for case in listing["tests"]:
        name = case["name"]
        require(name not in regular and name not in timed, f"duplicate test {name}")
        props = {p["name"]: p["value"] for p in case["properties"]}
        isolated = "raidline_timing" in props.get("LABELS", [])
        require(
            isolated == bool(props.get("RUN_SERIAL")), f"wrong test isolation: {name}"
        )
        (timed if isolated else regular)[name] = case["command"]
    require(regular and timed, "empty test partition")
    return regular, timed


def report(path: Path, expected: Collection[str]) -> list[str]:
    root = ET.parse(path).getroot()
    cases = root.findall("testcase")
    require(
        root.tag == "testsuite"
        and int(root.attrib["tests"]) == len(expected)
        and sorted(case.attrib["name"] for case in cases) == sorted(expected),
        "CTest did not run the entire selection",
    )
    require(
        not any(int(root.get(k, "0")) for k in ("disabled", "skipped", "errors")),
        "unexpected disabled, skipped or errored case",
    )
    failures = []
    for case in cases:
        require(
            case.get("status") in ("run", "fail")
            and case.find("skipped") is None
            and case.find("error") is None,
            "incomplete CTest case",
        )
        if case.find("failure") is not None:
            failures.append(case.attrib["name"])
        else:
            require(case.get("status") == "run", "invalid success")
    require(
        len(failures) == int(root.get("failures", "0")), "inconsistent failure count"
    )
    return failures


def run_tests(timing: bool) -> None:
    LOG.mkdir(exist_ok=True)
    regular, timed = inventory()
    print(
        f"Discovered {len(regular)} functional + {len(timed)} isolated tests",
        flush=True,
    )
    path = LOG / ("timing.xml" if timing else "functional.xml")
    path.unlink(missing_ok=True)
    cmd = [
        "ctest",
        "--test-dir",
        str(BUILD),
        "--no-tests=error",
        "--output-on-failure",
        "--parallel",
        "1" if timing else "4",
        "-L" if timing else "-LE",
        TIMING,
        "--output-junit",
        str(path.resolve()),
    ]
    result = subprocess.run(cmd)
    bad = report(path, timed if timing else regular)
    if result.returncode or bad:
        if (
            timing
            and result.returncode == 8
            and bad
            and not report(LOG / "functional.xml", regular)
        ):
            make_replay(bad, timed)
        sys.exit(1)


REPLAY = Path("ci-replay")


def identity(attempt: int) -> list[str | int]:
    facts: list[str | int] = [
        os.environ[k]
        for k in (
            "GITHUB_RUN_ID",
            "GITHUB_SHA",
            "GITHUB_WORKFLOW_SHA",
            "RUNNER_OS",
            "CI_ENV_DIGEST",
        )
    ]
    return [*facts, attempt]


def check_case(name: str, binary: str) -> None:
    require(
        re.fullmatch(r"\w+[.]\w+", name, re.ASCII)
        and re.fullmatch(
            r"\w+Tests?" + (r"\.exe" if os.name == "nt" else ""), binary, re.ASCII
        ),
        "unexpected timing target",
    )


def make_replay(bad: list[str], timed: Tests) -> None:
    # Only a completed CTest run with failing runtime-bound assertions can opt in.
    # A semantic assertion or crash in a combined correctness/timing test stays full.
    for case in ET.parse(LOG / "timing.xml").getroot().findall("testcase"):
        if case.get("name") not in bad:
            continue
        trace = case.findtext("system-out", "")
        if not time_failure(trace):
            print("Not an isolated time-bound failure, no retry package")
            return
    REPLAY.mkdir()
    cases, binaries = {}, {}
    for name in bad:
        command = timed[name]
        path = Path(command[0])
        check_case(name, path.name)
        require(
            path.resolve().parent == BUILD
            and command[1:]
            == ["--gtest_filter=" + name, "--gtest_also_run_disabled_tests"],
            "nonstandard timing test",
        )
        cases[name] = path.name
        if path.name not in binaries:
            binaries[path.name] = digest(path)
            shutil.copyfile(path, REPLAY / path.name)
    for xml in ("functional.xml", "timing.xml"):
        shutil.copyfile(LOG / xml, REPLAY / xml)
    manifest = {
        "identity": identity(int(os.environ["GITHUB_RUN_ATTEMPT"])),
        "cases": cases,
        "binaries": binaries,
        "tests": sorted(timed),
    }
    (REPLAY / "retry.json").write_text(json.dumps(manifest), encoding="utf8")
    output("packaged", "true")


def time_failure(trace: str) -> bool:
    # Match each GoogleTest assertion, never a word in the surrounding log.
    failures = re.split(r": (?:Failure\r?\n|error: ?)", trace)[1:]
    return bool(failures) and all(
        re.match(
            r"Expected: \((?:p95(?:\(preview\))?|copyP9[59]|\w+P95\.count\(\)"
            r"|(?:samples|sorted|\(\*samples\))\[142\])\) <=? "
            r"\((?:\d+(?:\.\d+)?|budgetMs)\), actual:",
            item,
        )
        for item in failures
    )


def validate_replay() -> dict[str, str]:
    if TYPE_CHECKING or not __package__:
        from verify_merge import JOBS, github, records, success
    else:
        from .verify_merge import JOBS, github, records, success
    previous = int(os.environ["GITHUB_RUN_ATTEMPT"]) - 1
    data = json.loads((REPLAY / "retry.json").read_bytes())
    require(
        previous >= 1 and data["identity"] == identity(previous),
        "retry identity mismatch",
    )
    run = os.environ["GITHUB_RUN_ID"]
    jobs = github(
        os.environ["GITHUB_REPOSITORY"],
        f"actions/runs/{run}/attempts/{previous}/jobs?per_page=100",
    )
    platform = {"Windows": "windows", "Linux": "ubuntu"}[os.environ["RUNNER_OS"]]
    (job,) = (j for j in records(jobs, "jobs") if j["name"] == JOBS[platform])
    steps = {s["name"]: s for s in job["steps"]}
    require(
        job["conclusion"] == "failure"
        and job["run_attempt"] == previous
        and job["run_id"] == int(run)
        and steps["Run isolated timing checks"]["conclusion"] == "failure"
        and all(
            success(steps[s])
            for s in (
                "Checkout repository",
                "Build C++ targets",
                "Run C++ tests",
                "Upload timing retry",
            )
        ),
        "previous attempt did not complete the full build and functional suite",
    )
    failed = report(REPLAY / "timing.xml", data["tests"])
    require(failed and sorted(failed) == sorted(data["cases"]), "wrong retry selection")
    for name, binary in data["cases"].items():
        check_case(name, binary)
        require(
            digest(REPLAY / binary) == data["binaries"][binary],
            "damaged test executable",
        )
    return dict(data["cases"])


def select_replay() -> None:
    try:
        validate_replay()
    except Exception as error:
        print(f"Unavailable retry evidence ({type(error).__name__}), running full CI")
        return
    output("ready", "true")


def replay() -> None:
    # Only files from the immediately preceding attempt of this exact run.
    cases = validate_replay()
    subprocess.run(
        ["cmake", "-P", str(BUILD / "sync-playtest-assets-Debug.cmake")], check=True
    )
    for name, binary in cases.items():
        path = BUILD / binary
        shutil.copyfile(REPLAY / binary, path)
        path.chmod(0o755)
        result = (LOG / (name + ".xml")).resolve()
        result.unlink(missing_ok=True)
        # Do not pass GitHub credentials into a downloaded test binary.
        env = {
            k: v for k, v in os.environ.items() if k not in ("GH_TOKEN", "GITHUB_TOKEN")
        }
        subprocess.run(
            [
                str(path),
                "--gtest_filter=" + name,
                "--gtest_also_run_disabled_tests",
                "--gtest_output=xml:" + str(result),
            ],
            cwd=BUILD,
            env=env,
            check=True,
        )
        (case,) = ET.parse(result).findall(".//testcase")
        require(
            case.attrib["classname"] + "." + case.attrib["name"] == name
            and case.get("status") == "run"
            and case.get("result") == "completed"
            and all(case.find(k) is None for k in ("error", "failure", "skipped")),
            "selective replay did not pass",
        )


if __name__ == "__main__":
    {
        "fingerprint": fingerprint,
        "functional": lambda: run_tests(False),
        "timing": lambda: run_tests(True),
        "select": select_replay,
        "retry": replay,
    }[sys.argv[1]]()
