"""Create the ZIP uploaded into the independent release backend."""
from base64 import b64decode
from json import loads
from pathlib import Path
from sys import argv
from zipfile import ZipFile, ZIP_STORED

repository = Path(argv[1]).resolve()
version = argv[2]
output = Path(argv[3]).resolve()
release = repository / "releases" / version
manifest = release / "manifest.json"
files = loads(b64decode(loads(manifest.read_bytes())["payload"]))["files"]

with ZipFile(output, "w", ZIP_STORED) as bundle:
    bundle.write(manifest, "manifest.json")
    bundle.write(release / f"DeskTools-Setup-{version}-x64.exe", "setup.exe")
    for digest in sorted({file["sha256"] for file in files}):
        relative = f"objects/{digest}"
        bundle.write(repository / relative, relative)
