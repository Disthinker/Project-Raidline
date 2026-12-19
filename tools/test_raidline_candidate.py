import json
import stat
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
from unittest import TestCase
from unittest.mock import patch

from tools.raidline_candidate import desktop, snapshot, verify


class CandidateTest(TestCase):
    def setUp(self) -> None:
        trial = TemporaryDirectory()
        self.addCleanup(trial.cleanup)
        self.root = Path(trial.name).resolve() / "候选"
        self.profile = "ui-test-1"
        self.saves = self.root / "test-profiles" / self.profile
        self.saves.mkdir(parents=True)
        for name in ("profile.json", "profile.backup.json"):
            (self.saves / name).write_text('{"revision": 1}', encoding="utf8")
        for name in (
            "Project_Raidline.exe",
            "SDL3.dll",
            "SDL3_image.dll",
            "fmtd.dll",
            "libpng16d.dll",
            "zd.dll",
        ):
            (self.root / name).write_bytes(b"demo")
        self.asset = self.root / "assets" / "ui" / "texture.png"
        self.asset.parent.mkdir(parents=True)
        self.asset.write_bytes(b"texture")

    def test_save_progress_is_not_frozen(self) -> None:
        record = snapshot(self.root, self.profile)
        self.assertNotIn("revision", json.dumps(record))
        (self.saves / "profile.json").write_text('{"revision": 5}', encoding="utf8")
        verify(self.root, record)
        (self.saves / "profile.backup.json").write_bytes(b"broken")
        with self.assertRaises(ValueError):
            verify(self.root, record)

    def test_runtime_drift(self) -> None:
        record = snapshot(self.root, self.profile)
        for name in ("Project_Raidline.exe", "SDL3.dll", "assets/ui/texture.png"):
            path = self.root / name
            saved = path.read_bytes()
            path.write_bytes(b"replacement")
            with self.assertRaises(ValueError):
                verify(self.root, record)
            path.write_bytes(saved)
        (self.root / "another.dll").write_bytes(b"additional")
        with self.assertRaises(ValueError):
            verify(self.root, record)

    def test_reject_new_incomplete_package(self) -> None:
        for path in (
            self.saves / "profile.backup.json",
            self.saves / "profile.json",
            self.root / "fmtd.dll",
            self.root / "Project_Raidline.exe",
            self.asset,
        ):
            data = path.read_bytes()
            path.unlink()
            with self.assertRaises((OSError, ValueError)):
                snapshot(self.root, self.profile)
            path.write_bytes(data)

    def test_path_and_profile_guards(self) -> None:
        for profile in ("", ".", "../old", "A", "old/name", "old\\name", "profile 2"):
            with self.assertRaises(ValueError):
                snapshot(self.root, profile)
        with self.assertRaises(ValueError):
            snapshot(self.root / ".." / self.root.name, self.profile)
        (self.root / "assets" / "stolen").hardlink_to(self.saves / "profile.json")
        with self.assertRaises(ValueError):
            snapshot(self.root, self.profile)

    def test_reparse_directory(self) -> None:
        info = SimpleNamespace(
            st_mode=stat.S_IFDIR,
            st_file_attributes=stat.FILE_ATTRIBUTE_REPARSE_POINT,
        )
        with patch.object(Path, "lstat", return_value=info):
            with self.assertRaises(ValueError):
                snapshot(self.root, self.profile)

    def test_shortcut_success_and_failure(self) -> None:
        target = self.root / "Project_Raidline.exe"
        data = {
            "target": str(target),
            "workingDirectory": str(self.root),
            "arguments": "--test-profile ui-test-1",
            "shortcutSha256": "7" * 64,
        }
        with (
            patch("tools.raidline_candidate.os") as system,
            patch("tools.raidline_candidate.subprocess.run") as run,
        ):
            system.name = "posix"
            with self.assertRaises(ValueError):
                desktop()
            run.assert_not_called()
            system.name = "nt"
            system.environ = {"PSModulePath": "foreign"}
            run.return_value.returncode = 1
            with self.assertRaises(ValueError):
                desktop()
            run.return_value.returncode = 0
            run.return_value.stdout = json.dumps(data)
            record = desktop()
            self.assertEqual(record["target"], str(target))
            self.assertEqual(len(record["sha256"]), 64)
            self.assertNotIn("PSModulePath", run.call_args.kwargs["env"])
