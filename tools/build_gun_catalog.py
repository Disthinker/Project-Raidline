"""Compile the approved native layers and mount matrix into content + display data."""

import copy
import hashlib
import json
import re
import sys
from collections.abc import Iterable
from pathlib import Path
from typing import Any, TypeVar

T = TypeVar("T")
Record = dict[str, Any]


def read(p: Path) -> Record:
    data = json.loads(p.read_bytes())
    if not isinstance(data, dict):
        raise ValueError(f"Expected an object in {p}")
    return data


root = Path("assets/gunsmith/native39")
guns = read(root / "index.json")["guns"]
plan = read(root / "plan.json")
paths = read(root / "paths.json")
core = Path("assets/content/v1/core.json")
# Retain authored whitespace in unrelated records and mutation-test anchors.
text = Path(sys.argv[1]).read_text(encoding="utf-8")
c = json.loads(text)
assert not any(x.get("native39") for x in c["items"]), (
    "Supply the pre-expansion core.json"
)
c["items"] = [i for i in c["items"] if not i.get("native39")]
it = {x["id"]: x for x in c["items"]}
original = copy.deepcopy(it)
c["calibers"] = [k for k in c["calibers"] if not k.get("native39")]
out: dict[str, Record] = {}


def clone(proto: str, id: str, name: str, icon: str, world: str, price: int) -> Record:
    x: Record = copy.deepcopy(original["item." + proto])
    for k in ("legacy_id", "compatible_magazines", "compatibility_only"):
        x.pop(k, None)
    x.update(
        id=id,
        display_name=name,
        native39=True,
        inventory_texture=icon,
        world_texture=world,
        market_buy_price=price,
        market_recycle_price=max(1, price // 4),
        visual_assets_published=True,
    )
    it[id] = x
    c["items"].append(x)
    return x


def wid(g: str) -> str:
    return "item.weapon." + g.lower()


def native(p: str) -> str:
    return "gunsmith/native39/" + p


am = {}
for key, label, models in [
    ("9mm", "9x19", "G17:17 G18:17 MP5:30 UZI:25 93R:18"),
    ("45acp", ".45 ACP", "M1911:7 VECTOR:25 THOMPSON:30"),
    ("357", ".357", "REV357:6"),
    ("50ae", ".50 AE", "DESERT_EAGLE:7"),
    ("57", "5.7×28", "P90:50"),
    ("12g", "12 GA", "M870:5 M1014:5 S12K:5 SHOTGUN725:2"),
    ("556", "5.56×45", "M4A1:30 CAR15:30 M16A4:30 K416:30 AUG:30 MINI14:30 M249:100"),
    ("545", "5.45×39", "AK12:30 AKS74U:30"),
    ("58", "5.8×42", "QBZ95:30 QJB201:100"),
    ("762x39", "7.62×39", "AKM:30 SKS:10"),
    ("762", "7.62×51", "SCARH:20 M14:20 SR25:20 M700:5 R93:5"),
    ("762x54r", "7.62×54R", "SVD:10 SV98:10 PKM:100"),
    ("9x39", "9×39", "VSS:10"),
    ("338", ".338", "AWM:5"),
    ("127", "12.7×99", "M82:10"),
]:
    old = {"9mm": "9mm_basic", "545": "5_45x39_standard", "762": "7_62x51_standard"}
    aid = "item.ammunition." + old.get(key, key + "_standard")
    if aid not in it:
        cal = "caliber." + key
        c["calibers"].append(dict(id=cal, display_name=label, native39=True))
        sample = (
            "9mm_basic"
            if key in ("45acp", "357", "50ae", "57")
            else (
                "7_62x51_standard"
                if key in ("338", "127", "762x54r", "12g", "762x39")
                else "5_45x39_standard"
            )
        )
        base = "ammunition." + sample
        x = clone(
            base,
            aid,
            label + " 标准弹",
            "items/town_economy_v1/inventory_r4/item." + base + ".png",
            "items/town_economy_v1/inventory_r4/item." + base + ".png",
            3 if key not in ("338", "127") else 6,
        )
        x["ammunition_use"]["caliber"] = cal
    for pair in models.split():
        model, num = pair.split(":")
        am[model] = (aid, int(num))
classes = dict(
    zip(
        ["手枪", "冲锋枪", "霰弹枪", "步枪", "射手步枪", "狙击步枪", "轻机枪"],
        ["g17", "mp5", "s12k", "m4a1", "m14", "awm", "pkm"],
    )
)
fixed = ["REV357", "M870", "M1014", "SHOTGUN725", "SKS"]
manual = ["M870", "M700", "AWM", "SV98", "R93"]
rules = {(r[0], r[-1].split("/")[-1], r[2]): r for r in plan["4"]}
info = {x[0]: x for x in plan["3"]}
trans = {
    "under": "grip",
    "receiver": "special",
    "grip": "rear_grip",
    "tactical_r": "aux_light",
    "tactical_l": "light",
    "前握把": "grip",
    "枪口": "muzzle",
    "瞄具": "optic",
    "后握把": "rear_grip",
    "枪托": "stock",
    "护木": "handguard",
    "枪管": "barrel",
    "弹匣": "feed",
}


def decode(s: str) -> tuple[str, str, str]:
    left, key = s.split("|")
    pos = left.split("/")[-1] if "/" in left else key.split("/")[0]
    slot = trans.get(pos, pos)
    if pos == "功能性配件":
        slot = (
            "laser"
            if "激光" in key
            else "tactical"
            if "脚架" in key
            else "magazine"
            if "弹袋" in key
            else "light"
        )
    return key, slot, pos


def part(key: str, slot: str) -> str:
    slug = key.lower() if key in info else hashlib.sha256(key.encode()).hexdigest()[:14]
    return "item.component.native_" + slug + ("_r" if slot == "aux_light" else "")


def cap(key: str) -> int:
    if key in info:
        return int(info[key][-1])
    m = re.search(r"(\d+)发", key)
    return int(m[1]) if m else 200


def selection(r: Record) -> list[tuple[str, str, str]]:
    return [decode(x) for x in r["selection"]]


def name(key: str) -> str:
    return info[key][1] if key in info else Path(key).stem


def magid(key: str, g: str) -> str:
    base = {"F_MAG_G9": "G17", "F_MAG_AR556": "M4A1", "F_MAG_AK545": "AK12"}
    group = next((v for k, v in base.items() if key.startswith(k)), g)
    return "item.magazine." + group.lower() + "_" + str(cap(key))


def ident(key: str, slot: str, g: str) -> str:
    return magid(key, g) if slot == "feed" else part(key, slot)


def primary(g: str) -> str:
    return "item.magazine." + g.lower() + "_" + str(am[g][1])


def order(data: list[list[str]]) -> list[list[str]]:
    return [[k, p[4:-4]] for k, p in data]


def unique(seq: Iterable[T]) -> list[T]:
    return list(dict.fromkeys(seq))


def magazine(mid: str, aid: str, count: int, key: str, title: str) -> None:
    if mid in it:
        assert it[mid]["caliber"] == it[aid]["ammunition_use"]["caliber"], mid
        return
    path = native(paths[key])
    x = clone("magazine.9mm_15_pistol", mid, title, path, path, 15 + count)
    x.update(
        caliber=it[aid]["ammunition_use"]["caliber"],
        compatible_ammunition=aid,
        magazine_capacity=count,
    )


def mount(key: str, slot: str, pos: str, g: str, parents: list[str]) -> None:
    pid = part(key, slot)
    if pid not in it:
        path = native(paths[key])
        title = name(key)
        x = clone(
            "component.m14_tactical_frame",
            pid,
            title + (" · B" if slot == "aux_light" else ""),
            path,
            path,
            {"optic": 155, "special": 180, "barrel": 160, "muzzle": 105}.get(slot, 82),
        )
        w: Record
        w = x["weapon_component"] = {"mounts": []}
        if slot in ("light", "aux_light", "laser"):
            w["requires_light_mount"] = True
            x["weapon_light"] = original["item.component.laser_indicator"][
                "weapon_light"
            ]
        if slot == "optic":
            w.update(
                optic_mode="high"
                if re.search("4倍|6倍|8倍|狙击|高倍|LPVO|远距", title)
                else "low",
                accuracy=4,
                handling_speed=-2,
            )
        elif slot == "muzzle":
            w.update(recoil_control=5, ergonomics=-2)
            if "抑制" in title or "消音" in title:
                w["acoustics"] = original["item.component.suppressor_5_45"][
                    "weapon_component"
                ]["acoustics"]
        elif slot in ("rear_grip", "grip", "stock", "tactical"):
            w.update(
                recoil_control=4 if "控" in title else 2,
                stability=4 if slot == "stock" or "支撑" in title else 2,
                ergonomics=4 if "舒适" in title or "灵活" in title else 1,
            )
        elif slot == "barrel":
            if key in ("F_AR_BARREL_INT", "X_MP5_INTEGRAL"):
                w["acoustics"] = original["item.component.suppressor_5_45"][
                    "weapon_component"
                ]["acoustics"]
            short = "短" in title
            w.update(
                effective_range=-40 if short else 55, handling_speed=5 if short else -3
            )
        elif slot in ("handguard", "special"):
            w.update(stability=3, provides_light_mount=True)
    mounts = it[pid]["weapon_component"]["mounts"]
    if any(m["weapon"] == wid(g) for m in mounts):
        return
    m: Record = {"weapon": wid(g), "slot": slot}
    mounts.append(m)
    rule = rules.get((g, pos, key))
    if g == "M870" and key.startswith("U_RG_"):
        m["requires_all"] = [part("X_M870_HG", "")]
    if rule:
        deps = rule[5].splitlines()
        if "DEFAULT" not in deps:
            if len(deps) == 1:
                m["requires_all"] = [part(deps[0], "")]
            else:
                out[wid(g)]["any"][pid] = [part(k, "") for k in deps]
        if rule[6] != "无":
            m["excludes"] = [part(k, "") for k in rule[6].splitlines()]
    elif parents:
        m["requires_all"] = parents


for gun in guns:
    g = gun["id"]
    id = wid(g)
    group = gun["group"]
    aid, count = am[g]
    data: Record
    data = out[id] = dict(rows={}, hosts=[], any={}, feeds=[], aliases={}, bundles=[])
    if id not in it:
        w = clone(
            "weapon." + classes[group],
            id,
            gun["name"],
            native("inventory/" + g + ".png"),
            native("world/" + g + ".png"),
            {
                "手枪": 210,
                "冲锋枪": 420,
                "步枪": 640,
                "霰弹枪": 460,
                "射手步枪": 810,
                "狙击步枪": 960,
                "轻机枪": 1120,
            }[group],
        )
        use = w["weapon_use"]
        modes = ["semi_automatic"]
        if group == "轻机枪":
            modes = ["automatic"]
        elif g in ("93R", "M16A4"):
            modes += ["three_round_burst"]
        elif group in ("冲锋枪", "步枪") or g in ("G18", "VSS"):
            modes += ["automatic"]
        use.update(
            supported_fire_modes=modes,
            default_fire_mode=modes[-1] if "automatic" in modes else modes[0],
            automatic_fire="automatic" in modes,
            burst_shot_count=3 if "three_round_burst" in modes else 0,
        )
        if g in ("REV357", "DESERT_EAGLE"):
            use.update(base_damage=8, shot_interval_seconds=0.38, recoil_control=36)
        if g == "G18":
            use.update(shot_interval_seconds=0.078, recoil_control=40)
        if g == "M82":
            use.update(base_damage=22, shot_interval_seconds=0.65)
    w = it[id]
    if g in fixed:
        w["weapon_use"]["fixed_capacity"] = count
    if g in manual:
        w["weapon_use"]["manual_cycle"] = True
    if group == "霰弹枪":
        w["weapon_use"].update(pellet_count=8, pellet_spread=5.0)
    mags = []
    title: dict[str, str] = {}
    for r in gun["rows"]:
        if r["type"] == "sample":
            continue
        selected = selection(r)
        ids = [ident(k, s, g) for k, s, p in selected]
        # Cross-platform display studies do not license mixed ammunition.
        if any(
            s == "feed"
            and "/" in k
            and not (
                (k.startswith("弹匣/93R") and g == "93R")
                or (k.startswith("弹匣/G系") and g in ("G17", "G18"))
                or (k.startswith("弹匣/UZI") and g == "UZI")
                or (k.startswith("弹匣/Vector") and g == "VECTOR")
                or (k.startswith("弹匣/R93") and g == "R93")
                or (
                    k.startswith("弹匣/AR") and g in ("M4A1", "M16A4", "K416", "MINI14")
                )
                or (k.startswith("弹匣/AKS") and g in ("AK12", "AKS74U"))
                or (k.startswith("弹匣/PSG") and g == "SR25")
                or k.startswith("弹匣/" + g)
            )
            for k, s, p in selected
        ):
            continue
        if r["type"] == "single":
            title.setdefault(r["title"], ids[-1])
            k, s, p = selected[-1]
            if s == "feed":
                mid = ids[-1]
                magazine(mid, aid, cap(k), k, name(k))
                mags.append(mid)
            else:
                mount(k, s, p, g, ids[:-1])
        if r["type"] == "multi":
            data["bundles"].append(ids)
        combo = " ".join(sorted(ids))
        data["rows"][combo] = order(r["order"])
    for h in gun["hosts"]:
        owner = title.get(h["title"], "")
        assert owner or h["title"] == "原配"
        opts = [[title[o["title"]], o["k"], o["f"][4:-4]] for o in h["options"]]
        data["hosts"].append(
            [owner, order(h["order"]), opts, [a[:2] for a in h["conflicts"]]]
        )
    if g not in fixed:
        standard = next((m for m in mags if it[m]["magazine_capacity"] == count), None)
        if not standard:
            standard = primary(g)
            key = (
                next(k for k in paths if k.endswith("R93 15发弹匣.png"))
                if g == "R93"
                else "F_MAG_AR556_30"
            )
            magazine(
                standard, aid, count, key, gun["name"] + " " + str(count) + "发标准弹匣"
            )
            print("standard variant", g, key)
        data["feeds"] = unique([standard] + mags)
        previous = original.get(id, {}).get("compatible_magazine")
        if g in ("G17", "MP5"):
            standard = previous
        w.update(
            compatible_ammunition=aid,
            compatible_magazine=standard,
            compatible_magazines=unique(
                [m for m in mags + [previous] if m and m != standard and m in it]
            ),
        )
    else:
        w["compatible_ammunition"] = aid
        for field in ("compatible_magazine", "compatible_magazines"):
            w.pop(field, None)
    for alias, label in dict(
        panoramic_red_dot="全景红点瞄准镜",
        stock_416_light="416轻型枪托",
        m14_tactical_frame="M14先进枪身系统",
    ).items():
        if label in title:
            data["aliases"]["item.component." + alias] = title[label]
for k, x in it.items():
    for m in x.get("weapon_component", {}).get("mounts", []):
        for r in m.get("requires_all", []) + m.get("excludes", []):
            assert r in it, (k, r)
for k, x in it.items():
    if "weapon_use" in x and not x["weapon_use"].get("fixed_capacity"):
        assert x.get("compatible_magazine") in it, k
used = set(c["published_resources"])
for i in it.values():
    if i.get("native39"):
        used.update([i["inventory_texture"], i["world_texture"]])
c["published_resources"] = unique(
    c["published_resources"] + sorted(used - set(c["published_resources"]))
)


# Preserve existing map, loot, ammo and save-contract literals.
def write_array(text: str, key: str, array: list[Any]) -> str:
    i = text.index("[", text.index('  "' + key + '":')) + 1
    first = i
    parts = []
    for obj in array:
        match = re.match(r"[\s,]*", text[i:])
        assert match is not None
        start = i + match.end()
        if text[start] != "]":
            old, end = json.JSONDecoder().raw_decode(text, start)
            parts.append(
                text[start:end] if old == obj else json.dumps(obj, ensure_ascii=False)
            )
            i = end
        else:
            parts.append(json.dumps(obj, ensure_ascii=False))
    assert text[i:].lstrip()[0] == "]"
    return text[:first] + "\n    " + ",\n    ".join(parts) + text[i:]


for section in ("items", "published_resources", "calibers"):
    text = write_array(text, section, c[section])
assert json.loads(text) == c
core.write_text(text, encoding="utf-8", newline="\n")
Path("src/native_weapon_data.inc").write_text(
    "".join('"' + item + '",\n' for item in sorted(set(it) - set(original))),
    encoding="ascii",
    newline="\n",
)
payload = json.dumps({"guns": out}, separators=(",", ":"))
Path("src/gun_catalog_data.inc").write_text(
    "// Generated by tools/build_gun_catalog.py\n"
    + "".join(
        'R"G39(' + payload[i : i + 7000] + ')G39",\n'
        for i in range(0, len(payload), 7000)
    ),
    encoding="ascii",
    newline="\n",
)
print(
    len(c["items"]),
    len(c["calibers"]),
    len(payload),
    len([v for v in it.values() if v.get("native39") and "weapon_component" in v]),
)
