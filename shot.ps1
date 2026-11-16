# 撮影モードで1枚撮る。ウィンドウは出ない。
#   .\shot.ps1 arena                 … captures\arena.png に保存
#   .\shot.ps1 arena -View normal    … 確認用の表示（albedo / normal / roughness / ao / shadow / metallic）
#   .\shot.ps1 game -Time 12         … ゲームを 12 秒進めてから撮る
#   .\shot.ps1 game -Difficulty hard … 難しさを変えて撮る（easy / normal / hard）
#   .\shot.ps1 game -NoTaa           … 時間方向のアンチエイリアス（TAA）を切って撮る（入・切の見比べ用）
param(
    [Parameter(Mandatory = $true)][string]$Scene,
    [string]$View = "final",
    [string]$Name = "",
    [string]$Time = "0",
    [string]$Difficulty = "normal",
    [string]$Configuration = "Debug",
    [int]$Width = 1280,
    [int]$Height = 720,
    [switch]$NoTaa
)

if ($Name -eq "") { $Name = if ($View -eq "final") { $Scene } else { "${Scene}_$View" } }
$captures = Join-Path $PSScriptRoot "captures"
if (-not (Test-Path $captures)) { New-Item -ItemType Directory $captures | Out-Null }

$extra = @()
if ($NoTaa) { $extra += "--no-taa" }
& "$PSScriptRoot\bin\$Configuration\ShadowFairy3D.exe" --capture $Scene --view $View --time $Time --difficulty $Difficulty --width $Width --height $Height --out (Join-Path $captures "$Name.png") @extra
exit $LASTEXITCODE
