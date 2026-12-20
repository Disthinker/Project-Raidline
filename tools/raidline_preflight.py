"""Build and test once at freeze. Verify the same local candidate before push."""

import argparse
import hashlib
import json
import os
import subprocess
import sys
import xml.etree.ElementTree as ET
from datetime import datetime, timezone
from pathlib import Path

LOGS = ("build.log", "ctest.log", "ctest.xml")
PROGRAM = "Project_Raidline.exe" if os.name == "nt" else "Project_Raidline"


def require(ok: bool, message: str) -> None:
    if not ok:
        raise ValueError(message)


def sha(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def digest(value: object) -> str:
    blob = json.dumps(value, sort_keys=True).encode()
    return hashlib.sha256(blob).hexdigest()


def git(*args: str) -> str:
    return (
        subprocess.check_output(["git", "--no-optional-locks", *args])
        .decode("utf-8")
        .rstrip("\n")
    )


def notes(path: str) -> bool:
    return path in ("README.md", "AGENTS.md") or (
        path.startswith("doc/") and path.endswith(".md")
    )


def at_baseline(head: str, base: str) -> bool:
    """A clean main starting point or a topic just synchronized with that main."""
    if head == base:
        return True
    parents = git("rev-list", "--parents", "-1", head).split()[1:]
    return len(parents) == 2 and parents[1] == base


def source() -> tuple[str, str, str]:
    """Hash working bytes including new and ignored inputs, independent of staging."""
    head, base = git("rev-parse", "HEAD", "origin/main").splitlines()
    baseline = at_baseline(head, base)
    if not baseline:
        parents = git("rev-list", "--parents", "-1", head).split()[1:]
        require(
            len(parents) == 1 and at_baseline(parents[0], base),
            "expected current main, a main sync or their single direct child",
        )
        dirty = git("diff", "--name-only", "-z", "HEAD")
        dirty += git("ls-files", "-z", "--others", "--exclude-standard")
        require(
            all(notes(p) for p in dirty.split("\0") if p),
            "uncommitted changes after candidate commit",
        )

    # Use explicit output exclusions, not .gitignore (assets may include DLLs).
    outputs = (
        "build",
        "out",
        "vcpkg",
        "vcpkg_installed",
        ".vs",
        ".venv",
        # Local pre-commit tools can populate these between run and verify.
        ".mypy_cache",
        ".ruff_cache",
    )
    paths = git(
        "ls-files",
        "-z",
        "--cached",
        "--others",
        "--exclude=__pycache__/",
        *(f"--exclude=/{name}/" for name in outputs),
    )
    files = {}
    for name in paths.split("\0"):
        if name and not notes(name):
            path = Path(name)
            require(not path.is_symlink(), f"linked source unsupported: {name}")
            if path.exists():
                files[name] = sha(path)
    if not baseline:
        committed = git("ls-tree", "-rz", "--name-only", head).split("\0")
        require(
            set(files) == {p for p in committed if p and not notes(p)},
            "source files do not match the candidate commit",
        )
    return head, base, digest(files)


def cache(build: Path) -> dict[str, str]:
    data = {}
    for line in (build / "CMakeCache.txt").read_text(encoding="utf-8").splitlines():
        if "=" in line and not line.startswith(("#", "//")):
            name, value = line.split("=", 1)
            data[name.split(":")[0]] = value
    require(
        Path(data["CMAKE_HOME_DIRECTORY"]).resolve() == Path.cwd().resolve(),
        "CMake build directory belongs to another checkout",
    )
    require(
        data["CMAKE_GENERATOR"] == "Ninja" and data["CMAKE_BUILD_TYPE"] == "Debug",
        "expected a Ninja Debug build",
    )
    return data


def tree(root: Path) -> dict[str, str]:
    files = {}
    for folder, dirs, names in root.walk(on_error=raise_io_error):
        if ".git" in dirs:
            dirs.remove(".git")
        for name in dirs + names:
            path = folder / name
            require(
                not path.is_symlink() and not path.is_junction(),
                f"linked inputs unsupported: {path}",
            )
        for name in names:
            path = folder / name
            files[path.relative_to(root).as_posix()] = sha(path)
    return files


def raise_io_error(error: OSError) -> None:
    raise error


def dependencies(build: Path, settings: dict[str, str]) -> str:
    roots = {
        build / "CMakeCache.txt",
        build / "build.ninja",
        build / "CMakeFiles/rules.ninja",
    }
    for path in ("generated", "_deps/rmlui-src", "vcpkg_installed"):
        if (build / path).is_dir():
            roots.add(build / path)
    keys = {
        "CMAKE_COMMAND",
        "CMAKE_CTEST_COMMAND",
        "CMAKE_MAKE_PROGRAM",
        "CMAKE_CXX_COMPILER",
        "CMAKE_CXX_COMPILER_LAUNCHER",
        "CMAKE_TOOLCHAIN_FILE",
        "CMAKE_LINKER",
        "CMAKE_RC_COMPILER",
        "CMAKE_AR",
        "VCPKG_INSTALLED_DIR",
        "_VCPKG_INSTALLED_DIR",
        "FETCHCONTENT_SOURCE_DIR_RMLUI",
        "RMLUI_SOURCE_DIR",
    }
    for key, value in settings.items():
        if key.upper() in keys or key.startswith(
            ("FREETYPE_INCLUDE_DIR", "FREETYPE_LIBRARY_")
        ):
            if value and not value.endswith("-NOTFOUND"):
                roots.update(Path(s) for s in value.split(";") if Path(s).is_absolute())
    env = {
        k: os.getenv(k)
        for k in (
            "CL",
            "_CL_",
            "CXXFLAGS",
            "INCLUDE",
            "LIB",
            "LINK",
            "_LINK_",
            "VCPKG_ROOT",
        )
    }
    if env["VCPKG_ROOT"]:
        env["VCPKG_ROOT"] = str(Path(env["VCPKG_ROOT"]).resolve())
    return digest([env, {str(p): tree(p) if p.is_dir() else sha(p) for p in roots}])


def snapshot(build: Path, candidate: Path) -> tuple[dict[str, object], list[str]]:
    settings = cache(build)
    listing = json.loads(
        subprocess.check_output(
            [
                settings["CMAKE_CTEST_COMMAND"],
                "--test-dir",
                str(build),
                "--show-only=json-v1",
            ]
        )
    )
    tests = listing["tests"]
    names = [str(t["name"]) for t in tests]
    require(
        bool(names) and len(set(names)) == len(names), "empty or duplicate CTest list"
    )
    programs = {Path(t["command"][0]) for t in tests}
    runtime = {PROGRAM: sha(build / PROGRAM)}
    runtime.update({p.name: sha(p) for p in build.glob("*.dll")})
    assets = tree(build / "assets")
    require(bool(assets) and assets == tree(Path("assets")), "stale build assets")
    if not candidate.samefile(build):
        require(tree(candidate / "assets") == assets, "stale packaged assets")
        package = {
            p.name: sha(p)
            for p in candidate.iterdir()
            if p.name == PROGRAM or p.suffix.lower() in (".exe", ".dll")
        }
        require(
            PROGRAM in package
            and all(runtime.get(n) == h for n, h in package.items())
            and all(n in package for n in runtime if not n.lower().startswith("gtest")),
            "candidate binaries differ from build",
        )
    else:
        package = runtime
    return {
        "build": str(build),
        "candidate": str(candidate),
        "dependencies": dependencies(build, settings),
        "tests": len(names),
        "discovery": digest(listing),
        "test_binaries": digest({str(p): sha(p) for p in programs}),
        "program_sha256": runtime[PROGRAM],
        "runtime": digest(runtime),
        "package": digest(package),
        "assets": digest(assets),
    }, names


def check_report(report: Path, names: list[str]) -> None:
    suite = ET.parse(report).getroot()
    cases = suite.findall("testcase")
    require(
        suite.tag == "testsuite"
        and suite.get("tests") == str(len(names))
        and sorted(c.get("name", "") for c in cases) == sorted(names),
        "JUnit results do not cover the exact registered CTest list",
    )
    for key in ("failures", "errors", "disabled", "skipped"):
        require(suite.get(key, "0") == "0", f"CTest reported {key}")
    for case in cases:
        require(
            case.get("status") == "run"
            and not any(
                case.find(k) is not None for k in ("failure", "error", "skipped")
            ),
            f"test did not pass: {case.get('name')}",
        )


def logged(log: Path, *cmd: str) -> None:
    print(subprocess.list2cmdline(cmd), flush=True)
    with log.open("wb") as stream:
        result = subprocess.run(cmd, stdout=stream, stderr=subprocess.STDOUT)
    require(result.returncode == 0, f"exit {result.returncode}, see {log}")


def check_test_inputs() -> None:
    # Only reject inputs that replace a fixture, change the backend or drive
    # a different UI or replay path. Keep output-only capture directories.
    present = (
        "RAIDLINE_VERIFY_ASSET_ROOT",
        "RAIDLINE_INVENTORY_LATENCY_PROFILE_DIR",
        "RAIDLINE_BIRD_WALK_PROFILE_DIR",
        "RAIDLINE_ECONOMY_COPY",
        "RAIDLINE_D3D11_REPLAY",
        "RAIDLINE_VERIFY_D3D11_VIEWPORT",
        "RAIDLINE_VERIFY_DEPTH_D3D11",
        "RAIDLINE_WORLD_REPLAY",
        "RAIDLINE_VERIFY_LIGHTING_STARTUP",
    )
    nonempty = (
        "RAIDLINE_TOWN_SUPPLY_ROOT",
        "RAIDLINE_TOWN_SUPPLY_ART_ROOT",
        "RAIDLINE_TOWN_SUPPLY_AUDIO_ROOT",
        "RAIDLINE_SURVIVAL_ASSETS",
        "RAIDLINE_VERIFY_SURVIVAL_SAVE",
        "RAIDLINE_LIGHT_V5_RENDERER",
    )
    switches = ("RAIDLINE_LEGACY_STORAGE", "RAIDLINE_REDUCED_MOTION")
    active = [key for key in present if key in os.environ]
    active.extend(key for key in nonempty if os.getenv(key))
    active.extend(key for key in switches if os.getenv(key) == "1")
    require(not active, "remove test input overrides: " + ", ".join(active))


def preflight(
    mode: str, build: Path, evidence: Path, candidate: Path, jobs: int
) -> None:
    proof = evidence / "preflight.json"
    running = mode == "run"
    if running:
        proof.write_text('{"status":"incomplete"}', encoding="utf-8")
    else:
        initial = proof.read_bytes()
        saved = json.loads(initial)
        require(saved.get("status") == "passed", "no successful preflight")
    require(
        Path(git("rev-parse", "--show-toplevel")).resolve() == Path.cwd().resolve(),
        "run from the checkout root",
    )
    require(
        not any(k.startswith("GTEST_") for k in os.environ),
        "remove GoogleTest environment overrides before validating",
    )
    check_test_inputs()
    head, base, files = source()
    if running:
        require(jobs > 0, "expected a positive job count")
        logged(
            evidence / LOGS[0],
            cache(build)["CMAKE_COMMAND"],
            "--build",
            str(build),
            "--parallel",
            str(jobs),
        )
    state, names = snapshot(build, candidate)
    if running:
        # A zero exit without a fresh JUnit file must never reuse a previous run.
        (evidence / LOGS[2]).write_bytes(b"")
        logged(
            evidence / LOGS[1],
            cache(build)["CMAKE_CTEST_COMMAND"],
            "--test-dir",
            str(build),
            "--no-tests=error",
            "--output-on-failure",
            "-j",
            str(jobs),
            "--output-junit",
            str(evidence / LOGS[2]),
        )
        require(
            source() == (head, base, files), "source or baseline changed during run"
        )
        require(snapshot(build, candidate)[0] == state, "build changed during CTest")
    check_report(evidence / LOGS[2], names)
    state.update(
        {
            "source": files,
            "baseline": base,
            "logs": {name: sha(evidence / name) for name in LOGS},
        }
    )
    if running:
        saved = {
            "status": "passed",
            "frozen_head": head,
            "state": state,
            "utc": datetime.now(timezone.utc).isoformat(),
        }
        temp = proof.with_suffix(".tmp")
        temp.write_text(json.dumps(saved, indent=2) + "\n", encoding="utf-8")
        temp.replace(proof)
    else:
        if saved["frozen_head"] != head:
            require(
                git("rev-list", "--parents", "-1", head).split()
                == [head, saved["frozen_head"]],
                "candidate commit changed",
            )
        for key, value in state.items():
            require(saved["state"][key] == value, f"preflight mismatch: {key}")
        require(proof.read_bytes() == initial, "preflight was replaced during verify")
    print(
        f"{mode} OK: {len(names)} tests, HEAD {head}, "
        f"program {state['program_sha256']}, proof {sha(proof)}"
    )


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("run", "verify"))
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--evidence", type=Path, required=True)
    parser.add_argument("--candidate", type=Path)
    parser.add_argument("-j", "--jobs", type=int, default=8)
    args = parser.parse_args()
    try:
        # Ninja records dependencies relative to the spelling of its build
        # directory. Resolving a junction to a deeper path can rebuild every
        # object even when the CMake cache and all inputs are unchanged.
        build = args.build.absolute()
        configured = cache(build).get("CMAKE_CACHEFILE_DIR")
        if configured:
            require(build.samefile(configured), "inconsistent CMake build directory")
            build = Path(configured)
        candidate = (args.candidate or build).resolve()
        evidence = args.evidence.resolve()
        require(
            not any(
                evidence.is_relative_to(p.resolve())
                for p in (Path.cwd().resolve(), build, candidate)
            ),
            "keep evidence outside the checkout, build and package",
        )
        lock = evidence / ".preflight.running"
        if args.mode == "run":
            evidence.mkdir(parents=True, exist_ok=True)
            lock.touch(exist_ok=False)
            try:
                preflight(args.mode, build, evidence, candidate, args.jobs)
            finally:
                lock.unlink()
        else:
            require(not lock.exists(), "preflight in progress")
            preflight(args.mode, build, evidence, candidate, args.jobs)
    except (
        OSError,
        ValueError,
        KeyError,
        TypeError,
        IndexError,
        ET.ParseError,
        subprocess.CalledProcessError,
    ) as error:
        print(f"preflight failed: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
