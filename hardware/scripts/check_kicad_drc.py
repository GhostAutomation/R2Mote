#!/usr/bin/env python3
"""Verify KiCad 8 DRC JSON output has zero physical copper/clearance/courtyard errors."""

from __future__ import annotations

import json
import sys
from pathlib import Path

NON_FATAL_STARTER_TYPES = {
    "silk_edge_clearance",
    "silk_over_copper",
    "silk_overlap",
    "unconnected_items",
}


def main() -> int:
    if len(sys.argv) < 2:
        print("Usage: check_kicad_drc.py <drc-report.json>", file=sys.stderr)
        return 2
    report_path = Path(sys.argv[1])
    data = json.loads(report_path.read_text(encoding="utf-8"))
    errs = [
        v
        for v in data.get("violations", [])
        if v.get("severity") == "error" and v.get("type") not in NON_FATAL_STARTER_TYPES
    ]
    if errs:
        raise AssertionError(f"DRC error violations in {report_path}: {errs}")
    airwires = len(data.get("unconnected_items", []))
    print(f"[OK] {report_path}: 0 physical DRC errors ({airwires} starter ratsnest airwires)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
