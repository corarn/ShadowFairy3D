# モデルのコンバーター（tools\modelconverter）をビルドして、assimp の DLL を exe の隣へ写す。
#   .\tools\modelconverter\build.ps1
#   .\tools\modelconverter\build.ps1 -AssimpDll "D:\どこか\assimp-vc145-mtd.dll"   … DLL の場所を自分で指定する
# できるもの: tools\modelconverter\bin\Debug\ModelConverter.exe（bin は git に入らない）
# このパソコンの assimp（C:\assimp\6.0.5）は Debug 用の lib しか無いので、Debug|x64 でビルドする。
param([string]$AssimpDll = "")

$ErrorActionPreference = "Stop"
$dllName = "assimp-vc145-mtd.dll"

# Visual Studio の場所は PC によって違うので、vswhere に聞いて MSBuild を探す
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$msbuild = & $vswhere -latest -prerelease -requires Microsoft.Component.MSBuild -find "MSBuild\**\Bin\MSBuild.exe" | Select-Object -First 1
if (-not $msbuild) {
    Write-Output "MSBuild が見つかりません"
    exit 1
}

& $msbuild "$PSScriptRoot\ModelConverter.vcxproj" /p:Configuration=Debug /p:Platform=x64 /m /nologo /v:minimal /clp:"WarningsOnly;ErrorsOnly;Summary"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

# assimp の DLL を探す。DLL はリポジトリに入れない（大きい・授業の配布物のため）。
# 探す順: 引数で指定した場所 → C:\assimp\6.0.5 の下 → 授業の資料のフォルダー（README の「assimp」の節を見る）
$candidates = @()
if ($AssimpDll -ne "") { $candidates += $AssimpDll }
if (Test-Path "C:\assimp\6.0.5") {
    $candidates += Get-ChildItem "C:\assimp\6.0.5" -Recurse -Filter $dllName -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName }
}
$classFolder = "C:\HAL\2026\2.     後期\2. GM12     鈴木先生\学習記録\2026_10\20261022\20261017-GM31-02-modelconverter ver3.0 DDS対応(BC7)  完成\20261017-GM31-02-modelconverter ver3.0 DDS対応(BC7)  完成"
$candidates += Join-Path $classFolder $dllName

$found = $candidates | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
if (-not $found) {
    Write-Output "エラー: $dllName が見つかりません。次の場所を探しました:"
    $candidates | ForEach-Object { Write-Output "  $_" }
    Write-Output "DLL の場所を -AssimpDll で指定してください（README の「assimp」の節）。"
    exit 1
}

$outDir = Join-Path $PSScriptRoot "bin\Debug"
Copy-Item -LiteralPath $found -Destination (Join-Path $outDir $dllName) -Force
Write-Output "assimp の DLL を写しました: $found"
Write-Output "できたもの: $(Join-Path $outDir 'ModelConverter.exe')"
exit 0
