"""Detect drift in the shipped worktree, without requiring local paths or agents."""

import re
import tomllib
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class Guidance(unittest.TestCase):
    def test_route_and_roles(self) -> None:
        doc = ROOT / "doc/coordination"
        roles = (doc / "THREADS.md").read_text("utf8")
        ids = re.findall(r"\x60([0-9a-f-]{36})\x60", roles)
        self.assertEqual(len(set(ids)), 7)
        owners = re.findall(r"\|\s*\[([\w-]+)\]\(roles/", roles)
        self.assertEqual(len(set(owners)), 5)
        for role in owners:
            self.assertTrue((doc / "roles" / (role + ".md")).is_file())
        for name in ("raidline_candidate", "raidline_integration"):
            self.assertTrue((ROOT / "tools" / (name + ".py")).is_file())

    def test_consistent_guidance(self) -> None:
        skills = list(ROOT.glob(".agents/skills/raidline-*/SKILL.md"))
        self.assertGreaterEqual(len(skills), 6)
        pages = [
            ROOT / "AGENTS.md",
            ROOT / "doc/exec-plans/PLANS.md",
            ROOT / "doc/coordination/THREADS.md",
            ROOT / "doc/coordination/INTEGRATION.md",
            *ROOT.glob("doc/coordination/roles/*.md"),
            *skills,
        ]
        for path in ROOT.glob(".codex/agents/raidline-*.toml"):
            tomllib.loads(path.read_text("utf8"))
            pages.append(path)
        for page in pages:
            text = page.read_text("utf8")
            with self.subTest(path=str(page)):
                self.assertNotRegex(
                    text,
                    r"(?i)RL-COLLAB-20261011|three threads|每项用户 Bug|每个用户 Bug|"
                    r"every (?:new )?user(?:-reported)? bug",
                )
                for link in re.findall(r"\]\(([^)]+)\)", text):
                    target = link.partition("#")[0]
                    if target and "://" not in target:
                        self.assertTrue((page.parent / target).is_file(), target)
