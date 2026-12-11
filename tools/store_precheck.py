#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""
Run the CardputerZero store's own policy scripts against this app, locally,
before anything is uploaded.

    python3 tools/store_precheck.py <packages-repo> [dist/Quish_*.deb]

<packages-repo> is a checkout of github.com/CardputerZero/packages. Its
.github/scripts/store_meta_policy.py and install_path_policy.py are the exact
scripts CI runs. The manifest is staged the way `czdev publish` stages it
(pool/main/<pkg>/meta.json, screenshots/, the icon), and the checkout's
pool/main is used for the title and share-code uniqueness checks, so pull it
first: a stale checkout can miss a clash.

Exit status is non-zero if either policy reports a blocking problem.
"""
import glob
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def meta_from(raw: dict) -> dict:
    """What czdev's store_meta_from + build_merged_meta make of app-builder.json."""
    store = raw["store"]
    meta = {
        "title": raw.get("app_name", ""),
        "summary": store.get("summary", ""),
        "categories": store.get("categories", []),
        "screenshots": [f"screenshots/{Path(s).name}" for s in store.get("screenshots", [])],
    }
    for key in ("description", "locales", "license", "source_repo", "permissions", "share_code", "author"):
        if store.get(key):
            meta[key] = store[key]
    if store.get("icon"):
        meta["icon"] = Path(store["icon"]).name
    return meta


def deb_field(deb: str, field: str) -> str:
    out = subprocess.run(["dpkg-deb", "-f", deb, field], capture_output=True, text=True)
    return out.stdout.strip()


def report(path: Path, label: str) -> bool:
    if path.is_file() and path.stat().st_size:
        print(f"{label}:")
        for line in path.read_text(encoding="utf-8").splitlines():
            print(f"  - {line}")
        return True
    return False


def main() -> int:
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    repo = Path(sys.argv[1]).resolve()
    scripts = repo / ".github" / "scripts"
    raw = json.loads((ROOT / "app-builder.json").read_text())
    pkg = raw["package_name"]
    store = raw["store"]

    debs = sys.argv[2:] or sorted(glob.glob(str(ROOT / "dist" / "*.deb")))
    deb = debs[-1] if debs else None

    stage = Path(tempfile.mkdtemp(prefix="quish-precheck-"))
    failed = False
    try:
        pkg_dir = stage / pkg
        (pkg_dir / "screenshots").mkdir(parents=True)
        (pkg_dir / "meta.json").write_text(json.dumps(meta_from(raw), ensure_ascii=False, indent=2))
        for shot in store.get("screenshots", []):
            shutil.copy2(ROOT / shot, pkg_dir / "screenshots" / Path(shot).name)
        shutil.copy2(ROOT / store["icon"], pkg_dir / Path(store["icon"]).name)

        env = None
        if deb and shutil.which("dpkg-deb"):
            import os
            env = dict(os.environ, DEB_MAINTAINER=deb_field(deb, "Maintainer"))

        errs, warns = stage / "meta-errors.txt", stage / "meta-warnings.txt"
        subprocess.run([sys.executable, str(scripts / "store_meta_policy.py"), pkg, str(pkg_dir),
                        str(repo / "pool" / "main"), str(errs), str(warns)], check=False, env=env)
        failed |= report(errs, "store metadata: BLOCKING")
        report(warns, "store metadata: advisory")
        if not (errs.is_file() and errs.stat().st_size):
            print("store metadata: clean")

        if deb:
            bad = stage / "path-errors.txt"
            subprocess.run([sys.executable, str(scripts / "install_path_policy.py"), pkg, deb, str(bad)],
                           check=False)
            failed |= report(bad, f"install paths in {Path(deb).name}: BLOCKING")
            if not (bad.is_file() and bad.stat().st_size):
                print(f"install paths in {Path(deb).name}: clean")
        else:
            print("no .deb in dist/: install-path policy not run")
    finally:
        shutil.rmtree(stage, ignore_errors=True)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
