# 简助手发布与维护

适用于 Windows x64 安装版及 Linux x64 发布后台。客户端从固定 HTTPS 地址获取签名目录。安装包、更新对象、插件包和后台分别由各自的构建命令输出。

## 官网更新与 CDN

官方源 `https://likeme.cc/desktools/downloads/` 的渠道目录始终从原站读取，检查签名、序号和有效期。带摘要的版本清单、增量对象、插件目录、图标和插件包优先请求 `https://dl.likeme.cc/desktools/downloads/` 下的相同路径。下载或校验失败时从原站重试一次，取消下载不会触发重试。完整安装器在交给浏览器前使用 HEAD 检查 CDN 的状态和大小。自建站默认仅使用原站，可在本地信任配置中指定以斜杠结尾的 HTTPS `cdnOrigin`。

CDN 支持随引导器 2 交付。安装版的更新助手位于版本目录外，原有引导器 1 只会从原站下载。新安装包默认发布 `MinBootstrap=2`，旧版用户需按提示运行一次新版完整安装器，随后可使用 CDN 增量更新。仅希望保留旧助手的兼容发布可显式传 `-MinBootstrap 1`。免安装版请重新获取包含新版助手的包，主程序仍沿用手动替换方式。

## Windows 构建

安装 VS 2022 或 VS 2026 的 x64 C++ 工作负载、CMake、Qt 6.8.3 MSVC x64、FFmpeg、Python、PowerShell 7、.NET 10 SDK、Inno Setup 6 和 Windows SignTool。若 Inno Setup 缺少 `Languages/ChineseSimplified.isl`，从[官方语言文件页面](https://jrsoftware.org/inno-setup/translations)取得简体中文语言文件，用 `-InnoChinese` 指定路径。

便携版和安装版使用同一份 Qt 暂存目录。构建时传入 `-ReleaseTrust` 会给便携版加入插件助手和发布公钥配置，便携版的插件存放在 `%LOCALAPPDATA%\DeskTools\Portable`。

本地环境配置、后台凭据、数据库备份及发布私钥放在仓库根目录的 `.local-env/`（已被 Git 忽略），不得加入提交。请限制该目录的访问和备份范围。

先在仓库以外生成两套信任材料。产物私钥保留在受控构建机，服务器使用产物公钥和独立的目录私钥。以下为从仓库根目录执行的命令。

```powershell
dotnet run --project distribution/Agent -- keygen C:\DeskToolsRelease\artifact
dotnet run --project distribution/Agent -- keygen C:\DeskToolsRelease\catalog
@{
  origin = 'https://example.com/desktools/downloads/'
  artifactKey = Get-Content -Raw C:\DeskToolsRelease\artifact.pub.pem
  catalogKey = Get-Content -Raw C:\DeskToolsRelease\catalog.pub.pem
  channel = 'preview'
} | ConvertTo-Json | Set-Content -Encoding utf8 C:\DeskToolsRelease\release-trust.json
```

完整安装 EXE 和后台上传 ZIP 生成在发布目录。`-Development` 生成预览或测试包。正式渠道使用公开可信的代码签名证书，指定 `-CertificateThumbprint` 和 `-SignTool`，并将信任配置的渠道设为 `stable`。

```powershell
./build.ps1 -QtRoot C:\Qt\6.8.3\msvc2022_64 -FFmpeg C:\Tools\ffmpeg.exe -Setup `
  -Version 1.0.0 -ReleaseRepository C:\DeskToolsRelease\repository `
  -ReleaseTrust C:\DeskToolsRelease\release-trust.json `
  -ArtifactKey C:\DeskToolsRelease\artifact.key.pem -NotesFile C:\DeskToolsRelease\notes.txt -Development

./distribution/build-plugins.ps1 -QtRoot C:\Qt\6.8.3\msvc2022_64 -Version 1.2.0 -MinHost 1.0.0 `
  -ReleaseRepository C:\DeskToolsRelease\repository -ArtifactKey C:\DeskToolsRelease\artifact.key.pem `
  -NotesFile C:\DeskToolsRelease\plugin-notes.txt
```

工具发布包 `DeskTools-<版本>-release.zip` 在后台「工具版本」上传。插件分别上传 `plugins/<ID>/<版本>/manifest.json` 和 `plugin.zip`，并创建同 ID 的插件目录条目。可以在不同的构建中复用同一个发布目录，使相同的更新对象只保存一次。已经验证的版本号对应固定构建，重发改动使用新版本号。

文件快速搜索插件的 ZIP 包包含独立 Qt 运行时。早期的文件快速搜索安装包仍可在新版主程序中校验并打开，由主程序显示同一套搜索窗口。自动索引本地固定磁盘，默认跳过系统目录和常见开发依赖、缓存目录。自定义排除目录随插件数据保留。

### 内置截图 OCR

便携版和安装版都随主程序分发离线识别引擎。`build.ps1` 默认从仓库根目录下的 `.local-env/ocr-runtime` 读取，也可传入 `-OcrRuntime C:\DeskToolsRelease\ocr-runtime`。构建时只将运行文件、模型和许可材料复制到主程序旁的 `ocr` 目录。已有的 OCR 插件运行目录可直接用作构建输入。

将支持 PNG 输入的 Windows x64 Tesseract 的 `tesseract.exe` 和运行所需的 DLL 放在同一个目录，将 `chi_sim.traineddata` 和 `eng.traineddata` 放入其 `tessdata` 子目录，并把引擎、依赖和模型的再分发材料放入 `licenses` 子目录。可使用 [tessdata_fast](https://github.com/tesseract-ocr/tessdata_fast) 语言模型。

以下命令仅用于维护旧版客户端的 `screenshot-ocr` 功能扩展。新版客户端只为已安装的旧插件提供卸载入口。

```powershell
./distribution/build-ocr-plugin.ps1 -RuntimeDirectory C:\DeskToolsRelease\ocr-runtime -Version 1.0.0 -MinHost 1.0.8 `
  -ReleaseRepository C:\DeskToolsRelease\repository -ArtifactKey C:\DeskToolsRelease\artifact.key.pem
```

将生成的 `plugins/screenshot-ocr/1.0.0/manifest.json` 和 `plugin.zip` 上传到对应的插件目录条目。

### 桌面日历插件

目录 ID 使用 `calendar`，名称使用「日历」。插件使用 Windows 10 版本 1903 起提供的系统 ICU。在 Windows x64 构建机上，可单独构建并打包。

```powershell
./distribution/build-calendar-plugin.ps1 -QtRoot C:\Qt\6.8.3\msvc2022_64 -Version 1.0.2 `
  -ReleaseRepository C:\DeskToolsRelease\repository -ArtifactKey C:\DeskToolsRelease\artifact.key.pem
```

将 `plugins/calendar/1.0.2/` 中的签名清单和 ZIP 上传到同 ID 条目。日历随宿主主题启动。解锁时可从桌面日历任意位置拖动，点击日期和控件仍可操作。锁定时鼠标可穿过日历本体，悬停后可点击解锁图标。托盘菜单也可以解锁、调整外观、移出桌面或退出插件。「桌面外观」从日历侧边展开，可设置背景色、背景图、文字颜色和透明度。桌面工具栏共用日历背景。背景图会复制到插件数据目录。节气日期、放假和补班标记随插件版本更新，当前内置 2026 和 2027 年数据。

## 独立后台部署

1. 使用 .NET 10 SDK 和 Node.js 22.12+（或 Node.js 24 LTS）构建自包含 Linux 版本。`dotnet publish` 会按锁文件安装依赖、检查 TypeScript 并打包 React 后台。将完整输出安装到 `/opt/desktools-admin/<版本>`，设置 `/opt/desktools-admin/current` 指向该目录，确保 `Admin` 可执行。
2. 创建权限独立的 `desktools-release` 系统账号。创建 `/srv/desktools/public` 和 `/srv/desktools/private`，由服务账号持有。公开目录权限 `0755`，私有目录与上传缓存权限 `0700`。将 `artifact.pub.pem` 和 `catalog.key.pem` 放入私有目录，目录私钥权限 `0600`。
3. 首次启动前，以服务账号设置环境变量 `Release__Root=/srv/desktools`，执行 `Admin operator bootstrap <账号> <密码文件>` 后移除初始密码文件。通过 systemd 启动 `deploy/desktools-admin.service`。
4. 将 `deploy/downloads.nginx.conf` 和 `deploy/admin.nginx.conf` 分别包含到下载站与管理站的 TLS `server`。先运行 `nginx -t`，成功后重载。站点使用现有证书，管理后台只监听回环接口。
5. 登录后上传并校验产物，先发布到预览渠道。验证完成后再选择正式渠道。维护者可准备产物与目录草稿，管理员可发布、撤回、回退和重置账号。

```sh
dotnet publish distribution/Admin -c Release -r linux-x64 --self-contained true
```

部署时可通过 `Admin operator tool <发布包>`、`Admin operator plugin <清单> <插件 ZIP>` 导入产物。操作本地数据库的维护命令在后台服务停止时运行。恢复时一并还原 SQLite 快照、已验证文件和发布签名材料，并确保渠道序号高于客户端已接受的序号。用 `Admin operator backup <新数据库文件>` 生成 SQLite 在线快照，再将产物和快照复制到独立存储。单独保管签名私钥及异地备份的访问权限。

## 验证

```powershell
dotnet build distribution/Agent -c Release
dotnet build distribution/Admin -c Release
python distribution/tests/verify_release.py --dotnet (Get-Command dotnet).Source
```

集成验证通过实际 CLI、后台入口和管理 API 检查签名元数据、只下载变化对象、断点续传、启动失败回退、插件生命周期、管理员认证和维护者权限。桌面工具的现有 CMake 测试沿用根目录 README 中的方法。
