"""Build a separate N16R8 Storage OS image from a trusted Arduino PlatformIO project."""
import argparse
import configparser
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
ENV = "esp32-s3-devkitc-1"
MARKER = b"STORAGE_OS_INTEGRATED_V1:"
PRELUDE = b"""#include "hub_serial.h"
#define Serial hub_serial
#define setup hub_sketch_setup
#define loop hub_sketch_loop
#line 1
"""


def options(folder, env):
    cfg = configparser.ConfigParser(interpolation=None, inline_comment_prefixes=(";",))
    with (folder / "platformio.ini").open(encoding="utf-8-sig") as source:
        cfg.read_file(source)
    envs = [k[4:] for k in cfg.sections() if k.startswith("env:")]
    if not env and len(envs) == 1:
        env = envs[0]
    if env not in envs:
        raise ValueError("Choose --env from " + ", ".join(envs))
    base = dict(cfg["env"]) if cfg.has_section("env") else {}
    base.update(cfg["env:" + env])
    if base.get("framework", "").lower() != "arduino" or "esp32" not in base.get("board", "").lower():
        raise ValueError("Select an Arduino ESP32 environment. The target is always ESP32-S3 N16R8.")
    for key in ("extends", "extra_scripts", "build_src_filter", "src_filter", "lib_extra_dirs", "build_unflags"):
        if base.get(key):
            raise ValueError(f"{key} needs manual integration.")
    for key in ("src_dir", "include_dir", "lib_dir", "extra_configs"):
        if cfg.has_option("platformio", key):
            raise ValueError(f"Custom {key} needs manual integration.")
    deps = [x.strip() for x in base.get("lib_deps", "").splitlines() if x.strip()]
    if any(not re.fullmatch(r"[\w /.-]+(?:@[\w .~^<>=*-]+)?", x) or x.startswith(("/", ".")) for x in deps):
        raise ValueError("Use registry dependencies or bundled libraries in lib/.")
    flags = base.get("build_flags", "").split()
    for flag in flags:
        if not re.fullmatch(r"-D[A-Za-z_]\w*(=[\w.+-]+)?", flag) or re.match(
                r"-D(ARDUINO|CONFIG_|BOARD_|USB_|ESP_|HUB_|Serial|setup|loop)", flag):
            raise ValueError("Only simple non-board -D flags are supported. Check build_flags.")
    return deps, flags


def stage(folder, dest, env=None):
    folder = folder.resolve(strict=True)
    if folder == ROOT or folder in dest.resolve().parents:
        raise ValueError("Choose a separate PlatformIO project.")
    deps, flags = options(folder, env)
    if not (folder / "src").is_dir():
        raise ValueError("Missing src directory")
    for part in ("boards", "partitions", "include", "src"):
        shutil.copytree(ROOT / part, dest / part, ignore=shutil.ignore_patterns("ota_trust.h"))
    adapter = ROOT / "scripts/adapter"
    shutil.copy2(adapter / "hub_serial.h", dest / "include")
    shutil.copy2(adapter / "bridge.cpp", dest / "src/hub_bridge.cpp")
    sketch = dest / "src/imported"
    digest = hashlib.sha256((folder / "platformio.ini").read_bytes())
    digest.update(str((deps, flags)).encode())
    defines = "".join("#define " + x[2:].replace("=", " ", 1) +
                      ("" if "=" in x else " 1") + "\n" for x in flags).encode()
    for part, target in (("src", sketch), ("include", sketch / "project_include"), ("lib", dest / "lib")):
        directory = folder / part
        if not directory.exists():
            continue
        for path in sorted(directory.rglob("*")):
            if path.is_symlink() or not path.resolve().is_relative_to(folder):
                raise ValueError("Linked files are unsupported.")
            if not path.is_file():
                continue
            output = target / path.relative_to(directory)
            output.parent.mkdir(parents=True, exist_ok=True)
            data = path.read_bytes()
            digest.update(path.relative_to(folder).as_posix().encode() + b"\0" + data)
            if part == "src" and path.suffix.lower() in (".cpp", ".cxx", ".cc", ".ino"):
                data = data.removeprefix(b"\xef\xbb\xbf")
                if re.search(rb'\b(?:WiFi\.(?:mode|softAP|begin|disconnect|setHostname)|USB\.begin|Serial\.setPins|esp_restart|ESP\.restart|usb_msc_init)\s*\(', data):
                    raise ValueError(f"{path.name} controls Wi-Fi, USB, UART pins or reset. Use standalone mode.")
                if path.suffix.lower() == ".ino":
                    output = output.with_suffix(".ino.cpp")
                data = defines + PRELUDE + data
            elif part == "src" and path.suffix == ".c":
                data = defines + data
            if output.exists():
                raise ValueError("Source filename collision.")
            output.write_bytes(data)
    name = re.sub(r"[^A-Za-z0-9_-]", "_", folder.name)[:30] or "Sketch"
    ident = name + "-" + digest.hexdigest()[:8]
    (dest / "include/hub_identity.h").write_text(
        '#define HUB_PROJECT_NAME "' + ident + '"\n', encoding="utf-8")
    ini = (ROOT / "platformio.ini").read_text().split("[env:usb-inspect]")[0]
    ini = ini.replace("lib_deps = firechip/usb-host-msc@1.1.4",
                      "lib_deps =\n    " + "\n    ".join(["firechip/usb-host-msc@1.1.4", *deps]))
    ini = ini.replace("build_flags = ", "build_flags = -Isrc/imported/project_include -Isrc/imported ")
    (dest / "platformio.ini").write_text(ini)
    return ident


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("project", type=Path, help="Trusted project folder containing platformio.ini")
    parser.add_argument("--env", help="Source environment name")
    parser.add_argument("--open", action="store_true", help="Open the USB installer and select the output in Explorer")
    args = parser.parse_args()
    cache = ROOT / ".cache"
    cache.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=cache, prefix="pio-") as temp:
        dest = Path(temp)
        ident = stage(args.project, dest, args.env)
        subprocess.run([sys.executable, "-m", "platformio", "run", "-e", ENV], cwd=dest, check=True)
        image = dest / ".pio/build" / ENV / "firmware.bin"
        data = image.read_bytes()
        if MARKER not in data or len(data) > 0x400000 or hashlib.sha256(data[:-32]).digest() != data[-32:]:
            raise ValueError("Combined image validation failed")
        out = cache / (ident + ".integrated.bin")
        if out.is_symlink():
            raise ValueError("Refusing to overwrite a linked output")
        out.write_bytes(data)
        if args.open and os.name == "nt":
            os.startfile("https://lalitkishore2.github.io/ESP32-S3-Storage-OS/")
            subprocess.Popen(["explorer.exe", "/select,", str(out)])
        print(f"Choose this file in Install > Integrated firmware:\n{out}")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, configparser.Error, subprocess.CalledProcessError) as exc:
        raise SystemExit(str(exc))
