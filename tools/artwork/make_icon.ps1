# Pack individual PNG frames so Windows can pick the right DPI without upscaling.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -AssemblyName PresentationCore
Add-Type -AssemblyName WindowsBase
$artwork = Join-Path $PSScriptRoot '..\..\resources\artwork'
$sizes = @(16, 20, 24, 32, 40, 48, 64, 96, 128, 256)
$frame = [Windows.Media.Imaging.BitmapFrame]::Create([uri](Join-Path $artwork 'Uni.webp'))
if ($frame.PixelWidth -ne 860 -or $frame.PixelHeight -ne 960) { throw 'Unexpected reference dimensions.' }
function Get-PortraitFrame([int]$left, [int]$top, [int]$width) {
    $rect = [Windows.Int32Rect]::new($left, $top, $width, $width)
    $crop = [Windows.Media.Imaging.CroppedBitmap]::new($frame, $rect)
    $inputPng = [Windows.Media.Imaging.PngBitmapEncoder]::new()
    $inputPng.Frames.Add([Windows.Media.Imaging.BitmapFrame]::Create($crop))
    $bytes = [IO.MemoryStream]::new()
    $inputPng.Save($bytes)
    $bytes.Position = 0
    $raw = [Drawing.Bitmap]::new($bytes)
    $picture = [Drawing.Bitmap]::new(768,768,[Drawing.Imaging.PixelFormat]::Format32bppPArgb)
    $graphics = [Drawing.Graphics]::FromImage($picture)
    $shape = [Drawing.Drawing2D.GraphicsPath]::new()
    try {
        # The original artwork fills the viewport, with a round edge at the bottom.
        $shape.AddEllipse(0,0,768,768)
        $shape.AddRectangle([Drawing.Rectangle]::new(0,0,768,384))
        $shape.FillMode = 'Winding'
        $graphics.SetClip($shape)
        $graphics.InterpolationMode = 'HighQualityBicubic'
        $graphics.PixelOffsetMode = 'Half'
        $graphics.DrawImage($raw, [Drawing.Rectangle]::new(0,0,768,768))
        return $picture
    } finally {
        $shape.Dispose()
        $graphics.Dispose()
        $raw.Dispose()
        $bytes.Dispose()
    }
}
$source = Get-PortraitFrame 351 0 201
$small = Get-PortraitFrame 369 25 164
$stream = [IO.MemoryStream]::new()
$out = [IO.BinaryWriter]::new($stream)
try {
    $out.Write([uint16]0)
    $out.Write([uint16]1)
    $out.Write([uint16]$sizes.Count)
    $offset = 6 + 16 * $sizes.Count
    foreach ($size in $sizes) {
        $image = [Drawing.Bitmap]::new($size, $size, [Drawing.Imaging.PixelFormat]::Format32bppPArgb)
        $g = [Drawing.Graphics]::FromImage($image)
        $png = [IO.MemoryStream]::new()
        try {
            $g.InterpolationMode = 'HighQualityBicubic'
            $g.PixelOffsetMode = 'Half'
            $g.CompositingMode = 'SourceCopy'
            $portrait = if ($size -le 32) { $small } else { $source }
            $g.DrawImage($portrait, [Drawing.Rectangle]::new(0, 0, $size, $size))
            $image.Save($png, [Drawing.Imaging.ImageFormat]::Png)
            $out.Write([byte]($size % 256))
            $out.Write([byte]($size % 256))
            $out.Write([uint16]0)
            $out.Write([uint16]1)
            $out.Write([uint16]32)
            $out.Write([uint32]$png.Length)
            $out.Write([uint32]$offset)
            $next = $stream.Position
            $stream.Position = $offset
            $out.Write($png.ToArray())
            $offset = $stream.Position
            $stream.Position = $next
        } finally {
            $png.Dispose()
            $g.Dispose()
            $image.Dispose()
        }
    }
    [IO.File]::WriteAllBytes((Join-Path $artwork 'Chu.ico'), $stream.ToArray())
} finally {
    $out.Dispose()
    $stream.Dispose()
    $source.Dispose()
    $small.Dispose()
}
