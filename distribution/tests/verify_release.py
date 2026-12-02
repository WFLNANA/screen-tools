"""Exercise the release CLI, HTTP client and Razor admin through their normal interfaces."""
import argparse
from http.cookiejar import CookieJar
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from tempfile import TemporaryDirectory
from urllib.error import HTTPError
from urllib.parse import urlencode
from urllib.request import HTTPCookieProcessor, Request, build_opener
import base64
import json
import os
import re
import shutil
import socket
import subprocess
import threading
import time

parser = argparse.ArgumentParser()
parser.add_argument("--dotnet", required=True)
parser.add_argument("--skip-admin-page", action="store_true")
options = parser.parse_args()
root = Path(__file__).resolve().parents[1]
agent = root / "Agent/bin/Release/net10.0/UpdateHelper.dll"
admin = root / "Admin/bin/Release/net10.0/Admin.dll"


def run(binary, *args, environment=None, success=True):
    result = subprocess.run([options.dotnet, str(binary), *map(str, args)], env=environment,
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE, encoding="utf-8", timeout=90)
    assert (result.returncode == 0) == success, (args, result.returncode, result.stdout, result.stderr)
    return result.stdout


class Feed(SimpleHTTPRequestHandler):
    requests = []

    def send_head(self):
        self.requests.append((self.path, self.headers.get("Range")))
        partial = self.headers.get("Range")
        if partial:
            path = Path(self.translate_path(self.path))
            offset = int(partial.split("=")[1][:-1])
            content = path.read_bytes()
            self.send_response(206)
            self.send_header("Content-Range", f"bytes {offset}-{len(content) - 1}/{len(content)}")
            self.send_header("Content-Length", str(len(content) - offset))
            self.end_headers()
            from io import BytesIO
            return BytesIO(content[offset:])
        return super().send_head()

    def log_message(self, *_):
        pass


def checked_installation(temp, public, files, setup, operator):
    app = temp / "client/App"
    shutil.copytree(agent.parent, app)
    installed_agent = app / agent.name
    state = app / "install-state.json"
    shutil.copytree(files, app / "versions/1.0.0")
    run(installed_agent, "register", "1.0.0")
    assert json.loads(state.read_text())["current"] == "1.0.0"

    server = ThreadingHTTPServer(("127.0.0.1", 0), lambda *a, **kw: Feed(*a, directory=public, **kw))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    try:
        (app / "release-trust.json").write_text(json.dumps({
            "origin": f"http://127.0.0.1:{server.server_port}/", "allowLoopbackHttp": True,
            "artifactKey": (temp / "artifact.pub.pem").read_text(),
            "catalogKey": (temp / "catalog.pub.pem").read_text()
        }))
        result = lambda *args, **kw: json.loads(run(installed_agent, *args, **kw).strip().splitlines()[-1])
        stable = public / "catalog/stable.json"
        authentic = stable.read_bytes()
        tampered = json.loads(authentic)
        tampered["signature"] = base64.b64encode(bytes(64)).decode()
        stable.write_text(json.dumps(tampered))
        assert not result("check", success=False)["ok"]
        stable.write_bytes(authentic)
        update = result("check")
        assert update["version"] == "1.1.0" and update["download"] > 0
        assert not any(path.startswith("/objects/") for path, _ in Feed.requests)
        # Prime a partial file with an exact prefix so the next GET must use Range.
        signed = json.loads((public / "releases/1.1.0/manifest.json").read_bytes())
        files_in_release = json.loads(base64.b64decode(signed["payload"]))["files"]
        changed = next(item for item in files_in_release if item["path"] == "ScreenDesk.exe")
        digest = changed["sha256"]
        packed = public / "objects" / digest
        partial = app / "Data/Cache/downloads" / (digest + ".partial")
        partial.parent.mkdir(parents=True)
        partial.write_bytes(packed.read_bytes()[:9])
        assert result("prepare")["ready"]
        objects = [(path, header) for path, header in Feed.requests if path.startswith("/objects/")]
        assert objects == [(f"/objects/{digest}", "bytes=9-")], objects
        staged = app / "versions/1.1.0"
        assert (staged / "unchanged.dll").read_bytes() == (files / "unchanged.dll").read_bytes()
        assert not (staged / "removed.txt").exists()
        assert json.loads(state.read_text())["current"] == "1.0.0"

        # The fixture intentionally exits before acknowledging the new start.
        if os.name == "nt":
            operator("tool-state", "stable", "withdraw", "1.1.0")
            assert not result("apply", str(2**31 - 1), success=False)["ok"]
            assert json.loads(state.read_text())["current"] == "1.0.0"
            operator("publish-tool", "stable", "1.1.0")
            run(installed_agent, "apply", str(2**31 - 1))
            assert json.loads(state.read_text())["current"] == "1.0.0"

        rows = result("plugins", "1.0.0", "online")["plugins"]
        assert len(rows) == 1 and rows[0]["installed"] is None and rows[0]["available"] == "1.0.0"
        assert rows[0]["notes"] == "新增文件搜索。"
        result("plugin-install", "1.0.0", "sample", "1.0.0")
        if os.name == "nt":
            operator("publish-tool", "stable", "1.2.0")
            assert result("prepare")["ready"]
            run(installed_agent, "apply", str(2**31 - 1))
            installation = json.loads(state.read_text())
            assert installation == {"current": "1.2.0", "previous": "1.0.0", "pending": None}, installation
    finally:
        server.shutdown()
        server.server_close()
    assert result("plugins", "1.0.0", "offline")["plugins"][0]["installed"] == "1.0.0"
    opened = result("plugin-open", "1.0.0", "sample")
    assert Path(opened["dataDir"]).is_relative_to(app / "Data/Plugins")
    assert Path(opened["program"]).read_bytes() == (setup / "Sample.exe").read_bytes()
    Path(opened["dataDir"], "settings.txt").write_text("keep")
    result("plugin-uninstall", "1.0.0", "sample", "keep")
    assert Path(opened["dataDir"], "settings.txt").exists()
    assert result("plugins", "1.0.0", "offline")["plugins"] == []


def admin_pages(environment):
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        port = sock.getsockname()[1]
    settings = environment | {"ASPNETCORE_ENVIRONMENT": "Development", "ASPNETCORE_URLS": f"http://127.0.0.1:{port}",
                              "Release__PathBase": "/desktools/admin"}
    host = f"http://127.0.0.1:{port}/desktools/admin"
    with subprocess.Popen([options.dotnet, str(admin)], env=settings, cwd=admin.parents[3],
                          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) as process:
        session = build_opener(HTTPCookieProcessor(CookieJar()))
        try:
            for attempt in range(80):
                try:
                    login = session.open(host + "/Login", timeout=2).read().decode("utf-8")
                    break
                except (OSError, HTTPError):
                    if process.poll() is not None or attempt == 79:
                        raise
                    time.sleep(.1)
            token = re.search('name="__RequestVerificationToken" type="hidden" value="([^"]+)"', login).group(1)
            form = urlencode({"user": "admin", "password": "test-only-release-password", "__RequestVerificationToken": token})
            page = session.open(Request(host + "/Login", data=form.encode())).read().decode("utf-8")
            assert "已验证版本" in page and "1.1.0" in page
            from html import unescape
            from urllib.parse import parse_qs, urlsplit

            links = {}
            for raw_href in re.findall(r'<a class="nav-link"[^>]*href="([^"]+)"', page):
                href = unescape(raw_href)
                target = urlsplit(href)
                assert target.path == "/desktools/admin/workspace", href
                links[parse_qs(target.query)["tab"][0]] = href
            assert set(links) == {"tool", "catalog", "versions", "history", "users"}
            listing = session.open(f"http://127.0.0.1:{port}" + links["catalog"]).read().decode("utf-8")
            assert "所选渠道预览" in listing and "sample" in listing
            assert '<template data-dialog-template="upload">' in listing
            assert not re.search(r'<dialog\b[^>]*\bopen=', listing)
            base = f"http://127.0.0.1:{port}/desktools/admin/workspace?"
            for query, heading in (
                ("tab=catalog&dialog=plugin", "新建插件"),
                ("tab=catalog&dialog=plugin&edit=sample", "编辑插件"),
                ("tab=versions&dialog=upload&plugin=sample", "更新插件版本"),
                ("tab=catalog&channel=preview&q=sample&dialog=upload&plugin=sample", "更新插件版本"),
            ):
                view = unescape(session.open(base + query).read().decode("utf-8"))
                assert 'class="management-dialog"' in view and heading in view
                if query.endswith("plugin=sample"):
                    assert 'name="id" value="sample"' in view
                if query.startswith("tab=catalog&channel=preview"):
                    close_url = re.search(r'data-close-url="([^"]+)"', view).group(1)
                    assert parse_qs(urlsplit(close_url).query) == {
                        "tab": ["catalog"], "channel": ["preview"], "q": ["sample"]
                    }
            try:
                session.open(Request(host + "/", data=b"operation=refresh"))
                raise AssertionError("POST without antiforgery token accepted")
            except HTTPError as error:
                assert error.code == 400
        finally:
            process.terminate()
            process.wait(timeout=10)


with TemporaryDirectory(prefix="desktools-release-") as workspace:
    temp = Path(workspace)
    repo = temp / "repository"
    public = temp / "server/public"
    private = temp / "server/private"
    private.mkdir(parents=True)
    run(agent, "keygen", temp / "artifact")
    run(agent, "keygen", private / "catalog")
    shutil.copyfile(private / "catalog.pub.pem", temp / "catalog.pub.pem")
    shutil.copyfile(temp / "artifact.pub.pem", private / "artifact.pub.pem")
    environment = os.environ | {"Release__Root": str(temp / "server")}
    password = temp / "admin-password"
    password.write_text("test-only-release-password")
    command = lambda *args, **kw: run(admin, "operator", *args, environment=environment, **kw)
    command("bootstrap", "admin", password)

    for version in ("1.0.0", "1.1.0", "1.2.0"):
        stage = temp / version
        stage.mkdir()
        if os.name == "nt":
            fixture = stage / "fixture.cs"
            start = "return 0;" if version == "1.0.0" else "return 3;"
            if version == "1.2.0":
                start = ('System.IO.File.WriteAllText(System.Environment.GetEnvironmentVariable("DESKTOOLS_READY_PATH"),'
                         ' System.Environment.GetEnvironmentVariable("DESKTOOLS_READY_TOKEN"));'
                         ' System.Threading.Thread.Sleep(1000); return 0;')
            fixture.write_text("internal static class App { static int Main() { " + start + " } }")
            csc = Path(os.environ["WINDIR"]) / "Microsoft.NET/Framework64/v4.0.30319/csc.exe"
            subprocess.run([str(csc), "/nologo", "/target:winexe", f"/out:{stage / 'ScreenDesk.exe'}", str(fixture)], check=True)
            fixture.unlink()
        else:
            (stage / "ScreenDesk.exe").write_text(version)
        (stage / "unchanged.dll").write_bytes(b"kept unchanged" * 10000)
        if version == "1.0.0":
            (stage / "removed.txt").write_text("only in old version")
        # A synthetic installer isolates release behavior from the real Inno compiler.
        installer = temp / "offline.exe"
        installer.write_text(f"installer fixture {version}")
        notes = temp / "notes.txt"
        notes.write_text("notes")
        run(agent, "pack-tool", stage, repo, version, notes, "1")
        run(agent, "seal-tool", repo, version, installer, temp / "artifact.key.pem")
        bundle = temp / f"{version}.zip"
        subprocess.run([os.sys.executable, str(root / "Installer/bundle.py"), str(repo), version, str(bundle)], check=True)
        command("tool", bundle)
        if version != "1.2.0":
            command("publish-tool", "stable", version)
    command("tool", bundle, success=False)

    plugin = temp / "plugin"
    plugin.mkdir()
    (plugin / "Sample.exe").write_bytes(b"plugin fixture")
    (plugin / "plugin.json").write_text("{}")
    plugin_notes = temp / "plugin-notes.txt"
    plugin_notes.write_text("新增文件搜索。", encoding="utf-8")
    run(agent, "pack-plugin", plugin, repo, "sample", "1.0.0", "Sample.exe", "1.0.0", "-",
        temp / "artifact.key.pem", plugin_notes)
    signed_plugin = repo / "plugins/sample/1.0.0"
    command("listing", "sample", "样例插件", "描述", "文件工具")
    command("plugin", signed_plugin / "manifest.json", signed_plugin / "plugin.zip")
    command("publish-plugin", "stable", "sample", "1.0.0")
    command("listing", "sample", "不同的草稿名称", "描述", "文件工具")
    command("publish-tool", "stable", "1.1.0")
    index = json.loads(base64.b64decode(json.loads((public / "catalog/stable.json").read_bytes())["payload"]))
    assert json.loads((public / index["plugins"]["path"]).read_bytes())["plugins"][0]["name"] == "样例插件"
    command("backup", temp / "backup.db")
    assert (temp / "backup.db").is_file()
    checked_installation(temp, public, temp / "1.0.0", plugin, command)
    if not options.skip_admin_page:
        admin_pages(environment)
print("Verified signed metadata, differential download with Range, rollback, plugin lifecycle and admin authentication.")
