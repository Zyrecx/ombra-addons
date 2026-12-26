# Builds one add-on's release zip and lists it in catalog.json, the file Ombra's Browse reads.
#   py scripts/package.py motion-blur [--local DIR]
# Run it on a clean, pushed commit. The zip lands in build/packages. Then, in this order, so the
# catalog never names a file that isn't there:
#   1. create the GitHub release it prints, with that exact zip (a rebuilt one has another hash)
#   2. commit and push catalog.json
# --local writes the zip and a catalog of it to DIR instead, for trying it in Ombra before a release:
# start Ombra with OMBRA_ADDON_CATALOG set to that catalog's path.
import argparse
import datetime
import hashlib
import json
import pathlib
import subprocess
import sys
import zipfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
REPO = "Zyrecx/ombra-addons"
# Add-ons in the catalog, each with its group in Browse. Game events isn't one: it comes with Ombra.
GROUPS = {"motion-blur": "clips", "performance": "playing", "mini-player": "playing"}


def git(*args):
    return subprocess.run(["git", "-C", str(ROOT), *args], check=True, capture_output=True, text=True).stdout.strip()


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("addon", choices=sorted(GROUPS))
    parser.add_argument("--local", type=pathlib.Path)
    args = parser.parse_args()

    source = ROOT / args.addon
    manifest = json.loads((source / "addon.json").read_text(encoding="utf-8"))
    version = manifest["version"]
    catalog_path = (args.local.resolve() if args.local else ROOT) / "catalog.json"
    catalog = {"catalog": 1, "addons": []}
    if not args.local:
        if git("status", "--porcelain"):
            sys.exit("commit or undo the changes here first: a release is built from a commit")
        if catalog_path.exists():
            catalog = json.loads(catalog_path.read_text(encoding="utf-8"))
        if any(e["id"] == args.addon and e["version"] == version for e in catalog["addons"]):
            sys.exit(f"{args.addon} {version} is in the catalog already: raise the version in its addon.json")

    subprocess.run(["powershell", "-ExecutionPolicy", "Bypass", "-File", str(ROOT / "build.ps1")], check=True)

    files = {
        "addon.json": source / "addon.json",
        manifest["entry"]: ROOT / "build" / "Release" / args.addon / manifest["entry"],
        manifest["icon"]: source / manifest["icon"],
        "LICENSE": ROOT / "LICENSE",
        "THIRD-PARTY-NOTICES.txt": ROOT / "THIRD-PARTY-NOTICES.txt",
    }
    zip_path = (args.local.resolve() if args.local else ROOT / "build" / "packages") / f"{args.addon}-{version}.zip"
    zip_path.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for name, path in files.items():
            z.write(path, name)

    commit = git("rev-parse", "HEAD")
    tag = f"{args.addon}-v{version}"
    icon = files[manifest["icon"]]
    data = zip_path.read_bytes()
    entry = {
        "id": args.addon,
        "version": version,
        "type": "addon",
        "api": manifest["api"],
        "url": str(zip_path) if args.local else f"https://github.com/{REPO}/releases/download/{tag}/{zip_path.name}",
        "size": len(data),
        "sha256": sha256(data),
        "published": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "group": GROUPS[args.addon],
        "access": manifest.get("access", "confined"),
        "name": manifest["name"],
        "author": manifest["author"],
        "description": manifest["description"],
        # The commit's own copy: a later picture on main wouldn't match this hash.
        "icon": {
            "url": str(icon) if args.local
            else f"https://raw.githubusercontent.com/{REPO}/{commit}/{args.addon}/{manifest['icon']}",
            "sha256": sha256(icon.read_bytes()),
        },
    }
    for key in ("min_ombra", "l10n"):
        if key in manifest:
            entry[key] = manifest[key]
    catalog["addons"].insert(0, entry)
    catalog_path.write_text(json.dumps(catalog, indent=2, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")

    print(f"\n{zip_path}\n{catalog_path}")
    if not args.local:
        print(f'\ngh release create {tag} "{zip_path}" --repo {REPO} --target {commit} '
              f'--title "{manifest["name"]} {version}"\nthen commit and push catalog.json')


if __name__ == "__main__":
    main()
