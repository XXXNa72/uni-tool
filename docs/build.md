# 构建与测试

在 Windows x64 上准备以下开发工具。

- Visual Studio 的 MSVC 工具集，支持 C++17，包含 x64 和 x86 两种目标架构
- Windows SDK
- Qt 6.5 或更高版本的 MSVC x64 开发包，包含 Qt Widgets

打开 Visual Studio 的 x64 开发者 PowerShell，进入仓库根目录。以下命令中的 Qt 路径请按实际安装位置替换。

## 使用 PowerShell 脚本

```powershell
.\build.ps1 -Test -QtDir 'D:\Qt\6.5.3\msvc2019_64'
```

测试通过后，脚本会将 `uni-tool.exe` 和运行依赖放到仓库根目录。移动程序时，请保留同目录的 Qt DLL、`qt.conf` 和 `plugins` 文件夹。只想编译和测试时，可加上 `-SkipDeploy`。

## 使用 CMake 和 Ninja

安装 CMake 3.20 或更高版本及 Ninja 后，执行以下命令。

```powershell
cmake -S . -B build/rel -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=D:/Qt/6.5.3/msvc2019_64
cmake --build build/rel
ctest --test-dir build/rel --output-on-failure
```

程序输出到 `build/rel/uni-tool.exe`。只构建应用时，在第一条命令中加上 `-DBUILD_TESTING=OFF`，并跳过最后一条命令。

若未找到本地游戏目录，测试会跳过依赖该目录的集成检查。游戏运行时会跳过写入测试。

## 首次运行

双击 `uni-tool.exe`，选择本地游戏目录或其中的 `bin` 文件夹。工具会读取曲库，不会自动启动游戏。

程序旁的 `.local` 文件夹保存本机设置和备份，可能包含明文机台号，请勿随程序分发。
