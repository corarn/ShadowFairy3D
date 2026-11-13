# コマンドラインからビルドする。
#   .\build.ps1            … Debug（D3D11 デバッグレイヤー付き）
#   .\build.ps1 Release    … Release（速さを測るときはこちら）
param([string]$Configuration = "Debug")

# Visual Studio の場所は PC によって違うので、vswhere に聞いて MSBuild を探す
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$msbuild = & $vswhere -latest -prerelease -requires Microsoft.Component.MSBuild -find "MSBuild\**\Bin\MSBuild.exe" | Select-Object -First 1
if (-not $msbuild) {
    Write-Output "MSBuild が見つかりません"
    exit 1
}

& $msbuild "$PSScriptRoot\ShadowFairy3D.vcxproj" /p:Configuration=$Configuration /p:Platform=x64 /m /nologo /v:minimal /clp:"WarningsOnly;ErrorsOnly;Summary"
exit $LASTEXITCODE
