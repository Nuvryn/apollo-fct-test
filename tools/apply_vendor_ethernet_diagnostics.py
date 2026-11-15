"""Apply the recorded ETH-DIAG v4 edits to an exact official experiment 61 copy."""
import argparse
import hashlib
import json
from pathlib import Path


def digest(data):
    return hashlib.sha256(data).hexdigest()


def prepare(root, patch):
    plans = []
    for item in patch["files"]:
        relative = Path(item["path"])
        target = (root / relative).resolve()
        if relative.is_absolute() or not target.is_relative_to(root):
            raise ValueError(f"Path outside example: {relative}")
        original = target.read_bytes()
        current_hash = digest(original)
        if current_hash == item["patched_sha256"]:
            print(f"Already applied: {relative}")
            continue
        if current_hash != item["original_sha256"]:
            raise ValueError(f"Unexpected source version: {relative}; no files changed")
        lines = original.decode("gb18030").splitlines(keepends=True)
        last_stop = 0
        for edit in item["edits"]:
            if not last_stop <= edit["start"] <= edit["stop"] <= len(lines):
                raise ValueError(f"Invalid edit range: {relative}")
            last_stop = edit["stop"]
        for edit in reversed(item["edits"]):
            lines[edit["start"]:edit["stop"]] = edit["replacement"]
        patched = "".join(lines).encode("gb18030")
        if digest(patched) != item["patched_sha256"]:
            raise ValueError(f"Patch checksum mismatch: {relative}; no files changed")
        backup = (root / "eth-diag-repository-backup" / relative).resolve()
        if not backup.is_relative_to(root):
            raise ValueError(f"Backup outside example: {relative}")
        if backup.exists() and backup.read_bytes() != original:
            raise ValueError(f"Different backup already exists: {backup}")
        plans.append((target, original, patched, backup))
    return plans


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("example", type=Path, help="Official example root containing USER and HARDWARE")
    parser.add_argument("--check", action="store_true", help="Verify inputs and planned output without writing")
    args = parser.parse_args()
    root = args.example.resolve(strict=True)
    patch = json.loads(Path(__file__).with_name("vendor-ethernet-diagnostics.json").read_text(encoding="utf-8"))
    if patch["version"] != 1:
        parser.exit(1, "Unsupported patch format\n")
    try:
        plans = prepare(root, patch)
        if args.check:
            print(f"Verified: {len(plans)} files need edits; no files changed")
            return
        # Validate every source and checksum before backing up or changing anything.
        for target, original, patched, backup in plans:
            backup.parent.mkdir(parents=True, exist_ok=True)
            if not backup.exists():
                backup.write_bytes(original)
        for target, original, patched, backup in plans:
            target.write_bytes(patched)
            print(f"Patched: {target.relative_to(root)}")
        print(f"ETH-DIAG v4: {len(plans)} files updated; board verification still required")
    except (OSError, ValueError, KeyError) as error:
        parser.exit(1, f"FAIL: {error}\n")


if __name__ == "__main__":
    main()
