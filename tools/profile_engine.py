#!/usr/bin/env python3
"""Read-only deterministic hardware profile and component-set resolver."""
from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_PROFILES = ROOT / "data/hardware-profiles/index.json"
DEFAULT_CATALOGUE = ROOT / "data/components/catalog.json"
IDENTIFIER = re.compile(r"^[a-z0-9][a-z0-9._-]{1,127}$")
VERSION = re.compile(r"^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$")
SHA256 = re.compile(r"^[0-9a-fA-F]{64}$")
PCI_ID = re.compile(r"^[0-9a-fA-F]{4}$")


class ProfileError(ValueError):
    """Input is invalid, ambiguous or unsafe to resolve."""


def require(condition: bool, message: str) -> None:
    if not condition:
        raise ProfileError(message)


def obj(value: Any, name: str) -> dict[str, Any]:
    require(isinstance(value, dict), f"{name} must be an object")
    return value


def arr(value: Any, name: str) -> list[Any]:
    require(isinstance(value, list), f"{name} must be an array")
    return value


def identifier(value: Any, name: str) -> str:
    require(isinstance(value, str) and IDENTIFIER.fullmatch(value) is not None,
            f"{name} must be a lowercase stable identifier")
    return value


def version(value: Any, name: str) -> str:
    require(isinstance(value, str) and VERSION.fullmatch(value) is not None,
            f"{name} must be a pinned major.minor.patch version")
    return value


def text_value(value: Any, name: str) -> str:
    require(isinstance(value, str) and bool(value.strip()), f"{name} must be non-empty text")
    return value.strip()


def norm(value: Any) -> Any:
    return value.strip().casefold() if isinstance(value, str) else value


def component_ref(value: Any, name: str) -> tuple[str, str]:
    ref = obj(value, name)
    require(set(ref) == {"id", "version"}, f"{name} must contain only id and version")
    return identifier(ref["id"], name + ".id"), version(ref["version"], name + ".version")


def validate_profiles(document: Any) -> dict[str, dict[str, Any]]:
    root = obj(document, "profile index")
    require(set(root) == {"schema_version", "profiles"}, "profile index has unknown fields")
    require(root["schema_version"] == 1, "unsupported profile schema version")
    found: dict[str, dict[str, Any]] = {}
    fallback_count = 0
    scalar_fields = {
        "system": {"manufacturer", "product_name", "sku"},
        "baseboard": {"manufacturer", "product_name", "version"},
        "firmware": {"kind", "architecture"},
        "cpu": {"vendor", "family", "model", "stepping"},
    }

    for index, raw in enumerate(arr(root["profiles"], "profiles")):
        profile = obj(raw, f"profiles[{index}]")
        required = {"id", "profile_version", "match", "components"}
        allowed = required | {"fallback", "description"}
        require(required.issubset(profile) and set(profile).issubset(allowed),
                f"profiles[{index}] has missing or unknown fields")
        pid = identifier(profile["id"], f"profiles[{index}].id")
        require(pid not in found, f"duplicate profile id: {pid}")
        version(profile["profile_version"], f"profile {pid}.profile_version")
        match = obj(profile["match"], f"profile {pid}.match")
        require(set(match).issubset(set(scalar_fields) | {"pci_devices"}),
                f"profile {pid}: unknown match group")
        specificity = 0
        for group, allowed_fields in scalar_fields.items():
            if group not in match:
                continue
            fields = obj(match[group], f"profile {pid}.match.{group}")
            require(bool(fields) and set(fields).issubset(allowed_fields),
                    f"profile {pid}: invalid {group} selectors")
            for field, value in fields.items():
                if group == "firmware" and field == "kind":
                    require(value in ("bios", "uefi"), "firmware.kind must be bios or uefi")
                elif group == "firmware" and field == "architecture":
                    require(value in ("ia32", "x86_64"), "unsupported firmware architecture")
                elif group == "cpu" and field in ("family", "model", "stepping"):
                    require(isinstance(value, int) and not isinstance(value, bool) and value >= 0,
                            f"cpu.{field} must be a non-negative integer")
                else:
                    text_value(value, f"{group}.{field}")
                specificity += 1

        pci = arr(match.get("pci_devices", []), f"profile {pid}.match.pci_devices")
        seen_pci = set()
        for device_index, raw_device in enumerate(pci):
            device = obj(raw_device, f"profile {pid}.match.pci_devices[{device_index}]")
            allowed = {"vendor_id", "device_id", "subsystem_vendor_id", "subsystem_device_id"}
            require({"vendor_id", "device_id"}.issubset(device) and set(device).issubset(allowed),
                    "PCI selector requires vendor_id/device_id only")
            signature = []
            for key, value in sorted(device.items()):
                require(isinstance(value, str) and PCI_ID.fullmatch(value) is not None,
                        f"PCI {key} must be four hexadecimal digits")
                signature.append((key, value.upper()))
            require(tuple(signature) not in seen_pci, f"profile {pid}: duplicate PCI selector")
            seen_pci.add(tuple(signature))
            specificity += len(device) + 1

        fallback = profile.get("fallback", False)
        require(isinstance(fallback, bool), f"profile {pid}.fallback must be boolean")
        if fallback:
            fallback_count += 1
            require(specificity == 0, f"fallback profile {pid} must not have match selectors")
        else:
            require(specificity > 0, f"profile {pid} requires match selectors or fallback=true")
        refs = [component_ref(x, f"profile {pid}.components[{i}]")
                for i, x in enumerate(arr(profile["components"], f"profile {pid}.components"))]
        require(len(refs) == len(set(refs)), f"profile {pid}: duplicate component reference")
        if "description" in profile:
            text_value(profile["description"], f"profile {pid}.description")
        stored = dict(profile)
        stored["_specificity"] = specificity
        stored["_fallback"] = fallback
        found[pid] = stored

    require(fallback_count <= 1, "at most one generic fallback profile is permitted")
    return found


def profile_matches(profile: dict[str, Any], identity: dict[str, Any]) -> bool:
    match = profile["match"]
    for group in ("system", "baseboard", "firmware", "cpu"):
        expected = match.get(group, {})
        actual = identity.get(group)
        if expected and not isinstance(actual, dict):
            return False
        if expected and any(field not in actual or norm(actual[field]) != norm(value)
                            for field, value in expected.items()):
            return False
    for expected_device in match.get("pci_devices", []):
        devices = arr(identity.get("pci_devices", []), "identity.pci_devices")
        if not any(all(field in device and norm(device[field]) == norm(value)
                       for field, value in expected_device.items())
                   for device in devices if isinstance(device, dict)):
            return False
    return True


def resolve_profile(identity: Any, document: Any) -> dict[str, Any]:
    identity = obj(identity, "hardware identity")
    profiles = validate_profiles(document)
    matched = [p for p in profiles.values()
               if not p["_fallback"] and profile_matches(p, identity)]
    if matched:
        most_specific = max(p["_specificity"] for p in matched)
        winners = [p for p in matched if p["_specificity"] == most_specific]
        require(len(winners) == 1,
                "ambiguous hardware profile match: " +
                ", ".join(sorted(p["id"] for p in winners)))
        return {k: v for k, v in winners[0].items() if not k.startswith("_")}
    fallbacks = [p for p in profiles.values() if p["_fallback"]]
    require(len(fallbacks) == 1, "no exact hardware profile match and no unique fallback")
    return {k: v for k, v in fallbacks[0].items() if not k.startswith("_")}


def validate_catalogue(document: Any) -> dict[tuple[str, str], dict[str, Any]]:
    root = obj(document, "component catalogue")
    require(set(root) == {"schema_version", "components"}, "catalogue has unknown fields")
    require(root["schema_version"] == 1, "unsupported component catalogue schema version")
    result: dict[tuple[str, str], dict[str, Any]] = {}
    kinds = {"driver", "firmware", "acpi", "device-property", "patch", "other"}

    for index, raw in enumerate(arr(root["components"], "components")):
        item = obj(raw, f"components[{index}]")
        required = {"id", "version", "kind", "sha256", "source", "license",
                    "dependencies", "conflicts", "claims"}
        require(set(item) == required, f"components[{index}] has missing or unknown fields")
        cid = identifier(item["id"], f"components[{index}].id")
        ver = version(item["version"], f"component {cid}.version")
        key = (cid, ver)
        require(key not in result, f"duplicate component catalogue entry: {cid}@{ver}")
        require(item["kind"] in kinds, f"component {cid}: invalid kind")
        require(isinstance(item["sha256"], str) and SHA256.fullmatch(item["sha256"]) is not None,
                f"component {cid}: invalid SHA-256")

        source = obj(item["source"], f"component {cid}.source")
        if source.get("kind") == "bundled":
            require(set(source) == {"kind", "path"}, f"component {cid}: invalid bundled source")
            path = text_value(source["path"], f"component {cid}.source.path")
            require(not path.startswith("/") and "\\" not in path and
                    ".." not in Path(path).parts, f"component {cid}: unsafe repository path")
        elif source.get("kind") == "external":
            require(set(source) == {"kind", "acquisition_url"},
                    f"component {cid}: invalid external source")
            url = text_value(source["acquisition_url"], f"component {cid}.source.acquisition_url")
            require(url.startswith("https://"), f"component {cid}: external source must use HTTPS")
        else:
            raise ProfileError(f"component {cid}: source.kind must be bundled or external")

        licence = obj(item["license"], f"component {cid}.license")
        require({"id", "redistributable"}.issubset(licence) and
                set(licence).issubset({"id", "redistributable", "url"}),
                f"component {cid}: invalid license metadata")
        text_value(licence["id"], f"component {cid}.license.id")
        require(isinstance(licence["redistributable"], bool),
                f"component {cid}: redistributable must be boolean")
        if "url" in licence:
            require(text_value(licence["url"], "license.url").startswith("https://"),
                    f"component {cid}: license URL must use HTTPS")
        if source["kind"] == "bundled":
            require(licence["redistributable"],
                    f"non-redistributable component {cid} must remain external")

        dependencies = [component_ref(x, f"component {cid}.dependencies[{i}]")
                        for i, x in enumerate(arr(item["dependencies"], "dependencies"))]
        require(len(dependencies) == len(set(dependencies)), f"component {cid}: duplicate dependency")
        conflicts = [identifier(x, f"component {cid}.conflicts")
                     for x in arr(item["conflicts"], "conflicts")]
        require(len(conflicts) == len(set(conflicts)), f"component {cid}: duplicate conflict")
        claims = obj(item["claims"], f"component {cid}.claims")
        require(set(claims) == {"devices", "acpi_paths"}, f"component {cid}: invalid claims")
        for field in ("devices", "acpi_paths"):
            values = [text_value(x, f"component {cid}.claims.{field}")
                      for x in arr(claims[field], f"claims.{field}")]
            keys = [norm(x) for x in values]
            require(len(keys) == len(set(keys)), f"component {cid}: duplicate {field} claim")
            claims[field] = values
        result[key] = item
    return result


def resolve_components(profile: Any, catalogue: Any) -> list[dict[str, Any]]:
    profile = obj(profile, "selected profile")
    refs = [component_ref(x, f"profile {profile.get('id', '<unknown>')}.components[{i}]")
            for i, x in enumerate(arr(profile.get("components"), "profile.components"))]
    require(len(refs) == len(set(refs)), "duplicate component reference in selected profile")
    components = validate_catalogue(catalogue)
    visiting: set[tuple[str, str]] = set()
    visited: set[tuple[str, str]] = set()
    versions: dict[str, str] = {}
    ordered: list[dict[str, Any]] = []

    def visit(key: tuple[str, str]) -> None:
        if key in visited:
            return
        require(key not in visiting, f"component dependency cycle at {key[0]}@{key[1]}")
        record = components.get(key)
        require(record is not None, f"missing component dependency: {key[0]}@{key[1]}")
        previous = versions.get(key[0])
        require(previous is None or previous == key[1],
                f"multiple versions of one component selected: {key[0]}")
        versions[key[0]] = key[1]
        visiting.add(key)
        deps = sorted((component_ref(x, "dependency") for x in record["dependencies"]))
        for dep in deps:
            visit(dep)
        visiting.remove(key)
        visited.add(key)
        ordered.append(record)

    for ref in sorted(refs):
        visit(ref)

    selected_ids = {record["id"] for record in ordered}
    for record in ordered:
        for other in record["conflicts"]:
            require(other not in selected_ids, f"component conflict: {record['id']} conflicts with {other}")

    device_owner: dict[str, str] = {}
    acpi_owner: dict[str, str] = {}
    for record in ordered:
        for device in record["claims"]["devices"]:
            key = norm(device)
            previous = device_owner.get(key)
            require(previous is None or previous == record["id"],
                    f"exclusive device ownership conflict: {device}")
            device_owner[key] = record["id"]
        for path in record["claims"]["acpi_paths"]:
            key = norm(path)
            previous = acpi_owner.get(key)
            require(previous is None or previous == record["id"],
                    f"ACPI namespace conflict: {path}")
            acpi_owner[key] = record["id"]
    return ordered


def read_json(path: Path) -> Any:
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise ProfileError(f"cannot read {path}: {exc}") from exc


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="validate the checked-in indexes")
    parser.add_argument("--profiles", type=Path, default=DEFAULT_PROFILES)
    parser.add_argument("--catalogue", type=Path, default=DEFAULT_CATALOGUE)
    args = parser.parse_args()
    try:
        profiles = validate_profiles(read_json(args.profiles))
        catalogue = validate_catalogue(read_json(args.catalogue))
        print(f"PASS: {len(profiles)} profiles and {len(catalogue)} component versions validated")
    except ProfileError as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
