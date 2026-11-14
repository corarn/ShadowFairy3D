// 谷底の水面の見た目。Mesh.hlsl が、VSOutput と ObjectConstants を決めた後に読み込む（単独では使えない）。
// G バッファに書く値（色・面の向き・ざらつき・自分で光る色）を、ここで決める。今はまだ、何も足していない（材質の値そのまま）
void ShadeWater(VSOutput input, inout float3 albedo, inout float3 normal, inout float roughness, inout float3 emissive)
{
}
