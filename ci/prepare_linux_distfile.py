"""Warm vcpkg's download cache for the pinned libmount port. vcpkg rechecks SHA512."""

import hashlib
import os
import subprocess
import tempfile
from pathlib import Path

BASE = "40dd49b0c9c7dbd79dc64cad5e82308eae04f67f"
NAME = "util-linux-2.41.3.tar.xz"
SHA = (
    "3d299f0e05a4c982a04dbcbaaeff1222152feedf51c56c5dbdeb75999c68269d"
    "652a994f5cdf4c1ee42bb7b28475dd0792192c299fd9bc3b45198c5b153dad00"
)


def valid(path: Path) -> bool:
    if not path.is_file():
        return False
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha512").hexdigest() == SHA


def prepare(folder: Path, baseline: str) -> None:
    if baseline != BASE:
        print("New baseline, use vcpkg port defaults")
        return
    folder.mkdir(parents=True, exist_ok=True)
    target = folder / NAME
    if valid(target):
        print("Verified cached", NAME)
        return
    with tempfile.TemporaryDirectory(dir=folder) as temp:
        for host in ("cdn.kernel.org", "www.kernel.org"):
            tmp = Path(temp) / host
            url = f"https://{host}/pub/linux/utils/util-linux/v2.41/{NAME}"
            result = subprocess.run(
                [
                    "curl",
                    "-fsSL",
                    "--proto",
                    "=https",
                    "--proto-redir",
                    "=https",
                    "--connect-timeout",
                    "8",
                    "--max-time",
                    "45",
                    "--output",
                    str(tmp),
                    url,
                ]
            )
            if result.returncode == 0 and valid(tmp):
                tmp.replace(target)
                print("Verified", NAME, "from", host)
                return
            print("Unavailable or invalid source:", host)
    # An already installed port does not need the archive. If needed, vcpkg
    # still fetches from its own mirror and requires the original checksum.
    if target.exists():
        raise ValueError("damaged libmount archive in restored cache")
    print("Use pinned vcpkg source and integrity checks")


if __name__ == "__main__":
    prepare(Path(os.environ["VCPKG_DOWNLOADS"]), os.environ["VCPKG_BASELINE"])
