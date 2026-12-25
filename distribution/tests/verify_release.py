"""Exercise the release CLI, HTTP client and React admin through their normal interfaces."""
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


def checked_portable_packaging(temp):
    stage = temp / "portable"
    stage.mkdir()
    (stage / "ScreenDesk.exe").write_bytes(b"desktop fixture")
    destination = temp / "简助手-免安装测试版.exe"
    original = b"existing complete portable test build"
    destination.write_bytes(original)
    pack = [os.sys.executable, str(root.parent / "package/package.py"), str(stage), str(destination)]

    def expect_rejection(message, *extras):
        result = subprocess.run(pack + list(map(str, extras)), capture_output=True, encoding="utf-8", timeout=30)
        assert result.returncode != 0 and message in result.stderr, result.stderr
        assert destination.read_bytes() == original

    expect_rejection("免安装测试版缺少插件助手或发布配置")
    helper = temp / "UpdateHelper.exe"
    helper.write_bytes(b"assistant fixture")
    trust = temp / "release-trust.json"
    trust.write_text(json.dumps({"channel": "stable"}), encoding="utf-8")
    expect_rejection("免安装测试版须使用预览渠道发布配置", helper, trust)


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

    catalog_requested = threading.Event()
    resume_catalog = threading.Event()
    pause_catalog = threading.Event()

    edge_requests = []

    class PausableFeed(Feed):
        def send_head(self):
            if self.path.startswith("/cdn/"):
                self.path = self.path[4:]
                edge_requests.append((self.path, self.headers.get("Range")))
                if self.path.endswith("/plugin.zip") or self.path.startswith("/objects/") and not self.headers.get("Range"):
                    # Same length, wrong contents. Only the digest/inflation check can catch it.
                    from io import BytesIO
                    length = Path(self.translate_path(self.path)).stat().st_size
                    self.send_response(200)
                    self.send_header("Content-Length", str(length))
                    self.end_headers()
                    return BytesIO(bytes(length))
            if pause_catalog.is_set() and self.path == "/catalog/stable.json":
                catalog_requested.set()
                resume_catalog.wait(timeout=10)
            return super().send_head()

    server = ThreadingHTTPServer(("127.0.0.1", 0), lambda *a, **kw: PausableFeed(*a, directory=public, **kw))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    try:
        (app / "release-trust.json").write_text(json.dumps({
            "origin": f"http://127.0.0.1:{server.server_port}/", "allowLoopbackHttp": True,
            "cdnOrigin": f"http://127.0.0.1:{server.server_port}/cdn/",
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
        assert (f"/objects/{digest}", "bytes=9-") in edge_requests
        assert not any(path.startswith("/catalog/") and path.endswith("stable.json") for path, _ in edge_requests)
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
        assert any(path.endswith("/plugin.zip") for path, _ in edge_requests)
        assert any(path.endswith("/plugin.zip") for path, _ in Feed.requests)
        pause_catalog.set()
        with subprocess.Popen([options.dotnet, str(installed_agent), "plugins", "1.0.0", "online"], stdout=subprocess.PIPE,
                              text=True, encoding="utf-8") as refresh:
            try:
                assert catalog_requested.wait(timeout=5), "refresh did not reach the paused catalog"
                assert result("plugin-open", "1.0.0", "sample")["ok"]
                assert refresh.poll() is None, "plugin did not open before refresh completed"
            finally:
                resume_catalog.set()
            output, _ = refresh.communicate(timeout=10)
            assert refresh.returncode == 0, output
            assert json.loads(output)["plugins"][0]["installed"] == "1.0.0"
        pause_catalog.clear()
        if os.name == "nt":
            operator("publish-tool", "stable", "1.2.0")
            assert result("prepare")["ready"]
            assert any(path.startswith("/objects/") and header is None for path, header in edge_requests)
            assert any(path.startswith("/objects/") and header is None for path, header in Feed.requests)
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


def admin_pages(environment, signed_plugin, new_plugin, tool_bundle, icon):
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        port = sock.getsockname()[1]
    settings = environment | {"ASPNETCORE_ENVIRONMENT": "Development", "ASPNETCORE_URLS": f"http://127.0.0.1:{port}",
                              "Release__PathBase": "/desktools/admin"}
    host = f"http://127.0.0.1:{port}/desktools/admin"
    with subprocess.Popen([options.dotnet, str(admin)], env=settings, cwd=admin.parents[3],
                          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) as process:
        session = build_opener(HTTPCookieProcessor(CookieJar()))

        def read(path, client=session):
            return json.load(client.open(host + "/api/" + path, timeout=15))

        def post(path, fields=None, token=None, client=session, status=200, files=None):
            data = urlencode(fields or {}).encode()
            headers = {"Content-Type": "application/x-www-form-urlencoded"}
            if files:
                boundary = "release-fixture-test-boundary"
                parts = []
                for name, value in (fields or {}).items():
                    parts.append(f'--{boundary}\r\nContent-Disposition: form-data; name="{name}"\r\n\r\n{value}\r\n'.encode())
                for name, file in files.items():
                    parts.append((f'--{boundary}\r\nContent-Disposition: form-data; name="{name}"; filename="{file.name}"\r\n'
                                  'Content-Type: application/octet-stream\r\n\r\n').encode() + file.read_bytes() + b'\r\n')
                data = b''.join(parts) + f'--{boundary}--\r\n'.encode()
                headers["Content-Type"] = f"multipart/form-data; boundary={boundary}"
            if token:
                headers["X-DeskTools-CSRF"] = token
            try:
                with client.open(Request(host + "/api/" + path, data=data, headers=headers), timeout=20) as response:
                    assert response.status == status, (path, response.status)
                    return json.load(response) if status == 200 else None
            except HTTPError as error:
                assert error.code == status, (path, error.code, error.read())

        try:
            for attempt in range(80):
                try:
                    shell = session.open(host + "/workspace?tab=catalog", timeout=2)
                    break
                except (OSError, HTTPError):
                    if process.poll() is not None or attempt == 79:
                        raise
                    time.sleep(.1)
            with shell:
                assert shell.url.startswith(host + "/Login?ReturnUrl=")
                document = shell.read().decode("utf-8")
            assets = re.findall(r'(?:src|href)="(/desktools/admin/ui/assets/[^\"]+)"', document)
            assert '<div id="root"></div>' in document and len(assets) == 2
            for asset in assets:
                with session.open(f"http://127.0.0.1:{port}" + asset, timeout=5) as response:
                    assert "immutable" in response.headers["Cache-Control"] and response.read(1)

            anonymous = read("session")
            assert anonymous["user"] is None and anonymous["csrf"]
            credentials = {"user": "admin", "password": "test-only-release-password"}
            post("login", credentials, status=400)
            post("login", dict(credentials, password="incorrect"), anonymous["csrf"], status=400)
            post("login", credentials, anonymous["csrf"], status=204)
            active = read("session")
            csrf = active["csrf"]
            assert active["user"] == "admin" and active["admin"]
            expected_tool = "1.2.0" if os.name == "nt" else "1.1.0"
            assert read("workspace?tab=tool")["currentTool"] == expected_tool
            assert read("workspace?tab=catalog")["plugins"][0]["latestVersion"] == "1.0.0"
            assert read("workspace?tab=versions&plugin=sample")["artifacts"][0]["live"]
            assert read("catalog-preview?channel=stable")[0]["name"] == "不同的草稿名称"
            assert read("workspace?tab=users")["accounts"] == [{"name": "admin", "role": "admin"}]

            post("operations/refresh", status=400)
            post("operations/tool-import", token=csrf, status=400, files={"bundle": tool_bundle})
            post("operations/plugin-import", {"id": "sample"}, csrf, status=400,
                 files={"manifest": signed_plugin / "manifest.json", "bundle": signed_plugin / "plugin.zip"})
            for version, action in (("1.1.0", "publish"), ("1.0.0", "rollback"), ("1.0.0", "withdraw")):
                post("operations/tool-publish?channel=preview", {"id": "tool", "version": version, "action": action}, csrf)
            assert not read("workspace?tab=tool&channel=preview")["currentTool"]
            assert read("workspace?tab=tool&channel=stable")["currentTool"] == expected_tool
            releases = read("workspace?tab=history&author=admin&publishedChannel=preview&outcome=ok")["operations"]
            assert len(releases) == 3 and all(item["result"] == "成功" for item in releases)

            post("operations/plugin-import?channel=preview", {"id": "sample"}, csrf,
                 files={"manifest": new_plugin / "manifest.json", "bundle": new_plugin / "plugin.zip"})
            assert read("workspace?tab=versions&channel=preview&plugin=sample")["artifacts"][0]["version"] == "1.0.1"
            for version, action in (("1.0.1", "publish"), ("1.0.0", "rollback"), ("1.0.0", "withdraw")):
                post("operations/plugin-publish?channel=preview", {"id": "sample", "version": version, "action": action}, csrf)
            assert read("catalog-preview?channel=preview") == []
            post("operations/refresh?channel=preview", token=csrf)

            fixture = {"id": "maintainer", "role": "maintainer", "password": "test-only-maintainer-password"}
            post("operations/user-save", fixture, csrf)
            maintainer = build_opener(HTTPCookieProcessor(CookieJar()))
            post("login", {"user": fixture["id"], "password": fixture["password"]},
                 read("session", maintainer)["csrf"], maintainer, status=204)
            maintainer_csrf = read("session", maintainer)["csrf"]
            post("operations/refresh", token=maintainer_csrf, client=maintainer, status=403)
            post("operations/user-save", fixture, maintainer_csrf, maintainer, status=403)
            try:
                read("workspace?tab=users", maintainer)
                raise AssertionError("Maintainer had access to account list")
            except HTTPError as error:
                assert error.code == 403
            post("operations/listing?channel=preview", {"id": "draft", "name": "Draft", "order": "0", "visible": "true"},
                 maintainer_csrf, maintainer)
            assert any(item["id"] == "draft" for item in read("workspace?tab=catalog")["plugins"])

            listing = {"id": "sample", "edit": "sample", "name": "不同的草稿名称", "order": "0", "visible": "true",
                       "iconColor": "#117744", "iconBackgroundColor": "#f2dfaa"}
            post("operations/listing", dict(listing, iconColor="green"), csrf, status=400)
            post("operations/listing", dict(listing, launchMode="invalid"), csrf, status=400)
            post("operations/listing", dict(listing, launchMode="host-feature"), csrf, status=400)
            post("operations/listing", dict(listing, launchMode="host-feature", usageHint="从工具箱使用扩展。"),
                 csrf, files={"icon": icon})
            sample = next(item for item in read("workspace?tab=catalog")["plugins"] if item["id"] == "sample")
            assert (sample["hasIcon"], sample["iconColor"], sample["iconBackgroundColor"]) == (True, "#117744", "#F2DFAA")
            assert (sample["launchMode"], sample["usageHint"]) == ("host-feature", "从工具箱使用扩展。")
            assert read("catalog-preview?channel=stable")[0]["launchMode"] == "host-feature"
            with session.open(host + "/api/plugins/sample/icon", timeout=15) as response:
                assert response.headers.get_content_type() == "image/png" and response.read() == icon.read_bytes()
            post("operations/listing", dict(listing, iconColor="", iconBackgroundColor=""), csrf)
            sample = next(item for item in read("workspace?tab=catalog")["plugins"] if item["id"] == "sample")
            assert sample["hasIcon"] and sample["iconColor"] is None and sample["iconBackgroundColor"] is None
            post("operations/listing", listing, csrf)
            post("operations/refresh?channel=stable", token=csrf)
            post("logout", token=csrf, status=204)
            assert read("session")["user"] is None
        finally:
            process.terminate()
            process.wait(timeout=10)


def checked_plugin_appearance(temp, public, icon):
    app = temp / "client/App"
    installed_agent = app / agent.name
    trust = app / "release-trust.json"
    result = lambda *args: json.loads(run(installed_agent, *args).strip().splitlines()[-1])
    with ThreadingHTTPServer(("127.0.0.1", 0), lambda *a, **kw: Feed(*a, directory=public, **kw)) as server:
        threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            settings = json.loads(trust.read_text())
            settings["origin"] = f"http://127.0.0.1:{server.server_port}/"
            settings.pop("cdnOrigin", None)
            trust.write_text(json.dumps(settings))
            row = result("plugins", "1.0.0", "online")["plugins"][0]
            assert (row["iconColor"], row["iconBackgroundColor"]) == ("#117744", "#F2DFAA")
            assert (row["launchMode"], row["usageHint"]) == ("host-feature", "从工具箱使用扩展。")
            cached = Path(row["iconFile"])
            assert cached.is_relative_to(app / "Data/Cache/plugin-icons") and cached.read_bytes() == icon.read_bytes()
            cached.write_bytes(bytes(len(icon.read_bytes())))
            row = result("plugins", "1.0.0", "online")["plugins"][0]
            assert Path(row["iconFile"]).read_bytes() == icon.read_bytes(), "Icon cache must verify the signed asset"
            result("plugin-install", "1.0.0", "sample", "1.0.0")
        finally:
            server.shutdown()
    offline = result("plugins", "1.0.0", "offline")["plugins"][0]
    assert offline["iconFile"] == str(cached) and offline["iconBackgroundColor"] == "#F2DFAA"
    assert offline["launchMode"] == "host-feature" and offline["usageHint"] == "从工具箱使用扩展。"


with TemporaryDirectory(prefix="desktools-release-") as workspace:
    temp = Path(workspace)
    checked_portable_packaging(temp)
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
        run(agent, "pack-tool", stage, repo, version, notes, "1" if version == "1.0.0" else "2")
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
    published = json.loads((public / index["plugins"]["path"]).read_bytes())["plugins"][0]
    assert published["name"] == "样例插件" and published["launchMode"] == "standalone"
    command("backup", temp / "backup.db")
    assert (temp / "backup.db").is_file()
    checked_installation(temp, public, temp / "1.0.0", plugin, command)
    if not options.skip_admin_page:
        run(agent, "pack-plugin", plugin, repo, "sample", "1.0.1", "Sample.exe", "1.0.0", "-",
            temp / "artifact.key.pem", plugin_notes)
        icon = temp / "appearance.png"
        icon.write_bytes(base64.b64decode("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR4nGM4oVHRAAAFDQHp4et5gQAAAABJRU5ErkJggg=="))
        admin_pages(environment, signed_plugin, repo / "plugins/sample/1.0.1", bundle, icon)
        checked_plugin_appearance(temp, public, icon)
print("Verified signed metadata, differential download, rollback, plugin appearance and lifecycle, and admin authentication.")
