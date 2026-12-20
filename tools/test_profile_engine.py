#!/usr/bin/env python3
"""Tests for deterministic hardware profiles and component conflict validation."""
from __future__ import annotations
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from profile_engine import ProfileError, resolve_components, resolve_profile, validate_catalogue, validate_profiles


def prof(pid, match, refs=None, fallback=False):
    value = {"id": pid, "profile_version": "1.0.0", "match": match, "components": refs or []}
    if fallback:
        value["fallback"] = True
    return value


def pdoc(*items):
    return {"schema_version": 1, "profiles": list(items)}


def comp(cid, deps=None, conflicts=None, devices=None, paths=None, external=False, redistributable=True):
    source = ({"kind": "external", "acquisition_url": "https://vendor.example/item"}
              if external else {"kind": "bundled", "path": "components/" + cid + ".bin"})
    return {
        "id": cid, "version": "1.0.0", "kind": "driver", "sha256": "a" * 64,
        "source": source,
        "license": {"id": "MIT", "redistributable": redistributable},
        "dependencies": deps or [], "conflicts": conflicts or [],
        "claims": {"devices": devices or [], "acpi_paths": paths or []},
    }


def cdoc(*items):
    return {"schema_version": 1, "components": list(items)}


def error(action, fragment):
    try:
        action()
    except ProfileError as exc:
        assert fragment in str(exc), str(exc)
    else:
        raise AssertionError("expected ProfileError: " + fragment)


def test_empty_indexes():
    assert validate_profiles(pdoc()) == {}
    assert validate_catalogue(cdoc()) == {}


def test_exact_specificity():
    generic = prof("board.generic", {"baseboard": {"manufacturer": "Vendor", "product_name": "Board"}})
    revision = prof("board.rev2", {"baseboard": {
        "manufacturer": "Vendor", "product_name": "Board", "version": "2.0"}})
    result = resolve_profile({"baseboard": {"manufacturer": "vendor", "product_name": "Board",
                                             "version": "2.0"}}, pdoc(generic, revision))
    assert result["id"] == "board.rev2"


def test_ambiguity_fails_closed():
    a = prof("board.one", {"system": {"product_name": "Same"}})
    b = prof("board.two", {"system": {"product_name": "Same"}})
    error(lambda: resolve_profile({"system": {"product_name": "Same"}}, pdoc(a, b)),
          "ambiguous hardware profile")


def test_fallback_only_after_exact_miss():
    exact = prof("board.exact", {"system": {"product_name": "Exact"}})
    fallback = prof("qboot.generic.x86_64", {}, fallback=True)
    result = resolve_profile({"system": {"product_name": "Other"}}, pdoc(exact, fallback))
    assert result["id"] == "qboot.generic.x86_64"
    assert resolve_profile({"system": {"product_name": "Exact"}}, pdoc(exact, fallback))["id"] == "board.exact"


def test_fallback_constraints():
    error(lambda: validate_profiles(pdoc(
        prof("qboot.generic.one", {}, fallback=True),
        prof("qboot.generic.two", {}, fallback=True))), "at most one")
    error(lambda: validate_profiles(pdoc(
        prof("qboot.invalid", {"system": {"product_name": "X"}}, fallback=True))),
        "must not have match")


def test_no_arbitrary_profile():
    error(lambda: resolve_profile({"system": {"product_name": "Unknown"}},
        pdoc(prof("board.known", {"system": {"product_name": "Known"}}))),
        "no exact hardware profile match")


def test_pci_all_required_devices():
    doc = pdoc(prof("board.pci", {"pci_devices": [
        {"vendor_id": "8086", "device_id": "A2AF"},
        {"vendor_id": "10DE", "device_id": "1C82", "subsystem_vendor_id": "1043"}]}))
    identity = {"pci_devices": [
        {"vendor_id": "8086", "device_id": "A2AF"},
        {"vendor_id": "10DE", "device_id": "1C82", "subsystem_vendor_id": "1043"}]}
    assert resolve_profile(identity, doc)["id"] == "board.pci"
    error(lambda: resolve_profile({"pci_devices": identity["pci_devices"][:1]}, doc),
          "no exact hardware profile match")


def test_dependency_order_and_integration():
    base = comp("driver.base")
    child = comp("driver.child", deps=[{"id": "driver.base", "version": "1.0.0"}])
    profile = prof("board.test", {"system": {"product_name": "Fixture"}},
                   [{"id": "driver.child", "version": "1.0.0"}])
    selected = resolve_profile({"system": {"product_name": "Fixture"}}, pdoc(profile))
    result = resolve_components(selected, cdoc(child, base))
    assert [item["id"] for item in result] == ["driver.base", "driver.child"]


def test_missing_dependency_and_cycle():
    missing = comp("driver.parent", deps=[{"id": "driver.missing", "version": "1.0.0"}])
    error(lambda: resolve_components({"components": [{"id": "driver.parent", "version": "1.0.0"}]},
                                     cdoc(missing)), "missing component dependency")
    a = comp("driver.a", deps=[{"id": "driver.b", "version": "1.0.0"}])
    b = comp("driver.b", deps=[{"id": "driver.a", "version": "1.0.0"}])
    error(lambda: resolve_components({"components": [{"id": "driver.a", "version": "1.0.0"}]},
                                     cdoc(a, b)), "dependency cycle")


def test_explicit_component_conflict():
    a = comp("driver.a", conflicts=["driver.b"])
    b = comp("driver.b")
    error(lambda: resolve_components({"components": [
        {"id": "driver.a", "version": "1.0.0"}, {"id": "driver.b", "version": "1.0.0"}]},
        cdoc(a, b)), "component conflict")


def test_device_and_acpi_ownership():
    a = comp("driver.a", devices=["pci:8086:1234"], paths=["\\_SB.PCI0.XHC"])
    b = comp("driver.b", devices=["PCI:8086:1234"])
    error(lambda: resolve_components({"components": [
        {"id": "driver.a", "version": "1.0.0"}, {"id": "driver.b", "version": "1.0.0"}]},
        cdoc(a, b)), "exclusive device ownership conflict")
    c = comp("acpi.one", paths=["\\_SB.PCI0.XHC"])
    d = comp("acpi.two", paths=["\\_SB.PCI0.XHC"])
    error(lambda: resolve_components({"components": [
        {"id": "acpi.one", "version": "1.0.0"}, {"id": "acpi.two", "version": "1.0.0"}]},
        cdoc(c, d)), "ACPI namespace conflict")


def test_component_versions_conflict():
    a = comp("driver.same")
    b = comp("driver.same")
    b["version"] = "2.0.0"
    error(lambda: resolve_components({"components": [
        {"id": "driver.same", "version": "1.0.0"},
        {"id": "driver.same", "version": "2.0.0"}]}, cdoc(a, b)),
        "multiple versions")


def test_license_and_source_constraints():
    external = comp("vendor.external", external=True, redistributable=False)
    validate_catalogue(cdoc(external))
    bad = comp("vendor.bad", redistributable=False)
    error(lambda: validate_catalogue(cdoc(bad)), "must remain external")


def test_duplicate_entries_and_refs():
    a = comp("driver.dup")
    error(lambda: validate_catalogue(cdoc(a, a)), "duplicate component catalogue entry")
    duplicate = prof("board.dup", {"system": {"product_name": "X"}}, [
        {"id": "driver.dup", "version": "1.0.0"},
        {"id": "driver.dup", "version": "1.0.0"}])
    error(lambda: validate_profiles(pdoc(duplicate)), "duplicate component reference")


def test_profile_versions_and_ids_are_validated():
    error(lambda: validate_profiles({"schema_version": 2, "profiles": []}), "unsupported profile schema")
    bad = prof("Bad ID", {"system": {"product_name": "X"}})
    error(lambda: validate_profiles(pdoc(bad)), "lowercase stable identifier")


def main():
    tests = [
        test_empty_indexes, test_exact_specificity, test_ambiguity_fails_closed,
        test_fallback_only_after_exact_miss, test_fallback_constraints,
        test_no_arbitrary_profile, test_pci_all_required_devices,
        test_dependency_order_and_integration, test_missing_dependency_and_cycle,
        test_explicit_component_conflict, test_device_and_acpi_ownership,
        test_component_versions_conflict, test_license_and_source_constraints,
        test_duplicate_entries_and_refs, test_profile_versions_and_ids_are_validated,
    ]
    for test in tests:
        test()
        print("PASS: " + test.__name__)
    print(f"PASS: {len(tests)} profile/component resolver tests")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
