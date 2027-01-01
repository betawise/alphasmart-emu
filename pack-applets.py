"""Create first-boot bundles from the published BetaWise v0.3 ZIP."""

import hashlib
import sys
from pathlib import Path
from zipfile import ZipFile

RELEASE_SHA256 = "93799709104b0536ff099a922d3fcc72614f3e1dd312b6fb71c45f0417a840c7"

COMMON = (
    "DebugTool.OS3KApp",
    "HelloWorld.OS3KApp",
    "MicroPython-extra.OS3KApp",
)
MODELS = {
    "3000": (0x0B8000, COMMON),
    # The conservative Neo budget accommodates either supported SmallROM.
    "Neo": (0x180000, (*COMMON, "NeoFontTerminal.OS3KApp", "UCBLogo.OS3KApp")),
    "Neo2": (0x18FC00, (*COMMON, "NeoFontTerminal.OS3KApp", "UCBLogo.OS3KApp")),
}


def main():
    source = Path(sys.argv[1])
    output = Path(sys.argv[2])
    if hashlib.sha256(source.read_bytes()).hexdigest() != RELEASE_SHA256:
        raise ValueError("Archive does not match the published BetaWise v0.3 ZIP")
    with ZipFile(source) as archive:
        for model, (capacity, names) in MODELS.items():
            applets = []
            ids = set()
            for name in names:
                matches = [entry for entry in archive.namelist()
                           if Path(entry).name.lower() == name.lower()]
                if len(matches) != 1:
                    raise ValueError(f"Expected one release asset named {name}")
                data = archive.read(matches[0])
                applet_id = int.from_bytes(data[0x14:0x16], "big")
                if (len(data) < 26 or len(data) % 2
                        or data[:4] != bytes.fromhex("c0ffeead")
                        or int.from_bytes(data[4:8], "big") != len(data)
                        or data[-4:] != bytes.fromhex("cafefeed")
                        or applet_id in ids):
                    raise ValueError(f"Invalid or duplicate applet: {name}")
                ids.add(applet_id)
                applets.append(data)
            bundle = b"".join(applets)
            if len(bundle) > capacity:
                raise ValueError(f"Applet bundle exceeds {model} flash capacity")
            (output / f"{model}.os3kbundle").write_bytes(bundle)


if __name__ == "__main__":
    main()
