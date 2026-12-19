"""Guard the App test helpers that detach externally owned SDL renderers."""

import re
import unittest
from pathlib import Path


def partial_cleanup(src: str) -> bool:
    code = re.sub(r"//[^\n]*|/\*.*?\*/", "", src, flags=re.S)
    for match in re.finditer(r"\bdetach\s*\(\s*App\s*&\s*(\w+)\s*\)\s*\{", code):
        name = match[1]
        body = code[match.end() :]
        depth = 1
        for i, c in enumerate(body):
            depth += (c == "{") - (c == "}")
            if not depth:
                body = body[:i]
                break
        reset = re.search(rf"\b{name}\.renderer_\s*=\s*nullptr", body)
        if reset and not re.search(
            rf"\b{name}\.releaseRenderResources\(\);", body[: reset.start()]
        ):
            return True
    return False


class RendererLifetime(unittest.TestCase):
    def test_shared_raid_and_base_teardown(self) -> None:
        for file in (Path(__file__).resolve().parents[1] / "tests").glob("*.cpp"):
            src = file.read_text("utf-8")
            if re.search(
                r"\.(?:renderRaidScreen|renderBaseWorld|renderBaseScreen|render)\s*\(",
                src,
            ):
                self.assertFalse(partial_cleanup(src), file.name)

    def test_partial_detach(self) -> None:
        old = (
            "void detach(App &a){a.uiTextRenderer_.shutdown();"
            "/*a.releaseRenderResources();*/a.renderer_=nullptr;}"
        )
        self.assertTrue(partial_cleanup(old))
        self.assertFalse(
            partial_cleanup(
                old.replace("uiTextRenderer_.shutdown", "releaseRenderResources")
            )
        )
