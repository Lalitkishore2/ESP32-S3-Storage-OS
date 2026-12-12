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
chooser = re.search(r'<script>(.*?)</script>', firmware, re.DOTALL)
if not chooser:
    raise SystemExit("Missing board chooser")
# Reconstruct the two streamed pieces around a known test board ID.
routing = re.sub(r'\)DIR";.*?R"DIR\(', "office", chooser.group(1), flags=re.DOTALL)
with tempfile.TemporaryDirectory(prefix="storage-os-dashboard-") as temp:
    js = Path(temp) / "dashboard.js"
    js.write_text(script, encoding="utf-8")
    subprocess.run(["node", "--check", str(js)], check=True)
    viewer = re.search(r'R"VIEW\(.*?<script>(.*?)</script>', firmware, re.DOTALL)
    if not viewer:
        raise SystemExit("Missing live project viewer")
    js.write_text(viewer.group(1), encoding="utf-8")
    subprocess.run(["node", "--check", str(js)], check=True)
    js.write_text("""
const assert = require('node:assert/strict');
const field = {}, form = {};
const document = {querySelector: () => form, getElementById: () => field};
const location = {assign: url => location.result = url};
""" + routing + """
for (const [id, target] of [['office', '/dashboard#office'],
    ['studio-2', 'http://storage-studio-2.local/#studio-2'],
    ['../bad', undefined], ['bad.local', undefined], ['-bad', undefined]]) {
  field.value = id;
  location.result = undefined;
  form.onsubmit({preventDefault(){}});
  assert.equal(location.result, target);
}
""", encoding="utf-8")
    subprocess.run(["node", str(js)], check=True)
print(f"PASS: dashboard JavaScript and {len(used)} API routes")
