# 屏幕工具

双击发布的 `屏幕工具.exe` 打开面板。Windows x64 版自带 Qt 和 FFmpeg。启动器将经 SHA-256 校验的组件释放至当前用户的 `%LOCALAPPDATA%\DeskTools\Runtime`。关闭面板会保留托盘图标，托盘菜单中的「退出」会关闭应用并尝试恢复由它修改的显示颜色。

| 功能 | 操作 |
| --- | --- |
| 区域 / 全屏截图 | 在「截图」页选择范围。编辑器支持矩形、箭头、文字、撤销、复制和保存 PNG。Ctrl+Alt+A 进入区域截图，Esc 取消选区。 |
| 区域 / 全屏录屏 | 在「录屏」页选择系统声音和麦克风，点击录制。Ctrl+Alt+R 开始区域录制或结束当前录制。完成后可播放 MP4。 |
| 护眼 | 分别开启防蓝光或文档绿。防蓝光有五档，可设置跨午夜时段。关闭、退出或点击「恢复原色」可恢复工具管理的颜色。 |
| 恢复录像 | 选择录制时使用的保存目录，打开「录屏 → 恢复中断录像」。已写入磁盘的 MKV 数据和可用音轨可重新导出。 |

默认输出位置为当前用户「视频」下的「屏幕工具」，可在面板底部更改。工作进程在所选目录的 `.desk-recordings` 中暂存视频和未压缩音频，成功发布 MP4 后移除该次录制的临时文件。录制时需为临时数据和最终 MP4 预留空间。实际采集帧率取决于设备性能。

## 从源码构建

准备 Visual Studio 2022 的 x64 C++ 工具、Windows SDK、CMake、Qt 6.8.3 MSVC x64、Python 3 和带 gdigrab、libx264、AAC 的 FFmpeg。打包使用 Windows .NET Framework 4.x 的 C# 编译器。构建机运行 PowerShell 7：

```powershell
./build.ps1 -QtRoot C:\SDK\Qt\6.8.3\msvc2022_64 -FFmpeg C:\Tools\ffmpeg.exe
```

源码按截图、录屏工作进程、WASAPI 采集和显示控制拆分。测试目标通过 CMake 选项 `DESK_TESTS=ON` 启用。`DisplayTests` 使用模拟显示设备；`DeskTests <空的临时输出目录>` 在交互式 Windows 桌面验证色块、选区取消和媒体导出。运行测试时把 Qt 的 bin 与平台插件配置好，并把 ffmpeg.exe 放在测试程序旁。第三方组件说明位于 `package/licenses`。
