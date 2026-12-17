"""Install a pinned compiler launcher outside the checkout; no system changes."""

import hashlib
import io
import os
import subprocess
import sys
import tarfile
import tempfile
import urllib.request
import zipfile
from pathlib import Path

VERSION = "0.21.0"
BUNDLES = {
    "win32": (
        "x86_64-pc-windows-msvc",
        "1a2b19e68170ce500784a9d252c2a63eeca37fe5649bccb6a6bc681072241a34",
    ),
    "linux": (
        "x86_64-unknown-linux-musl",
        "178e37c0b0d48f8f95f72b6ea9e1f2c1327be93822dc98de36d25c851dc65c80",
    ),
}


def install(directory: Path) -> None:
    platform, expected = BUNDLES[sys.platform]
    windows = sys.platform == "win32"
    name = f"sccache-v{VERSION}-{platform}"
    exe = "sccache.exe" if windows else "sccache"
    url = f"https://github.com/mozilla/sccache/releases/download/v{VERSION}/{name}" + (
        ".zip" if windows else ".tar.gz"
    )
    with urllib.request.urlopen(url, timeout=45) as stream:
        data = stream.read()
    if hashlib.sha256(data).hexdigest() != expected:
        raise ValueError("sccache release digest mismatch")
    if windows:
        with zipfile.ZipFile(io.BytesIO(data)) as archive:
            binary = archive.read(f"{name}/{exe}")
    else:
        with tarfile.open(fileobj=io.BytesIO(data), mode="r:gz") as bundle:
            member = bundle.extractfile(f"{name}/{exe}")
            if member is None:
                raise ValueError("sccache archive entry is not a file")
            with member:
                binary = member.read()
    directory.mkdir(parents=True, exist_ok=True)
    target = directory / exe
    target.write_bytes(binary)
    target.chmod(0o755)
    print(target)
    if "GITHUB_PATH" in os.environ:
        with open(os.environ["GITHUB_PATH"], "a", encoding="utf-8") as output:
            print(directory.resolve(), file=output)


def probe() -> None:
    # In some localized MSVC installations the cached /showIncludes prefix
    # is lost. A high hit rate with a broken incremental graph is unsafe.
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        (root / "CMakeLists.txt").write_text(
            "cmake_minimum_required(VERSION 3.25)\nproject(CacheCheck CXX)\n"
            "add_library(sample OBJECT sample.cpp)\n"
        )
        (root / "sample.cpp").write_text(
            '#include "outer.hpp"\nint read_value() {return VALUE;}\n'
        )
        (root / "outer.hpp").write_text('#include "inner.hpp"\n')
        header = root / "inner.hpp"
        header.write_text("#define VALUE 1\n")
        subprocess.run(
            [
                "cmake",
                "-S",
                ".",
                "-B",
                "out",
                "-G",
                "Ninja",
                "-DCMAKE_BUILD_TYPE=Debug",
                "-DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=Embedded",
                "-DCMAKE_CXX_COMPILER_LAUNCHER=sccache",
            ],
            cwd=root,
            check=True,
        )
        for _ in range(2):
            subprocess.run(
                ["cmake", "--build", "out", "--clean-first"], cwd=root, check=True
            )
            deps = subprocess.check_output(
                ["ninja", "-C", "out", "-t", "deps"], cwd=root
            )
            if b"inner.hpp" not in deps:
                raise RuntimeError("Ninja lost transitive dependencies")
        header.write_text("#error RAIDLINE_EXPECTED_HEADER_REBUILD\n")
        result = subprocess.run(
            ["cmake", "--build", "out"], cwd=root, capture_output=True
        )
        if (
            not result.returncode
            or b"RAIDLINE_EXPECTED_HEADER_REBUILD" not in result.stdout + result.stderr
        ):
            raise RuntimeError("Changed header did not invalidate the cached object")
        print("Verified cold, warm and changed-header builds")


if __name__ == "__main__":
    if sys.argv[1] == "--probe":
        probe()
    else:
        install(Path(sys.argv[1]))
