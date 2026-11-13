// 画面全体を覆う大きな三角形を1枚描く。頂点データは使わず、頂点の番号（0, 1, 2）だけから位置を作る。
// 画面全体に同じ計算をかけたいとき（ライティング・ぼかし・色の調整）は、全部これを使う。
#include "Common.hlsli"

FullscreenOutput VSMain(uint vertexId : SV_VertexID)
{
	FullscreenOutput output;
	output.uv = float2((vertexId << 1) & 2, vertexId & 2);
	output.svPosition = float4(output.uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
	return output;
}
