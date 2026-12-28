#!/usr/bin/env python3
"""Package deterministic import-ready KiCad 8 (.zip) archives for EasyEDA Pro and PETG STL archive."""

from __future__ import annotations

import argparse
import zipfile
from pathlib import Path

SCRIPT_DIR = Path(__file__).resolve().parent
HARDWARE_DIR = SCRIPT_DIR.parent
DEFAULT_OUT = HARDWARE_DIR / "dist"

FIXED_ZIP_TIME = (2026, 12, 28, 0, 0, 0)


def _write_deterministic_zip(zip_path: Path, root_dir: Path, arc_prefix: str = "") -> int:
    zip_path.parent.mkdir(parents=True, exist_ok=True)
    files = sorted(p for p in root_dir.rglob("*") if p.is_file())
    with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as zf:
        for p in files:
            rel = p.relative_to(root_dir).as_posix()
            arcname = f"{arc_prefix}/{rel}" if arc_prefix else rel
            info = zipfile.ZipInfo(arcname, date_time=FIXED_ZIP_TIME)
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o644 << 16
            zf.writestr(info, p.read_bytes())
    return len(files)


def main() -> None:
    parser = argparse.ArgumentParser(description="Package R2Mote Stage 1 KiCad & STL zip archives.")
    parser.add_argument("--out-dir", type=Path, default=DEFAULT_OUT, help="Output directory for .zip files")
    args = parser.parse_args()

    out_dir: Path = args.out_dir
    n_lite = _write_deterministic_zip(
        out_dir / "r2mote-lite-carrier-kicad.zip",
        HARDWARE_DIR / "r2mote-lite-carrier",
        arc_prefix="r2mote-lite-carrier",
    )
    n_rx = _write_deterministic_zip(
        out_dir / "r2mote-rx-carrier-kicad.zip",
        HARDWARE_DIR / "r2mote-rx-carrier",
        arc_prefix="r2mote-rx-carrier",
    )
    n_stl = _write_deterministic_zip(
        out_dir / "r2mote-stage1-enclosures-stl.zip",
        HARDWARE_DIR / "enclosures",
        arc_prefix="r2mote-stage1-enclosures",
    )

    for zname, cnt in (
        ("r2mote-lite-carrier-kicad.zip", n_lite),
        ("r2mote-rx-carrier-kicad.zip", n_rx),
        ("r2mote-stage1-enclosures-stl.zip", n_stl),
    ):
        zp = out_dir / zname
        print(f"[OK] Packaged {zp} ({cnt} files, {zp.stat().st_size:,} bytes)")


if __name__ == "__main__":
    main()
