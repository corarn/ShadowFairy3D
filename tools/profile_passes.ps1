# どの処理が重いのかを切り分ける。
# シェーダーの定数を1か所だけ一時的に書き換えて計測し、終わったら必ず元に戻す（シェーダーは起動時に読むので、ビルドし直さなくてよい）。
#   .\tools\profile_passes.ps1                … 1920x1080 で測る
#   .\tools\profile_passes.ps1 -Width 1280 -Height 720
param([int]$Width = 1920, [int]$Height = 1080, [int]$Frames = 300)

$root = Split-Path $PSScriptRoot -Parent
$exe = Join-Path $root "bin\Release\ShadowFairy3D.exe"
$utf8 = New-Object System.Text.UTF8Encoding($false)

function Measure-Variant([string]$label, [string]$file, [string]$old, [string]$new) {
    $path = Join-Path $root "shaders\$file"
    $original = [System.IO.File]::ReadAllText($path, $utf8)
    try {
        if ($old -ne "") {
            if (-not $original.Contains($old)) { Write-Output "${label}: pattern not found"; return }
            [System.IO.File]::WriteAllText($path, $original.Replace($old, $new), $utf8)
        }
        $line = & $exe --benchmark $Frames --time 20 --width $Width --height $Height | Select-String "\[benchmark\] \d+ frames"
        Write-Output ("{0,-34} {1}" -f $label, ($line -replace ".*: avg", "avg" -replace "\s+\(60fps.*", ""))
    }
    finally {
        [System.IO.File]::WriteAllText($path, $original, $utf8)
    }
}

Measure-Variant "baseline" "Post.hlsl" "" ""
Measure-Variant "SSAO 14 samples -> 1" "Post.hlsl" "static const int SSAO_SAMPLE_COUNT = 14;" "static const int SSAO_SAMPLE_COUNT = 1;"
Measure-Variant "SSAO blur 9 taps -> 1" "Post.hlsl" "for (int i = -4; i <= 4; i++)" "for (int i = 0; i <= 0; i++)"
Measure-Variant "shadow 16 taps -> 1" "Lighting.hlsl" "for (int i = 0; i < 16; i++)" "for (int i = 0; i < 1; i++)"
Measure-Variant "point lights off" "Lighting.hlsl" "const int lightCount = (int)g_misc.z;" "const int lightCount = 0;"
Measure-Variant "floor puddle noise off" "Mesh.hlsl" "const float low = Fbm(input.worldPosition.xz * 0.17f + 11.0f, 1024.0f, 4);" "const float low = 0.0f;"
Measure-Variant "outer ground noise -> cheap" "Mesh.hlsl" "ShadeGround(input, albedo, normal, roughness);" "albedo = float3(0.12f, 0.11f, 0.07f);"
Measure-Variant "fxaa off" "Post.hlsl" "if (lumaMax - lumaMin < max(0.0312f, lumaMax * 0.125f))" "if (true)"
