"""Read-only fingerprints for the Windows Debug package and its one shortcut."""

import hashlib
import json
import os
import re
import stat
import subprocess
from pathlib import Path

_BINARY = "Project_Raidline.exe"
# Runtime libraries shipped by the supported Windows Debug preset.
_REQUIRED = (
    _BINARY,
    "SDL3.dll",
    "SDL3_image.dll",
    "fmtd.dll",
    "libpng16d.dll",
    "zd.dll",
)


def _plain(path: Path, *, directory: bool = False) -> None:
    info = path.lstat()
    is_link = getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT
    regular = stat.S_ISREG(info.st_mode) and info.st_nlink == 1
    if is_link or not (stat.S_ISDIR(info.st_mode) if directory else regular):
        raise ValueError(f"预期独立的普通文件或目录，发现异常路径 {path}")


def _directory(path: Path) -> Path:
    if ".." in path.parts:
        raise ValueError("候选路径不允许使用 ..")
    absolute = path.absolute()
    for parent in [*reversed(absolute.parents), absolute]:
        _plain(parent, directory=True)
    return absolute.resolve(strict=True)


def _digest(path: Path) -> str:
    _plain(path)
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def _profile(root: Path, name: str) -> None:
    # Match src/main.cpp. Never fall back to the user's default save directory.
    if not isinstance(name, str) or not re.fullmatch("[a-z0-9-]+", name):
        raise ValueError("无效的 --test-profile 名称")
    folder = _directory(root / "test-profiles" / name)
    for filename in ("profile.json", "profile.backup.json"):
        path = folder / filename
        _plain(path)
        try:
            value = json.loads(path.read_text(encoding="utf-8-sig"))
        except (UnicodeError, ValueError, RecursionError):
            raise ValueError(f"试玩档无法读取为 JSON {path}") from None
        if not isinstance(value, dict) or not value:
            raise ValueError(f"试玩档缺少必要的 JSON 对象 {path}")


def _runtime(root: Path) -> dict[str, str]:
    files: dict[str, str] = {}
    for filename in _REQUIRED:
        path = root / filename
        _plain(path)
        if not path.stat().st_size:
            raise ValueError(f"候选文件为空 {path}")
    for path in root.iterdir():
        if path.suffix.lower() in (".exe", ".dll"):
            files[path.name] = _digest(path)

    pending = [root / "assets"]
    initial = len(files)
    while pending:
        folder = pending.pop()
        _plain(folder, directory=True)
        for path in folder.iterdir():
            if stat.S_ISDIR(path.lstat().st_mode):
                pending.append(path)
            else:
                files[path.relative_to(root).as_posix()] = _digest(path)
    if len(files) == initial:
        raise ValueError("候选缺少运行资源")
    return files


def snapshot(root: Path, profile: str) -> dict[str, object]:
    """Record all runtime bytes. Validate both saves without collecting progress."""
    root = _directory(root)
    _profile(root, profile)
    return {"root": str(root), "profile": profile, "files": _runtime(root)}


def verify(root: Path, snapshot: dict[str, object]) -> None:
    """Recompute from a trusted root, never follow paths in a stored manifest."""
    if not isinstance(snapshot, dict) or not isinstance(snapshot.get("profile"), str):
        raise ValueError("无效的候选记录")
    root = _directory(root)
    expected = snapshot.get("files")
    if str(root) != snapshot.get("root") or not isinstance(expected, dict):
        raise ValueError("候选目录或文件清单与封存记录不符")
    _profile(root, str(snapshot["profile"]))
    actual = _runtime(root)
    for name in actual.keys() | expected.keys():
        if actual.get(name) != expected.get(name) or name not in actual:
            raise ValueError(f"候选与封存记录不符 {name}")


_READ_SHORTCUT = r"""
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
$p = Join-Path ([Environment]::GetFolderPath('Desktop')) 'Project Raidline Debug.lnk'
if (!(Test-Path -LiteralPath $p -PathType Leaf)) { throw 'Desktop shortcut missing' }
$before = (Get-FileHash -LiteralPath $p).Hash
# WScript.Shell opens the existing link in memory. Never call Save.
$link = (New-Object -ComObject WScript.Shell).CreateShortcut($p)
if ((Get-FileHash -LiteralPath $p).Hash -ne $before) { throw 'Desktop changed' }
@{target=$link.TargetPath; workingDirectory=$link.WorkingDirectory
  arguments=$link.Arguments; shortcutSha256=$before.ToLowerInvariant()
} | ConvertTo-Json -Compress
"""


def desktop() -> dict[str, str]:
    """Read the live link on Windows. Do not create one or run the game."""
    if os.name != "nt":
        raise ValueError("桌面入口检查只支持 Windows")
    # Let Windows PowerShell locate its own Utility module under a pwsh host.
    env = {k: v for k, v in os.environ.items() if k.upper() != "PSMODULEPATH"}
    try:
        result = subprocess.run(
            [
                "powershell.exe",
                "-NoProfile",
                "-NonInteractive",
                "-Command",
                _READ_SHORTCUT,
            ],
            capture_output=True,
            timeout=20,
            env=env,
        )
    except subprocess.TimeoutExpired:
        raise ValueError("读取桌面快捷方式超时") from None
    if result.returncode:
        raise ValueError("无法读取桌面 Project Raidline Debug.lnk 或读取期间入口已变化")
    record: dict[str, str] = json.loads(result.stdout)
    target = Path(record["target"])
    if not target.is_absolute() or target.name != _BINARY:
        raise ValueError("桌面入口未指向预期的 Project_Raidline.exe")
    path = _directory(target.parent) / target.name
    record["target"] = str(path)
    record["sha256"] = _digest(path)
    return record
