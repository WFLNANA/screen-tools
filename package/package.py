"""Bundle the Windows deployment into one offline executable."""
from pathlib import Path
import hashlib, sys, tempfile, subprocess, zipfile, os

stage, destination, *extras = (Path(arg).resolve() for arg in sys.argv[1:])
files = {file.relative_to(stage).as_posix(): file for file in stage.rglob("*") if file.is_file()}
files["简助手.exe"] = files.pop("ScreenDesk.exe")
for file in extras:
    files[file.name] = file
here = Path(__file__).resolve().parent
with tempfile.TemporaryDirectory() as work:
    work = Path(work)
    archive, manifest = work / "payload.zip", work / "manifest.txt"
    entries = []
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED, compresslevel=7) as z:
        for name, file in sorted(files.items()):
            entries.append(hashlib.sha256(file.read_bytes()).hexdigest() + " " + name)
            z.write(file, name)
    manifest.write_bytes(("\n".join(entries) + "\n").encode())
    csc = Path(os.environ["WINDIR"]) / "Microsoft.NET/Framework64/v4.0.30319/csc.exe"
    subprocess.run([str(csc), "/nologo", "/codepage:65001", "/optimize+", "/platform:x64", "/target:winexe", "/win32icon:" + str(here/"app.ico"),
        "/r:System.IO.Compression.dll", "/r:System.Windows.Forms.dll", "/out:" + str(destination),
        "/resource:" + str(archive) + ",payload", "/resource:" + str(manifest) + ",manifest", str(here/"Launcher.cs")], check=True)

