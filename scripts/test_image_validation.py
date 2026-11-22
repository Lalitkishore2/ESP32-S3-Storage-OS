"""Exercise image corruption checks against the firmware produced by CI."""
import argparse
from pathlib import Path

from validate_build import validate_image


def expect_rejection(image, offset, error_text):
    corrupt = bytearray(image)
    corrupt[offset] ^= 1
    try:
        validate_image(corrupt, "corrupted test image")
    except SystemExit as error:
        if error_text in str(error):
            return
        raise AssertionError(f"Wrong validation failure: {error}") from error
    raise AssertionError(f"Corruption at byte {offset} passed validation")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    path = parser.parse_args().image
    image = path.read_bytes()
    validate_image(image, path.name)
    expect_rejection(image, 32, "image checksum")
    expect_rejection(image, -1, "SHA-256 trailer")
    print(f"PASS {path.name}: payload and digest corruption rejected")
