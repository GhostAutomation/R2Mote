#!/usr/bin/env python3
"""Verify KiCad 8 DRC JSON output has zero error-severity violations and zero schematic-parity mismatches."""

from __future__ import annotations

import json
import sys
from pathlib import Path


def main() -> int:
    if len(sys.argv) < 2:
        print("Usage: check_kicad_drc.py <drc-report.json>", file=sys.stderr)
        return 2
    report_path = Path(sys.argv[1])
    data = json.loads(report_path.read_text(encoding="utf-8"))
    errs = [v for v in data.get("violations", []) if v.get("severity") == "error"]
    parity = data.get("schematic_parity", [])
    if errs:
        raise AssertionError(f"DRC error violations in {report_path}: {errs}")
    if parity:
        raise AssertionError(f"Schematic parity mismatches in {report_path}: {parity}")
    airwires = len(data.get("unconnected_items", []))
    print(f"[OK] {report_path}: 0 DRC errors, 0 schematic parity errors ({airwires} starter ratsnest airwires)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
