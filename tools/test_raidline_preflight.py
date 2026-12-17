"""Exercise the CLI with a disposable local Git repo and a no-language CMake project."""

import json
import os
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
            k: v for k, v in os.environ.items() if not k.startswith(("GTEST_", "GIT_"))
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
