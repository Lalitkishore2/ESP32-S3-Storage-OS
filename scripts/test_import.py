"""Offline checks for source preservation and unsupported configurations."""
from pathlib import Path
import tempfile
import unittest

from import_project import stage


class ImportTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.source = Path(temp.name) / "Sensor demo"
        self.output = Path(temp.name) / "generated"
        (self.source / "src").mkdir(parents=True)
        self.ini = self.source / "platformio.ini"
        self.ini.write_text("[env:demo]\nboard=esp32-s3-devkitc-1\nframework=arduino\n")
        self.main = self.source / "src/main.cpp"
        self.main.write_text('void setup() { Serial.println("ready"); }\nvoid loop() {}\n')

    def test_copy(self):
        self.ini.write_text(self.ini.read_text() + "build_flags=-DSAMPLE=123\nlib_deps=vendor/Sensor@^1.2.3\n")
        before = {p: p.read_bytes() for p in self.source.rglob("*") if p.is_file()}
        name = stage(self.source, self.output)
        self.assertEqual(before, {p: p.read_bytes() for p in self.source.rglob("*") if p.is_file()})
        self.assertTrue(name.startswith("Sensor_demo-"))
        copy = (self.output / "src/imported/main.cpp").read_text()
        self.assertIn("#define SAMPLE 123", copy)
        self.assertIn("#define Serial hub_serial", copy)
        self.assertTrue(copy.endswith(self.main.read_text()))
        self.assertIn("vendor/Sensor@^1.2.3", (self.output / "platformio.ini").read_text())

    def test_reject_scripts(self):
        self.ini.write_text(self.ini.read_text() + "extra_scripts = pre:build.py\n")
        with self.assertRaisesRegex(ValueError, "extra_scripts"):
            stage(self.source, self.output)

    def test_shared_wifi(self):
        self.main.write_text("void setup(){ WiFi.begin(); }")
        with self.assertRaisesRegex(ValueError, "standalone"):
            stage(self.source, self.output)

    def test_ambiguous(self):
        self.ini.write_text(self.ini.read_text() + "[env:second]\n")
        with self.assertRaisesRegex(ValueError, "Choose --env"):
            stage(self.source, self.output)


if __name__ == "__main__":
    unittest.main()
