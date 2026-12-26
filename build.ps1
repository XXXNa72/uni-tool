param([switch] $Test, [switch] $SkipDeploy, [string] $QtDir = "$PSScriptRoot\Qt\6.5.3\msvc2019_64")
$ErrorActionPreference='Stop'
Set-Location -LiteralPath $PSScriptRoot
New-Item -ItemType Directory -Path build -Force | Out-Null
if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    $vc=Join-Path $PSScriptRoot 'build\compiler'
    $sdk='C:\Program Files (x86)\Windows Kits\10'
    $ver='10.0.19041.0'
    if (-not (Test-Path -LiteralPath "$vc\lib\x64\msvcprt.lib")) {
        & .\tools\build\local_msvc.ps1 -Destination $vc
    }
    $env:PATH="$vc\bin\Hostx64\x64;$sdk\bin\$ver\x64;$env:PATH"
    $env:INCLUDE="$vc\include;$sdk\Include\$ver\ucrt;$sdk\Include\$ver\um;$sdk\Include\$ver\shared;$sdk\Include\$ver\winrt"
    $env:LIB="$vc\lib\x64;$sdk\Lib\$ver\ucrt\x64;$sdk\Lib\$ver\um\x64"
}
if (-not (Test-Path -LiteralPath "$QtDir\lib\Qt6Widgets.lib")) {throw "Qt 6 MSVC kit not found: $QtDir"}
$env:INCLUDE="$QtDir\include;$QtDir\include\QtCore;$QtDir\include\QtGui;$QtDir\include\QtWidgets;$env:INCLUDE"
$env:LIB="$QtDir\lib;$env:LIB"
$env:PATH="$QtDir\bin;$env:PATH"
$env:QT_PLUGIN_PATH="$QtDir\plugins"
& "$PSScriptRoot\tools\build\build_runtime.ps1" -Test:$Test
rc.exe /nologo /fo build\app.res resources\windows\app.rc
if ($LASTEXITCODE) {throw 'Resource build failed'}
$flags=@('/nologo','/TP','/std:c++20','/permissive-','/Zc:__cplusplus','/utf-8','/EHsc','/O2','/W4','/MP','/MD','/DUNICODE','/D_UNICODE','/DNOMINMAX','/D_WIN32_WINNT=0x0A00','/DQT_NO_KEYWORDS','/DQT_NO_DEBUG','/DQT_CORE_LIB','/DQT_GUI_LIB','/DQT_WIDGETS_LIB','/Isrc','/Fo:build\')
# Keep both build paths on the same explicit source lists.
function Get-ProjectSources([string] $ListName) {
    $definition = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'CMakeLists.txt') -Raw
    $block = [regex]::Match($definition, "(?ms)^set\($ListName\s+(.*?)\)")
    if (!$block.Success) {throw "Missing CMake source list $ListName"}
    $block.Groups[1].Value.Trim() -split '\s+'
}
$files = @(Get-ProjectSources 'chu_sources')
$obj = $files | ForEach-Object { Join-Path 'build' ([IO.Path]::GetFileNameWithoutExtension($_)+'.obj') }
$libs=@('build\app.res','Qt6Core.lib','Qt6Gui.lib','Qt6Widgets.lib','user32.lib','gdi32.lib','shell32.lib','comdlg32.lib','ole32.lib','uuid.lib','bcrypt.lib','ws2_32.lib','xmllite.lib','shlwapi.lib','winhttp.lib')
cl.exe @flags @files src\app\main.cc /Fe:build\uni-tool.exe /link @libs /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup /MANIFEST:NO
if ($LASTEXITCODE) {throw 'Build failed'}
if($Test) {
    $testFiles = @(Get-ProjectSources 'chu_tests_sources')
    cl.exe @flags /Itests @testFiles /Fe:build\tests.exe /link @obj @libs /MANIFEST:NO
    if($LASTEXITCODE) {throw 'Test build failed'}
    & .\build\tests.exe
    if($LASTEXITCODE) {throw 'Tests failed'}
}
if ($SkipDeploy) {return}
function Copy-QtRuntimeFile([string] $Source, [string] $Destination) {
    # The running tool may have an identical runtime mapped into memory.
    if ((Test-Path -LiteralPath $Destination -PathType Leaf) -and
        (Get-FileHash -LiteralPath $Source).Hash -eq (Get-FileHash -LiteralPath $Destination).Hash) {
        return
    }
    Copy-Item -LiteralPath $Source -Destination $Destination -Force
}
foreach($mod in 'Core','Gui','Widgets') {
    Copy-QtRuntimeFile "$QtDir\bin\Qt6$mod.dll" ".\Qt6$mod.dll"
}
foreach($plugin in 'platforms\qwindows','imageformats\qjpeg','imageformats\qico') {
    $dst="plugins\${plugin}.dll"
    New-Item -ItemType Directory -Path (Split-Path $dst) -Force | Out-Null
    Copy-QtRuntimeFile "$QtDir\plugins\${plugin}.dll" $dst
}
Set-Content -LiteralPath .\qt.conf -Encoding Ascii -Value "[Paths]`nPrefix=.`nPlugins=plugins"
Copy-Item -LiteralPath .\build\uni-tool.exe -Destination .\uni-tool.exe -Force
Write-Host "Ready: $PSScriptRoot\uni-tool.exe"
