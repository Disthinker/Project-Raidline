"""Exercise the CLI with a disposable local Git repo and a no-language CMake project."""

import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path(__file__).resolve().with_name("raidline_preflight.py")
PROGRAM = "Project_Raidline.exe" if os.name == "nt" else "Project_Raidline"
PROJECT = r"""
cmake_minimum_required(VERSION 3.21)
project(PreflightFixture NONE)
enable_testing()
add_custom_target(candidate ALL
  COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_SOURCE_DIR}/package" .
  COMMAND "${CMAKE_COMMAND}" -E touch built)
add_test(NAME example COMMAND "${CMAKE_COMMAND}" -E true)
"""


class PreflightTest(unittest.TestCase):
    def command(self, *args: str, fails: bool = False) -> str:
        proc = subprocess.run(
            args,
            cwd=self.root,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="replace",
            env=self.env,
        )
        self.assertEqual(proc.returncode != 0, fails, proc.stdout)
        return proc.stdout

    def setUp(self) -> None:
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name) / "src"
        self.root.mkdir()
        self.env = {
            k: v
            for k, v in os.environ.items()
            if not k.startswith(("GTEST_", "GIT_", "RAIDLINE_"))
        }
        self.build = self.root.parent / "build"
        self.evidence = self.root.parent / "proof"
        self.package = self.root.parent / "packaged"
        self.cmake = self.root / "CMakeLists.txt"
        self.cmake.write_text(PROJECT)
        (self.root / "doc").mkdir()
        (self.root / "assets").mkdir()
        (self.root / "assets/a").write_text("content")
        p = self.root / "package"
        shutil.copytree(self.root / "assets", p / "assets")
        (p / PROGRAM).write_text("program")
        (p / "runtime.dll").write_text("dll")
        shutil.copytree(p, self.package)
        self.command("git", "init", "-q")
        self.command("git", "config", "user.name", "Fixture")
        self.command("git", "config", "user.email", "test@example.invalid")
        self.command("git", "config", "commit.gpgsign", "false")
        self.commit()
        self.command("git", "update-ref", "refs/remotes/origin/main", "HEAD")
        dep = self.root.parent / "dependency"
        dep.mkdir()
        self.header = dep / "dep.h"
        self.header.write_text("dependency")
        self.command(
            "cmake",
            "-S",
            ".",
            "-B",
            str(self.build),
            "-G",
            "Ninja",
            "-DCMAKE_BUILD_TYPE=Debug",
            f"-DVCPKG_INSTALLED_DIR={dep}",
        )
        self.cli("run")

    def commit(self) -> None:
        self.command("git", "add", ".")
        self.command("git", "commit", "-qm", "fixture")

    def cli(self, mode: str, fails: bool = False) -> str:
        return self.command(
            sys.executable,
            "-B",
            str(SCRIPT),
            mode,
            "--build",
            str(self.build),
            "--evidence",
            str(self.evidence),
            "--candidate",
            str(self.package),
            fails=fails,
        )

    def test_input_overrides_cannot_certify_the_standard_suite(self) -> None:
        # Check the saved proof before an invalid run intentionally retires it.
        for name in (
            "VERIFY_ASSET_ROOT",
            "TOWN_SUPPLY_ROOT",
            "TOWN_SUPPLY_ART_ROOT",
            "TOWN_SUPPLY_AUDIO_ROOT",
            "SURVIVAL_ASSETS",
            "ECONOMY_COPY",
            "VERIFY_SURVIVAL_SAVE",
            "INVENTORY_LATENCY_PROFILE_DIR",
            "BIRD_WALK_PROFILE_DIR",
            "LEGACY_STORAGE",
            "REDUCED_MOTION",
            "D3D11_REPLAY",
            "VERIFY_D3D11_VIEWPORT",
            "VERIFY_DEPTH_D3D11",
            "LIGHT_V5_RENDERER",
            "WORLD_REPLAY",
            "VERIFY_LIGHTING_STARTUP",
        ):
            key = "RAIDLINE_" + name
            with self.subTest(key=key):
                self.env[key] = "1"
                try:
                    self.assertIn(key, self.cli("verify", fails=True))
                finally:
                    del self.env[key]

        self.env.update(
            RAIDLINE_TRACE_FRAMES=str(self.evidence),
            RAIDLINE_MERCHANT_QA_DIR=str(self.evidence),
            RAIDLINE_DEPTH_FRAMES=str(self.evidence),
            RAIDLINE_LEGACY_STORAGE="0",
            RAIDLINE_REDUCED_MOTION="0",
            RAIDLINE_TOWN_SUPPLY_ROOT="",
        )
        self.cli("run")
        self.cli("verify")
        self.env["RAIDLINE_ECONOMY_COPY"] = "external-fixture"
        error = self.cli("run", fails=True)
        self.assertIn("RAIDLINE_ECONOMY_COPY", error)
        self.assertNotIn("external-fixture", error)
        del self.env["RAIDLINE_ECONOMY_COPY"]
        self.assertIn("no successful preflight", self.cli("verify", fails=True))

    def test_empty_google_test_selection_is_not_a_pass(self) -> None:
        # Exercise the actual discovery property in CTest without a compiler.
        groups = SCRIPT.parents[1] / "cmake" / "RaidlineTests.cmake"
        prop = re.search(
            r"gtest_discover_tests\([^)]*\bPROPERTIES\s+"
            r'(FAIL_REGULAR_EXPRESSION\s+"[^"]+")',
            groups.read_text(encoding="utf-8"),
        )
        if prop is None:
            self.fail("missing GoogleTest discovery guard")
        fixture = (
            'add_test(NAME filtered COMMAND "${CMAKE_COMMAND}" -E echo '
            '"[==========] Running COUNT from SUITES.")\n'
            f"set_tests_properties(filtered PROPERTIES {prop[1]})\n"
        )
        for count, suites, empty in (
            ("1 test", "1 test suite", False),
            ("0 tests", "0 test suites", True),
        ):
            line = fixture.replace("COUNT", count).replace("SUITES", suites)
            self.cmake.write_text(PROJECT + line)
            output = self.cli("run", fails=empty)
            if empty:
                self.assertIn("ctest.log", output)
                log = (self.evidence / "ctest.log").read_text(errors="replace")
                self.assertIn("Running 0 tests from 0 test suites", log)
            else:
                self.cli("verify")

    def test_change_then_commit_then_new_baseline(self) -> None:
        new = self.root / "new.cpp"
        new.write_text("new")
        self.cli("verify", fails=True)
        self.cli("run")
        stamp = (self.build / "built").stat().st_mtime_ns
        new.write_text("newer")
        self.cli("verify", fails=True)
        new.write_text("new")
        (self.root / "doc/review.md").write_text("accepted")
        self.commit()
        self.cli("verify")
        self.assertEqual((self.build / "built").stat().st_mtime_ns, stamp)
        self.command("git", "update-ref", "refs/remotes/origin/main", "HEAD")
        self.cli("verify", fails=True)

    def test_updated_pr_must_refreeze_against_exact_new_main(self) -> None:
        self.command("git", "switch", "-qc", "topic")
        source = self.root / "supply.cpp"
        source.write_text("draft")
        self.commit()
        self.command("git", "switch", "-qc", "upstream", "origin/main")
        (self.root / "doc/base.md").write_text("main advanced")
        self.commit()
        self.command("git", "update-ref", "refs/remotes/origin/main", "HEAD")
        self.command("git", "switch", "-q", "topic")
        self.cli("verify", fails=True)
        self.command("git", "merge", "--no-edit", "origin/main")
        self.cli("verify", fails=True)
        source.write_text("updated")
        self.cli("run")
        self.cli("verify")
        self.commit()
        self.cli("verify")
        source.write_text("unverified")
        self.cli("verify", fails=True)
        self.commit()
        self.cli("verify", fails=True)

    def test_lint_caches_are_outputs_but_ignored_assets_are_inputs(self) -> None:
        (self.root / ".gitignore").write_text("*.dll.local\n")
        self.cli("run")
        self.commit()
        for tool in (".mypy_cache", ".ruff_cache"):
            folder = self.root / tool
            folder.mkdir()
            (folder / ".gitignore").write_text("*\n")
            (folder / "cache.db").write_text("local")
        self.cli("verify")
        (self.root / "assets/new.dll.local").write_text("unexpected")
        self.cli("verify", fails=True)

    def test_drift(self) -> None:
        self.cli("verify")
        dll = self.package / "runtime.dll"
        dll.unlink()
        self.cli("verify", fails=True)
        dll.write_text("dll")
        for path in [
            self.header,
            self.build / "CMakeCache.txt",
            self.build / PROGRAM,
            self.package / "runtime.dll",
            self.package / "assets/a",
            self.evidence / "ctest.xml",
        ]:
            with self.subTest(path=path):
                original = path.read_bytes()
                path.write_bytes(original + b"\n")
                self.cli("verify", fails=True)
                path.write_bytes(original)
        # The same test name with a different command must invalidate discovery.
        registered = self.build / "CTestTestfile.cmake"
        registered.write_text(registered.read_text().replace("true", "false"))
        self.cli("verify", fails=True)

    def test_disabled_and_failed_rerun_invalidate_success(self) -> None:
        for change, expected in (
            (
                'add_test(NAME other COMMAND "${CMAKE_COMMAND}" -E true)\n'
                "set_tests_properties(example PROPERTIES DISABLED TRUE)",
                "disabled",
            ),
            ('add_test(NAME other COMMAND "${CMAKE_COMMAND}" -E false)', "ctest.log"),
            (
                'add_test(NAME write COMMAND "${CMAKE_COMMAND}" -E touch '
                '"${CMAKE_SOURCE_DIR}/side_effect.cpp")',
                "changed during run",
            ),
            ("message(FATAL_ERROR broken)", "build.log"),
        ):
            self.cmake.write_text(PROJECT + change + "\n")
            self.assertIn(expected, self.cli("run", fails=True))
            proof = json.loads((self.evidence / "preflight.json").read_text())
            self.assertEqual(proof["status"], "incomplete")
            self.cmake.write_text(PROJECT)
            self.cli("verify", fails=True)


if __name__ == "__main__":
    unittest.main()
