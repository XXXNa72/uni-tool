param([switch]$Test,[string]$Destination,[string]$Kit)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$vc=if ($Kit) {$Kit} elseif($env:VCToolsInstallDir) {$env:VCToolsInstallDir} else {Join-Path $root 'build\compiler'}
$sdk=if ($env:WindowsSdkDir) {$env:WindowsSdkDir} else {'C:\Program Files (x86)\Windows Kits\10'}
$ver=if ($env:WindowsSDKVersion) {$env:WindowsSDKVersion.TrimEnd('\')} else {'10.0.19041.0'}
if (!(Test-Path -LiteralPath "$vc\bin\Hostx64\x86\cl.exe") -and $vc -eq (Join-Path $root 'build\compiler')) {
    & "$PSScriptRoot\local_msvc.ps1" -Destination $vc -X86
}
$out=Join-Path $root 'build\runtime'
$probe=Join-Path $out 'fixture\bin'
New-Item -ItemType Directory -Path $probe -Force |Out-Null
$save=@($env:PATH,$env:INCLUDE,$env:LIB)
Push-Location $root
try {
    $env:PATH="$vc\bin\Hostx64\x86;$vc\bin\Hostx64\x64;$sdk\bin\$ver\x64;$env:PATH"
    $env:INCLUDE="$vc\include;$sdk\Include\$ver\ucrt;$sdk\Include\$ver\um;$sdk\Include\$ver\shared"
    $env:LIB="$vc\lib\x86;$sdk\Lib\$ver\ucrt\x86;$sdk\Lib\$ver\um\x86"
    $flags=@('/nologo','/TP','/std:c++17','/permissive-','/Zc:__cplusplus','/utf-8','/EHsc','/O2','/W4','/MD','/DUNICODE','/D_UNICODE','/DNOMINMAX','/D_WIN32_WINNT=0x0A00','/Isrc')
    & "$vc\bin\Hostx64\x86\cl.exe" @flags /LD src\runtime\reader.cc "/Fo:$out\reader.obj" "/Fe:$out\CHURuntime.dll"
    if($LASTEXITCODE){throw 'Failed to compile x86 runtime'}
    if($Test){
        & "$vc\bin\Hostx64\x86\cl.exe" @flags /LD /DCHU_READER_TEST src\runtime\reader.cc "/Fo:$out\test-reader.obj" "/Fe:$probe\OptionReaderTest.dll"
        if($LASTEXITCODE){throw 'Failed to compile test reader'}
        & "$vc\bin\Hostx64\x86\cl.exe" @flags /DCHU_READER_TEST tests\runtime\reader_test.cc "/Fo:$out\probe.obj" "/Fe:$probe\OptionProbe.exe"
        if($LASTEXITCODE){throw 'Failed to compile x86 runtime tests'}
        foreach($case in 'enabled','disabled','invalid','unknown','wrong-root'){
            & "$probe\OptionProbe.exe" $case
            if($LASTEXITCODE){throw "Runtime test failed: $case"}
        }
    }
    if($Destination){
        New-Item -ItemType Directory -Path $Destination -Force | Out-Null
        Copy-Item -LiteralPath "$out\CHURuntime.dll" -Destination $Destination -Force
    }
} finally {
    Pop-Location
    $env:PATH,$env:INCLUDE,$env:LIB=$save
}
