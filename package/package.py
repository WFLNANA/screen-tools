"""Bundle the Windows deployment into one offline executable."""
from pathlib import Path
import hashlib, json, sys, tempfile, subprocess, zipfile, os

stage, destination, *extras = (Path(arg).resolve() for arg in sys.argv[1:])
files = {file.relative_to(stage).as_posix(): file for file in stage.rglob("*") if file.is_file()}
files["简助手.exe"] = files.pop("ScreenDesk.exe")
for file in extras:
    files[file.name] = file
if destination.name.casefold() == "简助手-免安装测试版.exe":
    required = ("UpdateHelper.exe", "release-trust.json")
    if any(name not in files or not files[name].is_file() or files[name].stat().st_size == 0 for name in required):
        raise SystemExit("免安装测试版缺少插件助手或发布配置。请使用 build.ps1 并传入预览渠道的 -ReleaseTrust。")
    try:
        trust = json.loads(files["release-trust.json"].read_text(encoding="utf-8-sig"))
    except (OSError, UnicodeError, json.JSONDecodeError):
        raise SystemExit("免安装测试版的发布配置不是有效的 JSON。") from None
    if not isinstance(trust, dict) or trust.get("channel") != "preview":
        raise SystemExit("免安装测试版须使用预览渠道发布配置。")
    if not all(isinstance(trust.get(key), str) and trust[key].strip() for key in ("origin", "artifactKey", "catalogKey")):
        raise SystemExit("免安装测试版的发布配置缺少下载站或签名公钥。")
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

