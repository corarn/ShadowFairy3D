#pragma once
#include <cstdint>
#include <d3d11.h>
#include <wrl/client.h>

// 描く手順の区切りごとに、GPU がかけた時間を測る（計測モード --benchmark 用）。
// GPU は、頼まれた仕事を後からまとめてこなすので、CPU の時計で前後を測っても、GPU の時間は分からない。
// そこで、GPU 自身の時計（タイムスタンプ）を、区切りの始まりごとに読ませて、その差を時間にする。
// 「どの効果が重いか」を、当て推量ではなく数字で見分けるための道具。ふだん遊ぶときは止めてあり、何もしない。
class GpuProfiler
{
public:
	// 1フレームに置ける区切りの数
	static constexpr uint32_t MAX_SECTION_COUNT = 16;

	bool Initialize(ID3D11Device* device);

	// true の間だけ測る。測っている間は、フレームの終わりに GPU の仕事が済むのを待つので、そのぶん遅くなる
	void SetEnabled(bool isEnabled);

	// 1フレームの始まりと終わりに呼ぶ。終わりで、区切りごとの時間を合計に足し込む
	void BeginFrame(ID3D11DeviceContext* context);
	void EndFrame(ID3D11DeviceContext* context);

	// 区切りの始まりに呼ぶ（前の区切りは、ここで終わる）。
	// name はログに出す名前（英数字）。文字列そのものは覚えずに場所だけ覚えるので、"shadow" のような、消えない文字列を渡すこと
	void Mark(ID3D11DeviceContext* context, const char* name);

	// 合計を 0 に戻す（準備運動のフレームを捨てた後に呼ぶ）
	void ResetTotals();

	uint32_t GetSectionCount() const;
	const char* GetSectionName(uint32_t index) const;

	// その区切りの、1フレームあたりの平均（マイクロ秒）
	uint64_t GetAverageUs(uint32_t index) const;

private:
	// 区切りの数 + 1 個（最後の区切りの終わりを読むぶん）
	static constexpr uint32_t TIMESTAMP_COUNT = MAX_SECTION_COUNT + 1;

	Microsoft::WRL::ComPtr<ID3D11Query> m_disjointQuery;
	Microsoft::WRL::ComPtr<ID3D11Query> m_timestampQueries[TIMESTAMP_COUNT];
	const char* m_names[MAX_SECTION_COUNT] = {};
	uint64_t m_totalUs[MAX_SECTION_COUNT] = {};
	uint32_t m_markCount = 0;
	uint32_t m_sectionCount = 0;
	uint32_t m_frameCount = 0;
	bool m_isEnabled = false;

	// 結果が読めるようになるまで待って、読む
	static void WaitForData(ID3D11DeviceContext* context, ID3D11Query* query, void* data, uint32_t byteSize);
};
