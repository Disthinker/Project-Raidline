"""Desktop gate lifecycle on simulated files. No COM, game or real queue."""

import argparse
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch

from tools import raidline_candidate as package
from tools import raidline_integration as gates


class DesktopGateTest(unittest.TestCase):
    def setUp(self) -> None:
        sandbox = TemporaryDirectory()
        self.addCleanup(sandbox.cleanup)
        self.root = Path(sandbox.name)
        self.live = {
            "target": str(self.root / "old" / "Project_Raidline.exe"),
            "workingDirectory": str(self.root / "old"),
            "sha256": "a" * 64,
            "arguments": "--test-profile old",
            "shortcutSha256": "before",
        }
        self.dest = self.root / "new"
        self.pkg = {
            "root": str(self.dest),
            "profile": "new",
            "files": {"Project_Raidline.exe": "b" * 64},
        }
        self.state: gates.Record = {
            "tasks": {
                "joint": {
                    "role": gates.MAIN,
                    "fingerprint": "joint-candidate",
                    "package": self.pkg,
                }
            }
        }
        for stub in (
            patch.object(package, "desktop", side_effect=lambda: self.live.copy()),
            patch.object(gates, "validate_bundle", return_value={}),
        ):
            stub.start()
            self.addCleanup(stub.stop)

    def act(self, action: str, task: str = "joint") -> None:
        args = argparse.Namespace(
            action=action, task=task, expected="a" * 64, evidence="test"
        )
        gates.desktop_gate(self.state, args, "test-base")

    def test_protected_playtest_cannot_be_replaced(self) -> None:
        self.act("protect", "existing")
        with self.assertRaises(ValueError):
            self.act("reserve")
        with self.assertRaises(ValueError):
            self.act("unlock")
        self.act("unlock", "existing")
        self.act("reserve")
        self.act("before-switch")
        self.live["arguments"] = "--test-profile different"
        with self.assertRaises(ValueError):
            self.act("before-switch")

    def test_readback_must_match_identity_and_isolated_profile(self) -> None:
        self.act("reserve")
        self.live.update(
            target=str(self.dest / "Project_Raidline.exe"),
            workingDirectory=str(self.dest),
            sha256="b" * 64,
            shortcutSha256="after",
        )
        with self.assertRaises(ValueError):
            self.act("after-switch")
        self.live["arguments"] = "--test-profile new"
        self.act("after-switch")
        self.assertEqual(self.state["desktop"]["previous"]["sha256"], "a" * 64)
        self.assertEqual(self.state["desktop"]["current"], self.live)

    def test_wrong_version_and_non_main_cannot_reserve(self) -> None:
        self.live["sha256"] = "d" * 64
        with self.assertRaises(ValueError):
            self.act("reserve")
        with patch.object(gates, "role", return_value="ui-designer"):
            with self.assertRaises(ValueError):
                gates.execute(
                    self.state,
                    argparse.Namespace(action="protect", task="checking"),
                    self.root,
                )
        self.assertNotIn("desktop", self.state)

    def test_missing_runtime_resources_or_edited_ui_fail(self) -> None:
        folder = self.root / "assets"
        folder.mkdir()
        asset = folder / "page.rml"
        asset.write_bytes(b"page\r\n")
        content = self.dest / "assets" / "page.rml"
        content.parent.mkdir(parents=True)
        content.write_bytes(b"page\n")
        args = argparse.Namespace(package=str(self.dest), profile="new", evidence="ok")
        row: gates.Record = {"tree": str(self.root)}
        with (
            patch.object(package, "snapshot", return_value=self.pkg),
            patch.object(gates, "git", return_value="assets/page.rml\0"),
        ):
            with self.assertRaises(ValueError):
                gates.freeze(row, {"p": "x"}, args)
            files = self.pkg["files"]
            assert isinstance(files, dict)
            files["assets/page.rml"] = gates.digest(content)
            asset.write_bytes(b"wrong")
            with self.assertRaises(ValueError):
                gates.freeze(row, {"p": "x"}, args)
            asset.write_bytes(b"page\r\n")
            gates.freeze(row, {"p": "x"}, args)
            self.assertIn("fingerprint", row)
