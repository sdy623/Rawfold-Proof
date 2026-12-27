"""Reproduce the formal audit and optionally the independent Build 18 comparison."""
import argparse
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
PIN = "7ffa56d024bfe6cde6435dc77a0d953f8e634fb2"
ALLOWED = {"propext", "Classical.choice", "Quot.sound"}


def require(ok, msg):
    if not ok:
        raise RuntimeError(msg)


def capture(*args, fail=False):
    result = subprocess.run(args, cwd=ROOT, capture_output=True, encoding="utf-8", errors="replace")
    log = result.stdout + result.stderr
    require(bool(result.returncode) == fail, f"Unexpected status {result.returncode}: {args[0]}\n{log[:2500]}")
    return log.strip()


def clean_log(*args):
    log = capture(*args)
    require("warning:" not in log.lower(), log[:2500])
    return log


def formal(out):
    src = sorted((ROOT / "Rawfold").glob("*.lean"))
    names = set()
    for path in [ROOT / "Rawfold.lean", *src]:
        data = path.read_text(encoding="utf-8")
        require(not re.search(r"\b(sorry|admit|axiom|native_decide|unsafe)\b", data),
                f"Review forbidden construct in {path.name}")
        ns = []
        for line in data.splitlines():
            if line.startswith("namespace "):
                ns.append(line.split()[1])
            elif line.startswith("end "):
                require(ns.pop() == line.split()[1], "Namespace mismatch")
            elif line.startswith("theorem "):
                names.add(".".join([*ns, line.split()[1]]))
        require(not ns, "Unbalanced namespaces")
    version = capture("lake", "env", "lean", "--version")
    require("version 4.24.0" in version, version)
    clean_log("lake", "build", "Rawfold")
    print(f"PASS: Lean 4.24.0, {len(src)} library modules + root, built without warnings.")
    log = clean_log("lake", "env", "lean", "Audit.lean")
    checked, used = set(), set()
    for line in log.splitlines():
        m = re.fullmatch(r"'([^']+)' (?:depends on axioms: \[([^\]]*)\]|does not depend on any axioms)", line)
        require(m is not None, f"Unexpected audit line: {line[:200]}")
        name, deps = m.groups()
        require(name not in checked, f"Repeated audit: {name}")
        checked.add(name)
        if deps:
            used.update(deps.split(", "))
    require(checked == names and len(names) > 0, f"Audit coverage mismatch: {names ^ checked}")
    require(used <= ALLOWED, f"Nonstandard dependency: {used - ALLOWED}")
    if out:
        out.write_text(log + "\n", encoding="utf-8", newline="\n")
    print(f"PASS: {len(names)} public theorems; dependencies contained in: {', '.join(sorted(ALLOWED))}.")
    clean_log("lake", "env", "lean", "tests/Boundary.lean")
    guards = (ROOT / "tests/Boundary.lean").read_text(encoding="utf-8").count("#guard ")
    print(f"PASS: {guards} executable boundary checks (separate from proofs).")


def crosscheck(raw, zig):
    raw = raw.resolve(strict=True)
    scopes = ["lab/src", "flz/include", "flz/src", "third_party/zlib-1.3.1"]
    # README-only changes must not invalidate an otherwise identical reference.
    capture("git", "-C", raw, "diff", "--quiet", PIN, "HEAD", "--", *scopes)
    require(not capture("git", "--no-optional-locks", "-C", raw, "status", "--porcelain", "--", *scopes),
            "Use a clean reference checkout")
    zver = capture(zig, "version")
    print(f"Reference: Rawfold v0.1.0 Build 18 {PIN}; Zig {zver}.")
    with tempfile.TemporaryDirectory(prefix="rawfold-proof-") as tmp:
        exe = Path(tmp) / ("oracle.exe" if os.name == "nt" else "oracle")
        capture(zig, "c++", "-std=c++20", "-O2", "-DNDEBUG", *[f"-I{raw / p}" for p in scopes],
                ROOT / "tests/oracle.cpp", "-o", exe)
        file = Path(tmp) / "vectors.txt"
        with file.open("wb") as out:
            subprocess.run([exe], cwd=ROOT, stdout=out, check=True)
        print(clean_log("lake", "env", "lean", "--run", "Vectors.lean", file))
        # Deliberately change a byte in the expected output, not in a user's file.
        data = file.read_bytes()
        old = b"B||||0 0 128 0|"
        require(data.startswith(old), "Unexpected first record")
        file.write_bytes(data.replace(old, b"B||||0 0 128 1|", 1))
        log = capture("lake", "env", "lean", "--run", "Vectors.lean", file, fail=True)
        require("mismatch at line 1:" in log, log[:200])
        print("PASS: deliberately wrong terminal byte rejected at row 1.")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--audit-out", type=Path, help="Optional plain-text dependency report")
    ap.add_argument("--rawfold", type=Path, help="Also compile against this clean Build 18 checkout")
    ap.add_argument("--zig", default="zig", help="Zig executable for the optional C++ test")
    args = ap.parse_args()
    formal(args.audit_out)
    if args.rawfold:
        crosscheck(args.rawfold, args.zig)


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError, OSError, subprocess.CalledProcessError) as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        sys.exit(1)
