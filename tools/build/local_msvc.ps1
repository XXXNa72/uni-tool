# Optional offline fallback for the local Visual Studio package cache.
param([Parameter(Mandatory)][string]$Destination, [switch]$X86)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$packages = [ordered]@{
    'CRT.Headers.base,version=14.33.31629' = '49B9016629927EE76D984DAD34B810995D1789DA6EEB0FD20AA28C5C8DD991F2'
    'CRT.x64.Desktop.base,version=14.33.31629' = 'BD1F1DDA22D1F9A742FCAE03E54FB1CBD15EA33B113CEF64DDA7C38146ABC178'
    'CRT.x64.Store.base,version=14.33.31629' = '532C9AB6441BF88F39618A5C3ED5E063A6A76F52D0D4E4822ED88D6CC0F872A5'
    'Tools.HostX64.TargetX64.base,version=14.33.31630,chip=x64' = '3BB4114997E617D84BF1B9FA3B650317572E9AB5A007A874F3823E49238B0F59'
    'Tools.HostX64.TargetX64.Res.base,version=14.33.31630,chip=x64,language=zh-CN' = '9D8419D32E41BA903405C8C0792E58B0EF75EF9DED040C0DF8B0566E0322FCC3'
}
if ($X86) {
    $packages = [ordered]@{
        'CRT.x86.Desktop.base,version=14.33.31629' = '877AB8DFE5B139851B1C408381C0E1BDBD4AC1017B96E5BDCA2BD43B9DEC6277'
        'CRT.x86.Store.base,version=14.33.31629' = '5E512D177EE0E158E5A1EB1A9B3038BD23A5E15CDC6069E2E9CCF1B496ABF961'
        'Tools.HostX64.TargetX86.base,version=14.33.31630,chip=x64' = '52F13CDE845A05DD57798B737460E2D7BEF954868AAC6F219BAA4130AD83DD23'
        'Tools.HostX64.TargetX86.Res.base,version=14.33.31630,chip=x64,language=zh-CN' = '0BBE597D219EB65ED57C9215B2C446B730E8B455495F542C2A17933B38DE429C'
    }
}
$prefix='Contents/VC/Tools/MSVC/14.33.31629/'
$cache=Join-Path $env:ProgramData 'Microsoft\VisualStudio\Packages'
$base = [IO.Path]::GetFullPath($Destination).TrimEnd('\') + '\'
foreach($id in $packages.Keys) {
    $file=Join-Path $cache "Microsoft.VC.14.33.17.3.$id\payload.vsix"
    if (!(Test-Path -LiteralPath $file) -or (Get-FileHash -LiteralPath $file).Hash -ne $packages[$id]) {
        throw 'Local package cache missing or changed. Run build.ps1 in an x64 Developer PowerShell for VS 2022 with C++ tools.'
    }
    $archive=[IO.Compression.ZipFile]::OpenRead($file)
    try {
        foreach ($item in $archive.Entries) {
            if (!$item.FullName.StartsWith($prefix) -or !$item.Name) {continue}
            $relative=[Uri]::UnescapeDataString($item.FullName.Substring($prefix.Length))
            if ($id -match '^CRT\.x(64|86)\.Store\.' -and $relative -notmatch '^lib/x(64|86)/[^/]+\.(lib|obj)$') {continue}
            if ($relative -match '\.(pdb|iobj|ipdb)$') {continue}
            $dest=[IO.Path]::GetFullPath((Join-Path $base $relative))
            if (!$dest.StartsWith($base,[StringComparison]::OrdinalIgnoreCase)) {throw 'Invalid local package path'}
            [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($dest))
            [IO.Compression.ZipFileExtensions]::ExtractToFile($item,$dest,$true)
        }
    } finally {$archive.Dispose()}
}
if (!$X86) { [IO.File]::WriteAllText((Join-Path $base 'complete.txt'), 'MSVC 14.33 x64') }
