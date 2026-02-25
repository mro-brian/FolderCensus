Add-Type -AssemblyName System.Drawing

function Draw-FolderIcon([int]$sz) {
    $bmp = New-Object System.Drawing.Bitmap($sz, $sz)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = 'AntiAlias'
    $g.PixelOffsetMode = 'HighQuality'
    $g.Clear([System.Drawing.Color]::Transparent)

    # Scale factor relative to 256
    $s = $sz / 256.0

    # Shadow color
    $shadowBrush = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(40, 0, 0, 0))

    # --- Folder definitions: body(x,y,w,h), tab(x,y,w,h), fillColor, borderColor ---
    $folders = @(
        @{
            # Back folder - steel blue
            Body = @(18, 68, 195, 148)
            Tab  = @(18, 44, 72, 30)
            Fill = [System.Drawing.Color]::FromArgb(255, 66, 133, 214)
            Border = [System.Drawing.Color]::FromArgb(255, 44, 100, 170)
            Dark = [System.Drawing.Color]::FromArgb(255, 55, 115, 190)
        },
        @{
            # Middle folder - warm orange
            Body = @(38, 90, 195, 148)
            Tab  = @(38, 66, 72, 30)
            Fill = [System.Drawing.Color]::FromArgb(255, 245, 166, 35)
            Border = [System.Drawing.Color]::FromArgb(255, 200, 130, 20)
            Dark = [System.Drawing.Color]::FromArgb(255, 225, 150, 28)
        },
        @{
            # Front folder - bright gold
            Body = @(58, 112, 195, 148)
            Tab  = @(58, 88, 72, 30)
            Fill = [System.Drawing.Color]::FromArgb(255, 252, 213, 53)
            Border = [System.Drawing.Color]::FromArgb(255, 210, 175, 30)
            Dark = [System.Drawing.Color]::FromArgb(255, 240, 195, 40)
        }
    )

    $radius = 12.0 * $s

    foreach ($f in $folders) {
        $bx = $f.Body[0] * $s; $by = $f.Body[1] * $s
        $bw = $f.Body[2] * $s; $bh = $f.Body[3] * $s
        $tx = $f.Tab[0] * $s;  $ty = $f.Tab[1] * $s
        $tw = $f.Tab[2] * $s;  $th = $f.Tab[3] * $s
        $r  = [Math]::Max($radius, 2)

        # Draw shadow behind body
        $shadowPath = New-Object System.Drawing.Drawing2D.GraphicsPath
        $sx2 = $bx + 3*$s; $sy2 = $by + 3*$s
        $shadowPath.AddArc($sx2, $sy2, $r, $r, 180, 90)
        $shadowPath.AddArc($sx2 + $bw - $r, $sy2, $r, $r, 270, 90)
        $shadowPath.AddArc($sx2 + $bw - $r, $sy2 + $bh - $r, $r, $r, 0, 90)
        $shadowPath.AddArc($sx2, $sy2 + $bh - $r, $r, $r, 90, 90)
        $shadowPath.CloseFigure()
        $g.FillPath($shadowBrush, $shadowPath)
        $shadowPath.Dispose()

        # Build combined folder shape path (tab + body merged)
        $path = New-Object System.Drawing.Drawing2D.GraphicsPath

        # Tab portion - top left rounded, top right rounded, then drops to body top
        $tabR = [Math]::Max($r * 0.8, 1.5)
        $path.AddArc($tx, $ty, $tabR, $tabR, 180, 90)
        $path.AddArc($tx + $tw - $tabR, $ty, $tabR, $tabR, 270, 90)
        # Down from tab right to body top
        $path.AddLine($tx + $tw, $ty + $th, $bx + $bw - $r, $by)
        # Body: top-right corner
        $path.AddArc($bx + $bw - $r, $by, $r, $r, 270, 90)
        # Body: bottom-right corner
        $path.AddArc($bx + $bw - $r, $by + $bh - $r, $r, $r, 0, 90)
        # Body: bottom-left corner
        $path.AddArc($bx, $by + $bh - $r, $r, $r, 90, 90)
        # Back up left side to tab
        $path.AddLine($bx, $by, $tx, $ty + $th)
        $path.AddLine($tx, $ty + $tabR, $tx, $ty + $tabR)
        $path.CloseFigure()

        # Fill with gradient
        $rect = New-Object System.Drawing.RectangleF($tx, $ty, ($bx + $bw - $tx), ($by + $bh - $ty))
        $gradBrush = New-Object System.Drawing.Drawing2D.LinearGradientBrush(
            $rect, $f.Fill, $f.Dark, [System.Drawing.Drawing2D.LinearGradientMode]::Vertical)
        $g.FillPath($gradBrush, $path)
        $gradBrush.Dispose()

        # Draw border
        $penW = [Math]::Max(1.5 * $s, 1.0)
        $pen = New-Object System.Drawing.Pen($f.Border, $penW)
        $g.DrawPath($pen, $path)
        $pen.Dispose()

        # Highlight line near top of body for 3D effect
        $hlY = $by + 3 * $s
        $hlPen = New-Object System.Drawing.Pen(
            [System.Drawing.Color]::FromArgb(80, 255, 255, 255), [Math]::Max($s * 1.5, 1))
        $g.DrawLine($hlPen, $bx + $r, $hlY, $bx + $bw - $r, $hlY)
        $hlPen.Dispose()

        $path.Dispose()
    }

    # Draw a small "#" or tally marks on the front folder to suggest counting
    $fntSize = [Math]::Max(48 * $s, 6)
    $fnt = New-Object System.Drawing.Font("Segoe UI", $fntSize, [System.Drawing.FontStyle]::Bold)
    $textBrush = New-Object System.Drawing.SolidBrush(
        [System.Drawing.Color]::FromArgb(160, 140, 90, 0))
    $fmt = New-Object System.Drawing.StringFormat
    $fmt.Alignment = 'Center'
    $fmt.LineAlignment = 'Center'
    $textRect = New-Object System.Drawing.RectangleF(
        (58 * $s), (125 * $s), (195 * $s), (120 * $s))
    $g.DrawString("#", $fnt, $textBrush, $textRect, $fmt)
    $fnt.Dispose()
    $textBrush.Dispose()
    $fmt.Dispose()

    $shadowBrush.Dispose()
    $g.Dispose()
    return $bmp
}

# Generate icon images at standard sizes
$sizes = @(16, 24, 32, 48, 64, 256)
$pngDataList = @()

foreach ($sz in $sizes) {
    $bmp = Draw-FolderIcon $sz
    $ms = New-Object System.IO.MemoryStream
    $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
    $pngDataList += ,($ms.ToArray())
    $ms.Dispose()
    $bmp.Dispose()
}

# Assemble ICO file
# ICO header: 3 x WORD (reserved=0, type=1, count)
$count = $sizes.Count
$headerSize = 6 + ($count * 16)
$ms = New-Object System.IO.MemoryStream
$bw = New-Object System.IO.BinaryWriter($ms)

# ICONDIR
$bw.Write([UInt16]0)       # reserved
$bw.Write([UInt16]1)       # type = icon
$bw.Write([UInt16]$count)  # image count

# Calculate offsets
$offset = $headerSize
for ($i = 0; $i -lt $count; $i++) {
    $sz = $sizes[$i]
    $data = $pngDataList[$i]
    $w = if ($sz -ge 256) { 0 } else { $sz }
    $h = $w
    $bw.Write([byte]$w)           # width (0 = 256)
    $bw.Write([byte]$h)           # height
    $bw.Write([byte]0)            # color count
    $bw.Write([byte]0)            # reserved
    $bw.Write([UInt16]1)          # color planes
    $bw.Write([UInt16]32)         # bits per pixel
    $bw.Write([UInt32]$data.Length) # image data size
    $bw.Write([UInt32]$offset)    # offset to image data
    $offset += $data.Length
}

# Write PNG data
for ($i = 0; $i -lt $count; $i++) {
    $bw.Write($pngDataList[$i])
}

$icoPath = Join-Path $PSScriptRoot "foldercensus.ico"
[System.IO.File]::WriteAllBytes($icoPath, $ms.ToArray())
$bw.Dispose()
$ms.Dispose()

Write-Host "Icon created: $icoPath ($($sizes.Count) sizes: $($sizes -join ', '))"
