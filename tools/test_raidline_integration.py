"""Exercise the integration CLI only in throwaway linked worktrees."""

import json
import os
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from typing import Any

CLI = Path(__file__).resolve().with_name("raidline_integration.py")
THREADS = CLI.parents[1] / "doc/coordination/THREADS.md"
ROLES = {
    role: thread
    for thread, role in re.findall(
        r"`([0-9a-f-]{36})`\s*\|\s*\[([\w-]+)\]", THREADS.read_text("utf-8-sig")
    )
}
MAIN = "main-controller"
UI = "ui-designer"
ART = "art-controller"
VFX = "vfx-designer"


class IntegrationCliTest(unittest.TestCase):
    def setUp(self) -> None:
        # TemporaryDirectory also handles Git's read-only object files on Windows.
        temp = tempfile.TemporaryDirectory(prefix="raidline integration ")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.main = self.root / "maintainer"
        self.main.mkdir()
        self.ui = self.root / "designer"
        self.env = {k: v for k, v in os.environ.items() if not k.startswith("GIT_")}
        self.env.update(
            GIT_CONFIG_GLOBAL=os.devnull,
            GIT_CONFIG_NOSYSTEM="1",
            GIT_TERMINAL_PROMPT="0",
            GIT_ALLOW_PROTOCOL="file",
        )
        self.git("init", "--initial-branch=codex/core", "--template=")
        self.git(
            "init",
            "--bare",
            "--initial-branch=main",
            "--template=",
            str(self.root / "origin.git"),
        )
        self.git("remote", "add", "origin", str(self.root / "origin.git"))
        self.base = self.commit("base")
        self.git("push", "origin", "HEAD:main")
        self.git("worktree", "add", "-b", "codex/designer", str(self.ui))
        self.registry = self.main / ".git/raidline-integration-v1"
        self.assertEqual(self.git("rev-parse", "--show-toplevel"), self.main.as_posix())

    def git(self, *args: str) -> str:
        return subprocess.run(
            [
                "git",
                "-c",
                "user.name=Integration fixture",
                "-c",
                "user.email=fixture@example.invalid",
                *args,
            ],
            cwd=self.main,
            env=self.env,
            check=True,
            capture_output=True,
            encoding="utf8",
            timeout=30,
        ).stdout.strip()

    def commit(self, label: str) -> str:
        self.git("commit", "--allow-empty", "-m", label)
        return self.git("rev-parse", "HEAD")

    def invoke(
        self, tree: Path, role: str, *args: str, error: str = ""
    ) -> dict[str, Any]:
        self.assertTrue(tree.resolve().is_relative_to(self.root))
        result = subprocess.run(
            [sys.executable, "-B", str(CLI), *args],
            cwd=tree,
            env={**self.env, "CODEX_THREAD_ID": ROLES[role]},
            encoding="utf8",
            capture_output=True,
            timeout=45,
        )
        self.assertEqual(
            result.returncode, int(bool(error)), result.stderr or result.stdout
        )
        if error:
            self.assertIn(error, result.stderr)
            return {}
        data: dict[str, Any] = json.loads(result.stdout)
        return data

    def start(
        self, tree: Path, role: str, name: str, path: str, *args: str, error: str = ""
    ) -> None:
        self.invoke(
            tree,
            role,
            "start",
            name,
            "--version",
            "test-v1",
            "--owns",
            path,
            *args,
            error=error,
        )

    def test_shared_queue_path_conflicts_parallel_and_unmanaged(self) -> None:
        self.start(self.ui, ART, "tiles", "assets/Town/")
        self.start(
            self.main, MAIN, "floor", "assets/tOWN/tiles/floor.png", error="路径冲突"
        )
        self.start(self.main, MAIN, "world", "ASSETS", error="路径冲突")
        (self.main / "assets/town").mkdir(parents=True)
        (self.main / "assets/town/prop.png").write_bytes(b"demo")
        review = self.invoke(self.ui, ART, "status", "--scan")["review"]
        self.assertEqual(review[0]["overlaps"], {"tiles": ["assets/town/prop.png"]})
        (self.main / "assets/town/prop.png").unlink()
        self.start(self.main, MAIN, "market", "assets/township")
        status = self.invoke(self.ui, "planner", "status")
        self.assertEqual({t["task"] for t in status["queue"]}, {"tiles", "market"})
        self.start(self.ui, UI, "ui", "src/ui_panel.cpp", error="工作树已由")

    def test_owners_and_scope(self) -> None:
        self.start(self.main, "planner", "plan", "src/app.cpp", error="策划")
        for owner in (UI, ART, VFX):
            with self.subTest(owner=owner):
                self.start(self.ui, owner, "shared", "src/app.cpp", error="不直接写")
        self.start(self.ui, UI, "invalid", "src/../app.cpp", error="无效路径")
        self.start(self.ui, VFX, "dust", "src/dust_vfx.cpp")
        self.invoke(self.main, UI, "leave", "dust", "--evidence", "test", error="无权")
        (self.ui / "src").mkdir()
        (self.ui / "src/app.cpp").write_text("outside", encoding="utf8")
        self.invoke(self.ui, VFX, "check", "dust", error="越界改动")
        self.assertEqual((self.ui / "src/app.cpp").read_text("utf8"), "outside")

    def test_freeze_and_bundle(self) -> None:
        path = "src/ui_panel.cpp"
        self.start(self.ui, UI, "panel", path)
        (self.ui / "src").mkdir()
        source = self.ui / path
        source.write_bytes(b"panel")
        self.start(
            self.main,
            MAIN,
            "bundle",
            "src/app.cpp",
            "--include",
            "panel",
            error="已冻结",
        )
        frozen = self.invoke(self.ui, UI, "queue", "panel", "--evidence", "test")
        self.assertEqual(len(frozen["fingerprint"]), 64)
        self.start(self.main, MAIN, "bundle", "src/app.cpp", "--include", "panel")
        self.invoke(
            self.ui, UI, "leave", "panel", "--evidence", "test", error="联合任务引用"
        )
        self.invoke(self.main, MAIN, "check", "bundle", error="遗漏或改变")
        (self.main / "src").mkdir()
        (self.main / path).write_bytes(source.read_bytes())
        (self.main / "src/app.cpp").write_bytes(b"joined")
        self.invoke(self.main, MAIN, "queue", "bundle", "--evidence", "test")
        verified = self.invoke(self.main, MAIN, "check", "bundle")
        self.assertTrue(verified["frozen"])
        self.assertEqual(verified["files"], 2)
        source.write_bytes(b"changed")
        self.invoke(self.main, MAIN, "check", "bundle", error="交接指纹不一致")
        self.invoke(self.main, MAIN, "leave", "bundle", "--evidence", "cancel")
        self.invoke(self.ui, UI, "leave", "panel", "--evidence", "cancel")
        self.assertEqual(self.invoke(self.ui, UI, "status")["queue"], [])
        self.assertEqual(source.read_bytes(), b"changed")

    def test_live_main_tracking_and_dependencies(self) -> None:
        later = self.commit("advance")
        self.start(
            self.ui, UI, "panel", "src/ui_panel.cpp", "--requires", later, error="依赖"
        )
        self.start(self.ui, UI, "panel", "src/ui_panel.cpp", "--requires", self.base)
        # Push via the path without updating the origin/main tracking ref.
        self.git("push", str(self.root / "origin.git"), "HEAD:main")
        self.invoke(self.ui, UI, "check", "panel", error="远端 main 已变化")
        self.git("fetch", "origin", "main")
        self.invoke(self.ui, UI, "check", "panel", error="基线变化")

    def test_busy_lock_preserves_previous_queue(self) -> None:
        self.start(self.main, MAIN, "base", "src/app.cpp")
        db = self.registry / "queue.json"
        busy = self.registry / "busy"
        before = db.read_bytes()
        busy.write_text("peer", encoding="utf8")
        self.start(self.ui, UI, "panel", "src/ui_panel.cpp", error="另有登记")
        self.invoke(self.main, MAIN, "check", "base", error="稍后重查")
        self.assertEqual(db.read_bytes(), before)
        self.assertEqual(busy.read_text("utf8"), "peer")


if __name__ == "__main__":
    unittest.main()
