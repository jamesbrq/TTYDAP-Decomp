"""The game version the AP tools work on: AP_VERSION in the environment (G8ME01 US, G8MP01 EU, G8MJ01 JP),
US by default. ship.py --version sets it for every tool it runs.

    from apversion import VERSION, BUILD, ORIG, TAG
"""

import os
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
RELEASES = {"G8ME01": "US", "G8MP01": "EU", "G8MJ01": "JP"}
VERSION = os.environ.get("AP_VERSION", "G8ME01")
if VERSION not in RELEASES:
    raise SystemExit(f"AP_VERSION {VERSION!r}: one of {', '.join(RELEASES)}")
TAG = RELEASES[VERSION]          # the mod's TTYD_<TAG> and build_dol_obj.py --version
BUILD = ROOT / "build" / VERSION
ORIG = ROOT / "orig" / VERSION
US = VERSION == "G8ME01"


def suffixed(path: Path) -> Path:
    """path for US, path with _<VERSION> before the suffix otherwise (per-version outputs next to US's)."""
    return path if US else path.with_name(f"{path.stem}_{VERSION}{path.suffix}")
