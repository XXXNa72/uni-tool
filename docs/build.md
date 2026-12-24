# 构建与测试

在 Windows x64 上准备以下开发工具。

- 支持 C++20 的 MSVC 工具集，包含 x64 和 x86 两种目标架构。本地验证使用 Visual Studio 2022 的 MSVC 14.33
- Windows SDK
- Qt 6.5 或更高版本的 MSVC x64 开发包，包含 Qt Widgets

打开 Visual Studio 的 x64 开发者 PowerShell，进入仓库根目录。以下命令中的 Qt 路径请按实际安装位置替换。

## 使用 PowerShell 脚本

```powershell
.\build.ps1 -Test -QtDir 'D:\Qt\6.5.3\msvc2019_64'
```

测试通过后，脚本会将 `uni-tool.exe` 和运行依赖放到仓库根目录。移动程序时，请保留同目录的 Qt DLL、`qt.conf` 和 `plugins` 文件夹。只想编译和测试时，可加上 `-SkipDeploy`。

## 使用 CMake 和 Ninja

安装 CMake 3.20 或更高版本及 Ninja 后，在 x64 开发者 PowerShell 中使用 `windows-release` 预设。若 Qt 已放在项目下的 `Qt/6.5.3/msvc2019_64`，可以省略 `-DCMAKE_PREFIX_PATH`。

```powershell
cmake --preset windows-release -DCMAKE_PREFIX_PATH=D:/Qt/6.5.3/msvc2019_64
cmake --build --preset windows-release
ctest --preset windows-release
```

程序输出到 `build/windows-release/uni-tool.exe`。同目录的 `compile_commands.json` 可供 clangd 读取。只构建应用时，在第一条命令中加上 `-DBUILD_TESTING=OFF`，并跳过最后一条命令。

若未找到本地游戏目录，测试会跳过依赖该目录的集成检查。游戏运行时会跳过写入测试。

## C++20 的使用

- 曲库、定数索引、资源扫描、截图保存和批量操作共用 `ui::AsyncTask<T>`。工作线程通过 `std::promise` 写入结果或异常，用 `Qt::QueuedConnection` 通知主线程取回结果。进度更新合并后投递，每个任务最多保留一条待处理的进度通知。
- 曲库读取会在后台检查模组配置和版本兼容性。定数索引只保留封面路径、乐曲编号和定数的副本。刷新时无需等旧索引退出，也无需等截图写完。切换目录后，旧截图仍保存在原目录中。
- 点击「取消读取」或「取消扫描」后可以立即重试。旧任务的进度和结果会被丢弃。工作线程通过 `std::stop_token` 在文件读取之间检查取消请求，已经开始的单次读取可能稍后才返回。
- 资源扫描沿用 Qt 线程池，其他任务由 `std::jthread` 执行。后台回收线程与资源扫描使用不同的队列。收进托盘会保留运行中的任务，退出程序时会等待后台任务收尾。批量写入期间不能取消，确保备份、校验或回滚能完成。
- 音频表解析用 `std::span` 和 `std::string_view` 引用原始缓冲区，先校验区间再取子视图。谱面预览用 `std::ranges` 查询变速点并稳定排序同一时刻的音符。

## 首次运行

双击 `uni-tool.exe`，选择本地游戏目录或其中的 `bin` 文件夹。工具会读取曲库，不会自动启动游戏。

首次使用控制器时，进入「机台设置 → 游戏启动 → 选择驱动」，点击「选择本地文件」，找到控制器厂商提供的 DLL。请确认驱动来源和适用型号。游戏目录中已有的驱动可以直接从候选列表选择。

点击「确认选择」，再点击右上角的「保存更改」。工具会先备份配置，再将所选 DLL 复制到 `segatools.ini` 所在的 `bin` 目录，配置里只写文件名。同名且内容相同的驱动会直接复用，内容不同时会给新文件加上编号。原文件和其他外设设置会保留。

新驱动在下次启动游戏时生效。恢复备份会还原配置，已导入的驱动仍会保留，方便以后切换。若驱动还需要其他配套文件，请按厂商说明安装。

程序旁的 `.local` 文件夹保存本机设置和备份，可能包含明文机台号，请勿随程序分发。
