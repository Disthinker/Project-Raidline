"""Coordinate linked worktrees. Never edit a checkout, switch the desktop or publish."""

import argparse
import hashlib
import json
import os
import re
import subprocess
import sys
from collections.abc import Iterator
from contextlib import contextmanager
from pathlib import Path
from typing import TYPE_CHECKING, Any, cast

if TYPE_CHECKING or __package__:
    from . import raidline_candidate as package
else:
    import raidline_candidate as package

MAIN = "main-controller"
VERSION = "RL-MULTI-THREAD-INTEGRATION-v1"
RULES = Path(__file__).resolve().parent.parent / "doc" / "coordination"
Record = dict[str, Any]


def require(ok: bool, reason: str) -> None:
    if not ok:
        raise ValueError(reason)


def role() -> str:
    # This is a coordination check. It grants no identity, permission or approval.
    identity = os.environ.get("CODEX_THREAD_ID", "")
    text = (RULES / "THREADS.md").read_text("utf-8-sig")
    pairs = re.findall(r"\x60([0-9a-f-]{36})\x60\s*\|\s*\[([\w-]+)\]", text)
    require(
        len(pairs) == len(dict(pairs)) == len(set(dict(pairs).values())) == 5,
        "五线程登记表缺失或重复",
    )
    require(identity in dict(pairs), "会话 ID 未登记，只可查看 status")
    return str(dict(pairs)[identity])


def git(root: Path, *args: str) -> str:
    p = subprocess.run(
        ["git", "--no-optional-locks", "-C", str(root), *args],
        capture_output=True,
        timeout=40,
        env={**os.environ, "GIT_TERMINAL_PROMPT": "0"},
    )
    if p.returncode:
        msg = p.stderr.decode("utf8", "replace").strip()[:240]
        raise ValueError(f"{root} Git {args[0]} 检查失败 {msg}")
    return p.stdout.decode("utf8").rstrip("\n")


def baseline(root: Path) -> str:
    local = git(root, "rev-parse", "refs/remotes/origin/main")
    upstream = git(root, "ls-remote", "--exit-code", "origin", "refs/heads/main")
    require(
        upstream == local + "\trefs/heads/main",
        "远端 main 已变化，先 fetch 并重新核对依赖",
    )
    return local


def identity(root: Path) -> str:
    branch = git(root, "branch", "--show-current")
    require(branch.startswith("codex/"), "须在独立 codex/ 分支操作")
    return branch


def norm(path: str) -> str:
    clean = path.replace("\\", "/").removesuffix("/")
    require(
        not re.search(r'[\x00-\x1f:*?"<>|]', clean)
        and all(
            p and p == p.rstrip(". ") and p.casefold() != ".git"
            for p in clean.split("/")
        ),
        f"无效路径 {path}",
    )
    return clean.casefold()


def covers(prefix: str, path: str) -> bool:
    p, k = norm(prefix), norm(path)
    return k == p or k.startswith(p + "/")


def authorize(owner: str, task: str, paths: list[str]) -> None:
    for path in paths:
        key = norm(path)
        require(key == path.casefold().rstrip("/"), "使用仓库相对路径和 /")
        if owner == MAIN or key == f"doc/exec-plans/active/{task}.md":
            continue
        allowed = {
            "art-controller": r"assets/.+|art/asset_manifest\.yaml|"
            r"(?:src/art_|tests/test_art_)[^/]+",
            "ui-designer": r"(src/ui_|tests/test_ui_)[^/]+|"
            r"assets/ui/.+\.(rml|rcss)",
            "vfx-designer": r"(?:src/|tests/test_)(?:vfx_[^/]+|"
            r"[^/]+_vfx\.(?:cpp|h|hpp))",
        }
        require(
            bool(re.fullmatch(allowed[owner], key)),
            f"{owner} 不直接写 {path}，共享接线或未分配路径交主控",
        )


def changes(root: Path, base: str) -> list[str]:
    tracked = git(root, "diff", "--name-only", "--no-renames", "-z", base, "--")
    new = git(root, "ls-files", "--others", "--exclude-standard", "-z")
    return sorted(set(filter(None, (tracked + new).split("\0"))))


def digest(p: Path) -> str:
    with p.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def source(row: Record, base: str) -> dict[str, str]:
    root = Path(row["tree"])
    require(identity(root) == row["branch"], "登记分支已经改变")
    require(
        row["base"] == base and git(root, "merge-base", base, "HEAD") == base,
        "分支落后或基线变化，保留原稿，在新基线上重新核对登记",
    )
    require(not git(root, "ls-files", "-u"), "存在未解决冲突")
    require(
        not (
            set(
                git(
                    root, "diff", "--cached", "--no-renames", "--name-only", "-z"
                ).split("\0")
            )
            & set(git(root, "diff", "--no-renames", "--name-only", "-z").split("\0"))
            - {""}
        ),
        "同一路径同时有暂存和未暂存改动，先核对提交范围",
    )
    result = {}
    for path in changes(root, base):
        require(any(covers(p, path) for p in row["paths"]), f"越界改动 {path}")
        file = root / path
        require(
            file.resolve().is_relative_to(root.resolve()) and not file.is_symlink(),
            "路径越界或链接 " + path,
        )
        require(not file.exists() or file.is_file(), f"不支持嵌套仓库 {path}")
        result[path] = digest(file) if file.is_file() else "deleted"
    require(len(set(map(norm, result))) == len(result), "路径大小写冲突")
    return result


def validate(row: Record, base: str) -> dict[str, str]:
    actual = source(row, base)
    if "files" in row:
        record = {k: v for k, v in row.items() if k != "fingerprint"}
        require(
            row.get("fingerprint")
            == hashlib.sha256(json.dumps(record, sort_keys=True).encode()).hexdigest(),
            "交接索引已变化",
        )
        require(actual == row["files"], f"{row['task']} 源码或资源与交接指纹不一致")
    if "package" in row:
        pkg = row["package"]
        package.verify(Path(pkg["root"]), pkg)
    return actual


def validate_bundle(row: Record, tasks: Record, base: str) -> dict[str, str]:
    actual = validate(row, base)
    for dependency in row["include"]:
        payload = validate(tasks[dependency], base)
        for path, h in payload.items():
            require(actual.get(path) == h, f"联合版本遗漏或改变 {dependency} 的 {path}")
    return actual


def begin(
    args: argparse.Namespace, root: Path, owner: str, tasks: Record, base: str
) -> Record:
    task = args.task
    require(task not in tasks, f"{task} 已登记")
    require(re.fullmatch(r"[a-z0-9][a-z0-9-]*", task) is not None, "无效任务 ID")
    require(bool(args.version.strip()), "版本不能为空")
    paths = list(args.owns)
    authorize(owner, task, paths)
    includes = args.include
    require(not includes or owner == MAIN, "只有主控可接手已冻结的模块")
    for sha in args.requires:
        require(
            bool(re.fullmatch(r"[0-9a-f]{40}", sha))
            and git(root, "merge-base", sha, base) == sha,
            f"依赖尚未进入当前主线 {sha}",
        )
    for name in includes:
        other = tasks[name]
        require(
            "files" in other and not other["include"],
            f"只能接手已冻结的独立任务 {name}",
        )
        validate(other, base)
        paths.extend(other["paths"])
    for name, other in tasks.items():
        require(Path(other["tree"]) != root, f"工作树已由 {name} 使用")
        if name in includes:
            continue
        for p in paths:
            for q in other["paths"]:
                if covers(p, q) or covers(q, p):
                    raise ValueError(f"路径冲突 {name} ({other['role']}) {q} 与 {p}")
    row = dict(
        task=task,
        version=args.version,
        role=owner,
        tree=str(root),
        branch=identity(root),
        base=base,
        paths=sorted(set(paths)),
        include=includes,
        requires=args.requires,
    )
    source(row, base)
    return row


def freeze(row: Record, files: dict[str, str], args: argparse.Namespace) -> None:
    require("files" not in row, "已经冻结，不能覆盖已有交接")
    require(bool(files), "无可交接的改动")
    require(bool(args.package) == bool(args.profile), "程序目录和独立档名须一起提供")
    if args.package:
        pkg = package.snapshot(Path(args.package), args.profile)
        root = Path(row["tree"])
        paths = git(
            root,
            "ls-files",
            "--cached",
            "--others",
            "--exclude-standard",
            "-z",
            "--",
            "assets/",
        )
        expected = {
            p: digest(root / p) for p in paths.split("\0") if p and (root / p).is_file()
        }
        actual = {
            p: h
            for p, h in cast(dict[str, str], pkg["files"]).items()
            if p.startswith("assets/")
        }
        # Git on Windows can check out the same text asset with CRLF.
        # Only the source-to-package comparison normalizes known UI text.
        for name in actual.keys() & expected.keys():
            if actual[name] != expected[name] and name.endswith((".rml", ".rcss")):
                asset = Path(str(pkg["root"])) / name
                if asset.read_bytes().replace(b"\r\n", b"\n") == (
                    root / name
                ).read_bytes().replace(b"\r\n", b"\n"):
                    expected[name] = actual[name]
        missing = [
            p
            for p in sorted(actual.keys() | expected.keys())
            if actual.get(p) != expected.get(p)
        ]
        require(not missing, f"运行包与工作树的资源清单不一致 {missing[:8]}")
        row["package"] = pkg
    row["files"] = files
    row["evidence"] = args.evidence
    row["fingerprint"] = hashlib.sha256(
        json.dumps(row, sort_keys=True).encode()
    ).hexdigest()


@contextmanager
def exclusive(folder: Path) -> Iterator[None]:
    folder.mkdir(exist_ok=True)
    lock = folder / "busy"
    try:
        f = lock.open("x", encoding="utf8")
    except FileExistsError:
        raise ValueError(f"另有登记在进行，稍后重试 {lock}") from None
    try:
        with f:
            f.write(str(os.getpid()))
        yield
    finally:
        lock.unlink()


def summary(row: Record) -> Record:
    return {k: v for k, v in row.items() if k not in ("files", "package")}


def report(state: Record, root: Path, scan: bool) -> Record:
    tasks = state["tasks"]
    data: Record = {
        "revision": VERSION,
        "queue": [summary(r) for r in tasks.values()],
        "desktop": state.get("desktop"),
    }
    if scan:
        # Older or inactive worktrees are hints, never permission to take ownership.
        unmanaged = []
        managed = {Path(r["tree"]) for r in tasks.values()}
        for line in git(root, "worktree", "list", "--porcelain", "-z").split("\0"):
            if not line.startswith("worktree "):
                continue
            path = Path(line[9:]).resolve()
            if path in managed:
                continue
            try:
                base = git(path, "merge-base", "HEAD", "refs/remotes/origin/main")
                changed = changes(path, base)
                if not changed:
                    continue
                overlaps = {
                    k: [
                        p
                        for p in changed
                        if any(covers(q, p) or covers(p, q) for q in row["paths"])
                    ]
                    for k, row in tasks.items()
                }
                unmanaged.append(
                    dict(
                        tree=str(path),
                        changes=len(changed),
                        overlaps={k: v for k, v in overlaps.items() if v},
                    )
                )
            except (ValueError, OSError, subprocess.TimeoutExpired) as e:
                unmanaged.append(dict(tree=str(path), error=str(e)))
        data["review"] = unmanaged
    return data


def desktop_gate(state: Record, args: argparse.Namespace, base: str) -> Record:
    action = args.action
    pin: Record = state.get("desktop", {})
    live = package.desktop()
    if action == "protect":
        require(not pin, "已有受保护的桌面或切换预约")
        require(bool(args.task.strip()), "保护对象不能为空")
        state["desktop"] = dict(task=args.task, current=live, reason=args.evidence)
    elif action == "unlock":
        require(
            bool(pin) and pin["task"] == args.task and pin["current"] == live,
            "入口或归属已变化，不能解除别人的保护",
        )
        del state["desktop"]
    else:
        row = state["tasks"][args.task]
        require(
            "package" in row and row["role"] == MAIN, "需要主控封存的联合程序和资源"
        )
        validate_bundle(row, state["tasks"], base)
        pkg = row["package"]
        dest = Path(pkg["root"])
        if action == "reserve":
            require(not pin, "已有待验收版本或切换预约")
            require(live["sha256"] == args.expected.lower(), "桌面程序已被其他版本替换")
            require(Path(live["target"]).parent != dest, "请独立封装新候选")
            state["desktop"] = dict(
                task=args.task,
                current=live,
                next=row["fingerprint"],
                reason=args.evidence,
            )
        else:
            require(
                bool(pin)
                and pin["task"] == args.task
                and pin.get("next") == row["fingerprint"],
                "没有匹配的预约",
            )
            if action == "before-switch":
                require(live == pin["current"], "桌面入口有变化，停止切换")
            else:
                exe = "Project_Raidline.exe"
                require(
                    Path(live["target"]) == dest / exe
                    and Path(live["workingDirectory"]) == dest
                    and live["sha256"] == pkg["files"][exe]
                    and live["arguments"] == "--test-profile " + pkg["profile"],
                    "实际入口、工作目录、运行包或独立档不符",
                )
                state["desktop"] = dict(
                    task=args.task, current=live, previous=pin["current"]
                )
    return {"action": action, "observed": live, "owner": args.task}


def execute(state: Record, args: argparse.Namespace, root: Path) -> Record:
    owner = role()
    require(owner != "planner", "策划只能读取 status")
    tasks = state["tasks"]
    task = args.task
    op = args.action
    if op in ("reserve", "protect", "unlock", "before-switch", "after-switch"):
        require(owner == MAIN, "只有主控可管理验收入口")
        base = baseline(root) if op not in ("protect", "unlock") else ""
        return desktop_gate(state, args, base)
    if op == "start":
        tasks[task] = begin(args, root, owner, tasks, baseline(root))
    else:
        row = tasks[task]
        require(owner in (MAIN, row["role"]), "无权操作其他线程的任务")
        if op == "leave":
            require(
                not any(task in t["include"] for t in tasks.values()),
                "已有联合任务引用，须先完成该联合任务",
            )
            require(state.get("desktop", {}).get("task") != task, "桌面仍有保护")
            del tasks[task]
            return {"removed": task, "reason": args.evidence}
        if op == "queue":
            require(
                owner == row["role"] and Path(row["tree"]) == root,
                "只能在本任务工作树交接",
            )
        files = validate_bundle(row, tasks, baseline(root))
        if op == "queue":
            freeze(row, files, args)
        if op == "check":
            return {
                "checked": summary(row),
                "files": len(files),
                "frozen": "files" in row,
            }
    return summary(tasks[task])


def load_state(path: Path) -> Record:
    if not path.exists():
        return {"revision": VERSION, "tasks": {}}
    state: Record = json.loads(path.read_text("utf8"))
    require(
        state["revision"] == VERSION and isinstance(state["tasks"], dict),
        "队列格式不兼容",
    )
    return state


def run(args: argparse.Namespace) -> Record:
    root = Path(git(Path.cwd(), "rev-parse", "--show-toplevel")).resolve()
    common = Path(git(root, "rev-parse", "--path-format=absolute", "--git-common-dir"))
    folder = common / "raidline-integration-v1"
    db = folder / "queue.json"
    if args.action == "status":
        return report(load_state(db), root, args.scan)
    if args.action in ("check", "before-switch"):
        original = load_state(db)
        result = execute(original, args, root)
        require(
            not (folder / "busy").exists() and original == load_state(db),
            "检查期间队列变化，稍后重查",
        )
        return result
    with exclusive(folder):
        state = load_state(db)
        result = execute(state, args, root)
        temp = db.with_suffix(".tmp")
        temp.write_text(
            json.dumps(state, ensure_ascii=False, indent=2), encoding="utf8"
        )
        temp.replace(db)
        return result


def cli() -> int:
    if os.name == "nt":
        for stream in (sys.stdout, sys.stderr):
            if hasattr(stream, "reconfigure"):
                stream.reconfigure(encoding="utf8")
    parser = argparse.ArgumentParser(description="五线程协作检查，不改源码或桌面")
    actions = parser.add_subparsers(dest="action", required=True)
    actions.add_parser("status").add_argument("--scan", action="store_true")
    for op in (
        "start",
        "queue",
        "check",
        "leave",
        "protect",
        "unlock",
        "reserve",
        "before-switch",
        "after-switch",
    ):
        sub = actions.add_parser(op)
        sub.add_argument("task")
        if op == "start":
            sub.add_argument("--version", required=True)
            sub.add_argument("--owns", nargs="+", required=True)
            sub.add_argument("--include", action="append", default=[])
            sub.add_argument("--requires", action="append", default=[])
        if op == "queue":
            sub.add_argument("--package")
            sub.add_argument("--profile")
        if op == "reserve":
            sub.add_argument("--expected", required=True)
        if op in ("queue", "leave", "protect", "unlock", "reserve"):
            sub.add_argument("--evidence", required=True)
    args = parser.parse_args()
    try:
        if hasattr(args, "evidence"):
            require(bool(args.evidence.strip()), "须说明任务证据或交接原因")
        print(json.dumps(run(args), ensure_ascii=False, indent=2))
        return 0
    except (ValueError, OSError, KeyError, TypeError, subprocess.TimeoutExpired) as e:
        print(f"检查未通过：{e}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(cli())
