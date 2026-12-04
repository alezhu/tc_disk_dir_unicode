# Generates src/res/diskdir.ico (PNG-compressed ICO, Windows Vista+).
# Optional helper: the generated icon is committed to the repository.
param(
    [string]$OutputPath = (Join-Path (Split-Path -Parent $PSScriptRoot) 'src\res\diskdir.ico')
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$sizes = @(16, 24, 32, 48, 64)
$images = New-Object System.Collections.Generic.List[byte[]]

foreach ($size in $sizes) {
    $bitmap = New-Object System.Drawing.Bitmap($size, $size, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    try {
        $graphics.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
        $graphics.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::AntiAliasGridFit
        $graphics.Clear([System.Drawing.Color]::Transparent)

        $rect = New-Object System.Drawing.Rectangle(0, 0, $size, $size)
        $radius = [Math]::Max(2, [int]($size * 0.18))
        $diameter = $radius * 2
        $path = New-Object System.Drawing.Drawing2D.GraphicsPath
        $path.AddArc(0, 0, $diameter, $diameter, 180, 90)
        $path.AddArc($size - $diameter, 0, $diameter, $diameter, 270, 90)
        $path.AddArc($size - $diameter, $size - $diameter, $diameter, $diameter, 0, 90)
        $path.AddArc(0, $size - $diameter, $diameter, $diameter, 90, 90)
        $path.CloseFigure()

        $startColor = [System.Drawing.Color]::FromArgb(255, 32, 112, 196)
        $endColor = [System.Drawing.Color]::FromArgb(255, 13, 52, 102)
        $brush = New-Object System.Drawing.Drawing2D.LinearGradientBrush($rect, $startColor, $endColor, 55.0)
        try {
            $graphics.FillPath($brush, $path)
        } finally {
            $brush.Dispose()
        }

        $fontSize = [Math]::Max(6.0, $size * 0.52)
        $font = New-Object System.Drawing.Font('Segoe UI', $fontSize, [System.Drawing.FontStyle]::Bold, [System.Drawing.GraphicsUnit]::Pixel)
        $format = New-Object System.Drawing.StringFormat
        try {
            $format.Alignment = [System.Drawing.StringAlignment]::Center
            $format.LineAlignment = [System.Drawing.StringAlignment]::Center
            $textRect = [System.Drawing.RectangleF]::new([float]0, [float](-0.10 * $size), [float]$size, [float](0.78 * $size))
            $graphics.DrawString('D', $font, [System.Drawing.Brushes]::White, $textRect, $format)
        } finally {
            $font.Dispose()
            $format.Dispose()
        }

        $pen = New-Object System.Drawing.Pen([System.Drawing.Color]::White, [Math]::Max(1.0, $size / 18.0))
        try {
            $pen.StartCap = [System.Drawing.Drawing2D.LineCap]::Round
            $pen.EndCap = [System.Drawing.Drawing2D.LineCap]::Round
            $left = [int]($size * 0.28)
            $right = [int]($size * 0.72)
            $first = [int]($size * 0.66)
            $second = [int]($size * 0.80)
            $graphics.DrawLine($pen, $left, $first, $right, $first)
            $graphics.DrawLine($pen, $left, $second, [int]($size * 0.58), $second)
        } finally {
            $pen.Dispose()
        }

        $stream = New-Object System.IO.MemoryStream
        try {
            $bitmap.Save($stream, [System.Drawing.Imaging.ImageFormat]::Png)
            $images.Add($stream.ToArray())
        } finally {
            $stream.Dispose()
        }
    } finally {
        $graphics.Dispose()
        $bitmap.Dispose()
    }
}

$directory = Split-Path -Parent $OutputPath
if (-not (Test-Path -LiteralPath $directory)) {
    New-Item -ItemType Directory -Path $directory | Out-Null
}

$file = [System.IO.File]::Create($OutputPath)
try {
    $writer = New-Object System.IO.BinaryWriter($file)
    try {
        $writer.Write([UInt16]0)              # reserved
        $writer.Write([UInt16]1)              # type: icon
        $writer.Write([UInt16]$sizes.Count)   # number of images

        $offset = 6 + 16 * $sizes.Count
        for ($i = 0; $i -lt $sizes.Count; $i++) {
            $size = $sizes[$i]
            $writer.Write([Byte]($(if ($size -ge 256) { 0 } else { $size })))
            $writer.Write([Byte]($(if ($size -ge 256) { 0 } else { $size })))
            $writer.Write([Byte]0)            # palette size
            $writer.Write([Byte]0)            # reserved
            $writer.Write([UInt16]1)          # color planes
            $writer.Write([UInt16]32)         # bits per pixel
            $writer.Write([UInt32]$images[$i].Length)
            $writer.Write([UInt32]$offset)
            $offset += $images[$i].Length
        }

        foreach ($image in $images) {
            $writer.Write($image)
        }
    } finally {
        $writer.Dispose()
    }
} finally {
    $file.Dispose()
}

Write-Host "Icon written to $OutputPath"
