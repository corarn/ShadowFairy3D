# 連続した絵を、1 枚に並べて保存する（動きと「間」を、止まった絵の並びで確かめるための道具）。ウィンドウは出ない。
#
# ゲームの進み方は毎回同じ（固定の刻み幅 + 自動操縦）なので、時刻を少しずつずらして撮れば、同じ出来事の続きの絵になる。
#   .\tools\contact_sheet.ps1 game_boss -Start 5.6 -Step 0.1 -Count 10 -Name boss_punch
#       … ボス戦の 5.6 秒から 0.1 秒ごとに 10 枚撮って、captures\boss_punch.png に 5 列で並べる
#   .\tools\contact_sheet.ps1 game -Start 25.8 -Step 0.05 -Count 10 -Name kill -Columns 5
#
# 出来事が何秒に起きるかは、ふつうの撮影のログで分かる（[capture] boss cast … at … sec、ring hit at … sec など）:
#   .\bin\Release\ShadowFairy3D.exe --capture game_boss --time 60 --out captures\_probe.png
param(
    [Parameter(Mandatory = $true)][string]$Scene,
    [Parameter(Mandatory = $true)][string]$Start,
    [string]$Step = "0.1",
    [int]$Count = 10,
    [int]$Columns = 5,
    [string]$Name = "",
    [string]$Difficulty = "normal",
    [string]$Configuration = "Release",
    [int]$CellWidth = 512,
    [int]$CellHeight = 288
)

# 途中で失敗したら、続きを実行せずに止まる（失敗に気づかないまま、空の画像を保存しないため）
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing

$root = Split-Path $PSScriptRoot -Parent
if ($Name -eq "") { $Name = "${Scene}_sheet" }
$captures = Join-Path $root "captures"
$frames = Join-Path $captures "_sheet_frames"
if (-not (Test-Path $frames)) { New-Item -ItemType Directory $frames | Out-Null }

$exe = Join-Path $root "bin\$Configuration\ShadowFairy3D.exe"
$invariant = [System.Globalization.CultureInfo]::InvariantCulture
$startSec = [float]::Parse($Start, $invariant)
$stepSec = [float]::Parse($Step, $invariant)

# 1 枚ずつ撮る（時刻だけを変える）
$files = @()
for ($i = 0; $i -lt $Count; $i++) {
    $timeSec = ($startSec + $stepSec * $i).ToString("0.###", $invariant)
    $file = Join-Path $frames ("{0}_{1:00}.png" -f $Name, $i)
    & $exe --capture $Scene --time $timeSec --difficulty $Difficulty --out $file | Out-Null
    if ($LASTEXITCODE -ne 0) { Write-Output "FAILED at $timeSec sec"; exit $LASTEXITCODE }
    $files += , @($file, $timeSec)
}

# 並べて 1 枚にする。左上に、その絵の時刻（秒）を書く
$rows = [int][Math]::Ceiling($Count / $Columns)
$sheetWidth = [int]($CellWidth * $Columns)
$sheetHeight = [int]($CellHeight * $rows)
$sheet = New-Object System.Drawing.Bitmap $sheetWidth, $sheetHeight
$graphics = [System.Drawing.Graphics]::FromImage($sheet)
$graphics.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
$font = New-Object System.Drawing.Font "Consolas", 13, ([System.Drawing.FontStyle]::Bold)
$back = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(190, 0, 0, 0))
for ($i = 0; $i -lt $files.Count; $i++) {
    $image = [System.Drawing.Image]::FromFile($files[$i][0])
    $x = [int](($i % $Columns) * $CellWidth)
    $y = [int]([Math]::Floor($i / $Columns) * $CellHeight)
    $graphics.DrawImage($image, $x, $y, $CellWidth, $CellHeight)
    $image.Dispose()
    $graphics.FillRectangle($back, $x + 4, $y + $CellHeight - 28, 96, 24)
    $graphics.DrawString(($files[$i][1] + " s"), $font, [System.Drawing.Brushes]::White, $x + 8, $y + $CellHeight - 27)
}
$out = Join-Path $captures "$Name.png"
$sheet.Save($out, [System.Drawing.Imaging.ImageFormat]::Png)
$graphics.Dispose()
$sheet.Dispose()
Write-Output "saved $out  ($Count frames from $Start sec, every $Step sec)"
