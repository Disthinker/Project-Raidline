import hashlib
import tempfile
import unittest
from pathlib import Path
from typing import TYPE_CHECKING
from unittest import mock

if TYPE_CHECKING:
    import prepare_linux_distfile as source
else:
    from ci import prepare_linux_distfile as source


class PortTests(unittest.TestCase):
    def test_mirrors_and_digest(self) -> None:
        with (
            tempfile.TemporaryDirectory() as tmp,
            mock.patch.object(source, "SHA", hashlib.sha512(b"good").hexdigest()),
            mock.patch("subprocess.run") as run,
        ):
            root = Path(tmp)
            source.prepare(root, "other")
            run.assert_not_called()

            def download(args: list[str]) -> mock.Mock:
                Path(args[-2]).write_bytes(b"bad" if "cdn." in args[-1] else b"good")
                return mock.Mock(returncode=0)

            run.side_effect = download
            source.prepare(root, source.BASE)
            self.assertEqual((root / source.NAME).read_bytes(), b"good")
            source.prepare(root, source.BASE)
            self.assertEqual(run.call_count, 2)
            (root / source.NAME).write_bytes(b"bad")
            run.side_effect = None
            run.return_value.returncode = 1
            with self.assertRaises(ValueError):
                source.prepare(root, source.BASE)
