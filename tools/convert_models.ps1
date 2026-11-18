# assets\models_src の FBX を、まとめて assets\models の .gmdl にする（オフラインの作業。ゲームを動かすたびには要らない）。
#   .\tools\convert_models.ps1                     … 全部
#   .\tools\convert_models.ps1 -Only cat_body,pillar … 一部だけ（拡張子なしの名前。フォルダは書かない）
# 先に .\tools\modelconverter\build.ps1 でコンバーターをビルドしておく。
# FBX は、種類ごとのフォルダに分けてある（cat・enemy\tank・stage\ground など）。その中まで探して、
# assets\models の下の「同じ名前のフォルダ」に .gmdl を書く（models_src\enemy\tank\x.fbx → models\enemy\tank\x.gmdl）。
# 変換したあと、できた .gmdl を全部 --info で検査する（1 つでも失敗したら、終わりのコードが 1 になる）。
param([string[]]$Only = @())

$root = Split-Path $PSScriptRoot -Parent
$converter = Join-Path $PSScriptRoot "modelconverter\bin\Debug\ModelConverter.exe"
if (-not (Test-Path $converter)) {
    Write-Output "コンバーターがありません。先に .\tools\modelconverter\build.ps1 を実行してください"
    exit 1
}
$sourceDir = Join-Path $root "assets\models_src"
$outputDir = Join-Path $root "assets\models"

$failed = @()
$found = @()
$count = 0
foreach ($fbx in Get-ChildItem $sourceDir -Filter "*.fbx" -Recurse | Sort-Object FullName) {
    if ($Only.Count -gt 0 -and -not ($Only -contains $fbx.BaseName)) { continue }
    $found += $fbx.BaseName
    # models_src の中での場所（例: enemy\tank。直下なら空）を、そのまま models の下に作る
    $relativeDir = $fbx.DirectoryName.Substring($sourceDir.Length).TrimStart('\')
    $targetDir = Join-Path $outputDir $relativeDir
    if (-not (Test-Path $targetDir)) { New-Item -ItemType Directory -Force $targetDir | Out-Null }
    $gmdl = Join-Path $targetDir ($fbx.BaseName + ".gmdl")
    & $converter $fbx.FullName -o $gmdl
    if ($LASTEXITCODE -ne 0) { $failed += $fbx.BaseName; continue }
    & $converter --info $gmdl | Out-Null
    if ($LASTEXITCODE -ne 0) { $failed += "$($fbx.BaseName) (--info)"; continue }
    $count++
}

# -Only に書いた名前が見つからなかったら、失敗にする（名前の打ちまちがいに気づけるように）
foreach ($name in $Only) {
    if (-not ($found -contains $name)) { $failed += "$name (FBX が見つからない)" }
}

Write-Output "変換して検査が通ったもの: $count 個"
if ($failed.Count -gt 0) {
    Write-Output "失敗: $($failed -join ', ')"
    exit 1
}
exit 0
