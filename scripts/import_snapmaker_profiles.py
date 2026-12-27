#!/usr/bin/env python3
"""
Import the Snapmaker U1 presets OrcaSlicer does not have from Snapmaker's own profile repository.

    git clone https://github.com/Snapmaker/snapmaker-profiles.git /tmp/snapmaker-profiles
    python3 scripts/import_snapmaker_profiles.py --source /tmp/snapmaker-profiles
    python3 scripts/orca_profile_tool.py normalize    --vendor Snapmaker
    python3 scripts/orca_profile_tool.py update-index --vendor Snapmaker
    python3 scripts/orca_profile_tool.py generate-id  --vendor Snapmaker
    python3 scripts/orca_profile_tool.py check        --vendor Snapmaker

What it does:
  * A preset OrcaSlicer already ships keeps OrcaSlicer's values, because the shared U1 presets are tuned
    upstream as well and several have High Flow values Snapmaker's lack. The exception is the bed temperature of
    the "Generic PLA" ones: OrcaSlicer has one value for every printer, 55 C, and Snapmaker's for the U1 is 65 C.
  * A filament counts as present when OrcaSlicer has a preset of the same product for the same nozzle,
    whatever its suffix: "Snapmaker PLA Matte @U1" covers "Snapmaker PLA Matte @U1 0.4 nozzle".
  * Process presets keep Snapmaker's exact names, so a project saved in Snapmaker Orca finds its preset.
  * Bed temperatures above the U1's 100 C are lowered to it.
  * Each preset is written against the OrcaSlicer base of the same name and holds only the values that
    differ from it. Settings OrcaSlicer has no option for are dropped, and listed at the end.

A preset this script wrote earlier is refreshed, so it can be run again for every Snapmaker release. The
written names are kept in scripts/snapmaker_imported_presets.json.

The profile values are Snapmaker's, Copyright (C) Snapmaker, AGPL-3.0.
"""

import argparse
import collections
import json
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import orca_profile_tool  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
PROFILES = ROOT / "resources" / "profiles"
MANIFEST = ROOT / "scripts" / "snapmaker_imported_presets.json"

# Identity and bookkeeping keys: written here or minted by orca_profile_tool.py, never copied.
IDENTITY = {
    "type", "name", "inherits", "from", "setting_id", "filament_id", "instantiation", "version", "include",
    "renamed_from", "url", "is_custom_defined", "filament_settings_id", "print_settings_id", "printer_settings_id",
    "compatible_prints", "compatible_prints_condition", "compatible_printers_condition", "compatible_printers",
}
META = {"description"}

# The U1's bed stops at 100 C, and a print that asks for more fails with an error (OrcaSlicer #15483).
BED_LIMIT = 100
BED_TEMPERATURE = re.compile(r"_plate_temp(_initial_layer)?$")

# The presets OrcaSlicer ships that take Snapmaker's bed temperature, and the plates the U1 has.
SHARED_BED = re.compile(r"^Generic PLA\b.* @U1 ")
SHARED_BED_KEYS = [f"{plate}_plate_temp{layer}" for plate in ("hot", "textured") for layer in ("", "_initial_layer")]

# Snapmaker writes a setting as [standard, high flow]. OrcaSlicer names the two in a variant list, once for a
# filament and once per toolhead for a process.
VARIANTS = ["Direct Drive Standard", "Direct Drive High Flow"]
TOOLHEADS = 4
VARIANT_LAYOUT = {
    "filament": {"filament_extruder_variant": VARIANTS},
    "process": {"print_extruder_id": [str(t + 1) for t in range(TOOLHEADS) for _ in VARIANTS],
                "print_extruder_variant": VARIANTS * TOOLHEADS},
}


def read_json(path):
    with open(path, encoding="utf-8-sig") as f:
        return json.load(f)


def known_options():
    source = (ROOT / "src" / "libslic3r" / "PrintConfig.cpp").read_text(encoding="utf-8")
    keys = set(re.findall(r'(?:this->)?add(?:_nullable)?\(\s*"([A-Za-z0-9_]+)"', source))
    # Per-filament overrides of extruder options are registered in a loop, from this list.
    block = re.search(r"filament_extruder_override_keys\s*=\s*\{(.*?)\}", source, re.S)
    if block:
        keys |= set(re.findall(r'"([A-Za-z0-9_]+)"', block.group(1)))
    for match in re.finditer(r'"((?:filament_)(?:retract|z_hop|wipe|deretract|long_retract)[A-Za-z0-9_]*)"', source):
        keys.add(match.group(1))
    for name in ("retraction_length", "z_hop", "z_hop_types", "retract_lift_above", "retract_lift_below",
                 "retract_lift_enforce", "retraction_speed", "deretraction_speed", "retract_restart_extra",
                 "retraction_minimum_travel", "retract_when_changing_layer", "wipe", "wipe_distance",
                 "retract_before_wipe", "long_retractions_when_cut", "retraction_distances_when_cut"):
        if name in keys:
            keys.add("filament_" + name)
    return keys


class Tree:
    """One vendor's presets, with inheritance resolved inside that vendor first and then in the library."""

    def __init__(self, root, library=None):
        self.library = library
        self.presets = {}
        for kind in ("machine", "process", "filament"):
            for path in sorted((root / kind).rglob("*.json")):
                data = read_json(path)
                if "name" in data:
                    self.presets[(kind, data["name"])] = data

    def resolve(self, kind, name, seen=()):
        data = self.presets.get((kind, name))
        if data is None:
            return self.library.resolve(kind, name) if self.library else {}
        if name in seen:
            raise ValueError(f"inheritance loop at {name}")
        out = {}
        if data.get("inherits"):
            out.update(self.resolve(kind, data["inherits"], seen + (name,)))
        includes = data.get("include", [])
        for include in includes if isinstance(includes, list) else [includes]:
            out.update(self.resolve(kind, include, seen + (name,)))
        out.update(data)
        return out

    def chain(self, kind, name):
        while name:
            yield name
            data = self.presets.get((kind, name))
            if data is None:
                return
            name = data.get("inherits")

    def instantiated(self, kind):
        return [n for (k, n), d in self.presets.items() if k == kind and d.get("instantiation") == "true"]


def as_list(value):
    return [str(v) for v in value] if isinstance(value, list) else [str(value)]


def equal(a, b):
    a, b = as_list(a), as_list(b)
    if len(a) != len(b):
        # An array of one repeated value is the same setting at any width.
        return len(set(a)) == 1 and set(a) == set(b)
    return a == b


def variant_values(value, copies):
    """[standard, high flow] for every toolhead; one value is used for both flow types."""
    pair = as_list(value)
    return (pair if len(pair) == 2 else pair[:1] * 2) * copies


def has_high_flow(kind, full):
    # Every U1 process OrcaSlicer ships carries both flow types, so a High Flow hotend is never without a value.
    # A filament has them only when Snapmaker lists it for the High Flow hotend.
    if kind == "process":
        return True
    return "high_flow" in as_list(full.get("filament_flow_support", ""))


def capped(value):
    values = [str(BED_LIMIT) if v != "nil" and float(v) > BED_LIMIT else v for v in as_list(value)]
    return values if isinstance(value, list) else values[0]


def product(name):
    return name.split("@")[0].strip()


def follow_bed_temperatures(orca, theirs, dry_run):
    """Give the shared presets of SHARED_BED Snapmaker's bed temperatures. Returns the names changed."""
    changed = []
    for kind, name in sorted(orca.presets):
        if kind != "filament" or not SHARED_BED.search(name) or (kind, name) not in theirs.presets:
            continue
        full, ours = theirs.resolve(kind, name), orca.resolve(kind, name)
        values = {k: capped(full[k]) for k in SHARED_BED_KEYS if k in full and not equal(capped(full[k]), ours.get(k))}
        if not values:
            continue
        changed.append(name)
        if not dry_run:
            path = PROFILES / "Snapmaker" / kind / f"{name}.json"
            path.write_text(json.dumps({**read_json(path), **values}, indent="\t", ensure_ascii=False) + "\n",
                            encoding="utf-8")
    return changed


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--source", required=True, type=Path, help="a clone of Snapmaker/snapmaker-profiles")
    parser.add_argument("--dry-run", action="store_true", help="report what would be written and write nothing")
    args = parser.parse_args()

    source_root = args.source / "Snapmaker"
    if not source_root.is_dir():
        sys.exit(f"{source_root} not found: --source must be a clone of Snapmaker/snapmaker-profiles")

    known = known_options()
    variant_options = {kind: orca_profile_tool._variant_scheme()[kind][1] for kind in VARIANT_LAYOUT}
    library = Tree(PROFILES / "OrcaFilamentLibrary")
    orca = Tree(PROFILES / "Snapmaker", library)
    theirs = Tree(source_root)
    imported = set(read_json(MANIFEST)["presets"]) if MANIFEST.exists() else set()
    for key in [k for k in orca.presets if k[1] in imported]:
        del orca.presets[key]

    printers = {n for n in orca.instantiated("machine") if n.startswith("Snapmaker U1 (")}
    covered = set()
    for name in orca.instantiated("filament"):
        for printer in orca.resolve("filament", name).get("compatible_printers", []):
            covered.add((product(name), printer))

    dropped = collections.Counter()
    written, skipped = [], []
    for kind in ("process", "filament"):
        for name in sorted(theirs.instantiated(kind)):
            full = theirs.resolve(kind, name)
            targets = [p for p in full.get("compatible_printers", []) if p in printers]
            if "U1" not in name or not targets:
                continue
            if (kind, name) in orca.presets:
                skipped.append(name)
                continue
            if kind == "filament":
                targets = [p for p in targets if (product(name), p) not in covered]
                if not targets:
                    skipped.append(name)
                    continue

            base = next((n for n in list(theirs.chain(kind, name))[1:] if (kind, n) in orca.presets
                         and orca.presets[(kind, n)].get("instantiation") != "true"), None)
            if base is None:
                sys.exit(f"{name}: no base preset in common with OrcaSlicer")
            inherited = orca.resolve(kind, base)

            preset = {"type": kind, "name": name, "inherits": base, "from": "system", "instantiation": "true"}
            if full.get("description"):
                preset["description"] = full["description"]
            preset["compatible_printers"] = targets
            variant_keys = variant_options[kind] if has_high_flow(kind, full) else {}
            if variant_keys:
                preset.update(VARIANT_LAYOUT[kind])
            for key, value in sorted(full.items()):
                if key in IDENTITY or key in META or key in VARIANT_LAYOUT[kind]:
                    continue
                if key not in known:
                    dropped[key] += 1
                    continue
                if BED_TEMPERATURE.search(key) and capped(value) != value:
                    print(f"{name}: {key} lowered to {BED_LIMIT} from {as_list(value)}")
                    value = capped(value)
                if variant_keys.get(key) == 1:
                    # Written even when inherited: the base holds a single value, too few for this layout.
                    preset[key] = variant_values(value, TOOLHEADS if kind == "process" else 1)
                elif key not in inherited or not equal(value, inherited[key]):
                    preset[key] = value
            written.append(name)
            if not args.dry_run:
                path = PROFILES / "Snapmaker" / kind / f"{name}.json"
                path.write_text(json.dumps(preset, indent=4, ensure_ascii=False) + "\n", encoding="utf-8")

    if not args.dry_run:
        version = read_json(args.source / "Snapmaker.json").get("version", "")
        MANIFEST.write_text(json.dumps({"source": "https://github.com/Snapmaker/snapmaker-profiles",
                                        "version": version, "presets": sorted(written)}, indent=4) + "\n",
                            encoding="utf-8")

    beds = follow_bed_temperatures(orca, theirs, args.dry_run)
    print(f"{len(beds)} presets of OrcaSlicer {'would take' if args.dry_run else 'took'} Snapmaker's bed temperature")
    print(f"{'would write' if args.dry_run else 'wrote'} {len(written)} presets, "
          f"{len(skipped)} already in OrcaSlicer")
    for name in written:
        print("  +", name)
    if dropped:
        print("settings OrcaSlicer has no option for (dropped):")
        for key, count in dropped.most_common():
            print(f"  {count:4d} {key}")


if __name__ == "__main__":
    main()
