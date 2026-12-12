"""Catch credential literals in checked-in firmware without printing matched values."""
from pathlib import Path
import re
import subprocess

root = Path(__file__).resolve().parents[1]
paths = subprocess.check_output(["git", "ls-files", "-z", "--", "src", "include"], cwd=root)
patterns = [
    r"-----BEGIN (?:[A-Z0-9]+ )*PRIVATE KEY-----",
    r'\bWiFi\.(?:softAP|begin)\s*\([^,\n]+,\s*"(?:[^"\\]|\\.)+"',
    r'(?im)^\s*#define\s+\w*(?:PASS|PASSWORD|SECRET|TOKEN)\b\s+"[^"]+"',
]
for name in paths.decode().split("\0"):
    if not name:
        continue
    path = root / name
    if not path.is_file():
        continue
    content = path.read_text(encoding="utf-8")
    if any(re.search(pattern, content) for pattern in patterns):
        raise SystemExit(f"Check for an embedded credential in {name}")
print("PASS: tracked firmware credential patterns")
