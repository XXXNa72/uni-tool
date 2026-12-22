# uni-tool

面向某滑条音游的 Windows 桌面工具，用于管理本地曲库、预览谱面和调整机台配置。使用 C++17 和 Qt 6 Widgets 开发。

## 功能

- 浏览本地曲库、扩展包和截图。按曲名、艺术家或 ID 搜索乐曲，可同时按等级、分类和数据包筛选。
- 在搜索框输入 `Lv13` 或 `13+` 精确匹配谱面等级。单独输入 `13` 仍按曲名、艺术家或 ID 搜索。
- 双击难度预览谱面，在全曲和分栏视图间切换。点击音符密度图可跳到指定片段，查看 BPM 和判定区间。
- 按毫秒调整单曲音频的播放起点，延迟播放或跳过开头，保留原始音轨。
- 管理机台设置、模组和启动项，保存前可预览更改。
- 在「机台设置」中导入或切换控制器驱动，保存时将所选 DLL 复制到游戏配置文件所在目录。
- 分别调整目押和音押的判定偏移，在游戏内显示谱面定数。
- 修改文件前自动备份，也可手动创建备份，按批次恢复。

[查看谱面预览示例](docs/images/sample_chart.webp) · [首次运行](docs/build.md#首次运行)

## 开发

需要 Windows x64、Windows SDK、MSVC（x64 和 x86 工具集）及 Qt 6.5 或更高版本的 MSVC x64 开发包。

在 Visual Studio 的 x64 开发者 PowerShell 中进入仓库根目录，将 Qt 路径替换为本机安装路径。

```powershell
.\build.ps1 -Test -QtDir 'D:\Qt\6.5.3\msvc2019_64'
```

测试通过后，脚本会将 `uni-tool.exe` 和运行依赖放到仓库根目录。只编译和测试时可加上 `-SkipDeploy`。使用 CMake 和 Ninja 的步骤见[构建与测试](docs/build.md)。

## 项目结构

- [`src/app`](src/app) 和 [`src/ui`](src/ui) 负责程序启动、主窗口和通用控件。
- [`src/core`](src/core) 负责目录识别、配置读写、备份与恢复。
- [`src/features`](src/features) 包含曲库、谱面预览、音频调整、机台设置和模组等功能。
- [`src/runtime`](src/runtime) 包含 32 位运行时组件，负责接收并应用主程序传入的判定偏移。
- [`tests`](tests) 包含单元测试、界面测试、集成测试和运行时组件测试。

## 用户数据

`uni-tool.exe` 同目录下的 `.local/` 保存游戏目录、启动项、界面偏好和本机模组设置。自动和手动备份都存放在 `.local/backups/`。

备份可能包含明文机台号。分享程序时请排除整个 `.local/` 目录。

## 发布

使用上面的 PowerShell 脚本完成构建后，在仓库根目录打包便携版。

```powershell
$files = 'uni-tool.exe', 'Qt6Core.dll', 'Qt6Gui.dll', 'Qt6Widgets.dll',
         'qt.conf', 'plugins', 'THIRD-PARTY-NOTICES.txt'
Compress-Archive -LiteralPath $files -DestinationPath .\build\uni-tool-windows-x64.zip
```

解压后保留目录结构，双击 `uni-tool.exe` 即可启动。

## 第三方声明

依赖库、参考项目和美术素材的来源及许可信息见 [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt)。
