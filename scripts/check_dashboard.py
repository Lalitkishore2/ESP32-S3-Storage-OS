"""Check embedded JavaScript syntax and verify it references defined API routes."""
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "src/dashboard.inc").read_text(encoding="utf-8")
script, = re.findall(r"<script>(.*?)</script>", source, re.DOTALL)
firmware = (root / "src/web_server.cpp").read_text(encoding="utf-8")
handlers = set(re.findall(r'"/api/([a-z/]+)"\s*,\s*HTTP_', firmware))
used = set(re.findall(r"(?:call|url)\('([a-z/]+)'[),]", script))
if not used or not used <= handlers:
    raise SystemExit(f"Unknown dashboard API routes: {used - handlers}")
with tempfile.TemporaryDirectory(prefix="storage-os-dashboard-") as temp:
    js = Path(temp) / "dashboard.js"
    js.write_text(script, encoding="utf-8")
    subprocess.run(["node", "--check", str(js)], check=True)
print(f"PASS: dashboard JavaScript and {len(used)} API routes")
