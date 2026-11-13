#pragma once
#include <vector>
#include <DirectXMath.h>
#include "render/Mesh.h"

// 表面の見た目。Mesh.hlsl の MATERIAL_ の番号と合わせること
enum class MaterialKind
{
	Plain = 0,		// 色・ざらつき・金属っぽさを、そのまま全体に使う
	StoneFloor = 1,	// 焼き込んだ石畳の模様を、上から貼る
	StoneWall = 2,	// 焼き込んだ石積みの模様を、3方向から貼る
	Slime = 3,		// ぷるぷる揺れる、つやのある半透明っぽい体
	Fur = 4,		// 細かい毛並みの凹凸を付ける
};

struct Material
{
	DirectX::XMFLOAT3 baseColor = DirectX::XMFLOAT3(0.8f, 0.8f, 0.8f);

	// 0 = 鏡のようにつるつる、1 = ざらざら
	float roughness = 0.5f;

	// 0 = 金属でない、1 = 金属
	float metallic = 0.0f;
	MaterialKind kind = MaterialKind::Plain;

	// 自分で光る色（明るさ込み）。1 を大きく超えると、まわりに光がにじむ
	DirectX::XMFLOAT3 emissive = DirectX::XMFLOAT3(0.0f, 0.0f, 0.0f);

	// 模様を 1m あたり何回繰り返すか
	float textureScale = 1.0f;

	// 揺れや羽ばたきの進み具合をずらす値（同じ形が同じ動きにならないように）
	float animationPhase = 0.0f;
};

struct DrawItem
{
	const Mesh* mesh = nullptr;
	DirectX::XMFLOAT4X4 world{};
	Material material;
	bool castsShadow = true;
};

struct PointLight
{
	DirectX::XMFLOAT3 position{};

	// この距離で光が届かなくなる
	float radius = 1.0f;
	DirectX::XMFLOAT3 color{};
};

// 1フレームに描くものの一覧。ゲーム側が毎フレーム詰め直し、SceneRenderer がこれを見て描く。
// 「何があるか」と「どう描くか」を分けておくと、ゲームのルールが描画の仕組みを知らなくて済む。
class RenderWorld
{
public:
	void Clear();
	void AddMesh(const Mesh* mesh, const DirectX::XMMATRIX& world, const Material& material, bool castsShadow = true);
	void AddPointLight(const DirectX::XMFLOAT3& position, float radius, const DirectX::XMFLOAT3& color);

	// direction は「太陽のある向き」（長さ1でなくてよい）。color は明るさ込み
	void SetSun(const DirectX::XMFLOAT3& direction, const DirectX::XMFLOAT3& color);
	void SetTimeSec(float timeSec);

	const std::vector<DrawItem>& GetDrawItems() const;
	const std::vector<PointLight>& GetPointLights() const;
	DirectX::XMFLOAT3 GetSunDirection() const;
	DirectX::XMFLOAT3 GetSunColor() const;
	float GetTimeSec() const;

private:
	std::vector<DrawItem> m_drawItems;
	std::vector<PointLight> m_pointLights;
	DirectX::XMFLOAT3 m_sunDirection = DirectX::XMFLOAT3(0.4f, 0.5f, -0.6f);
	DirectX::XMFLOAT3 m_sunColor = DirectX::XMFLOAT3(4.0f, 3.2f, 2.4f);
	float m_timeSec = 0.0f;
};
