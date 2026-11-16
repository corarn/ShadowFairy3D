#pragma once
#include <cstdint>
#include <d3d11.h>
#include <wrl/client.h>

// 描く手順の区切りごとに、GPU がかけた時間を測る（計測モード --benchmark 用）。
// GPU は、頼まれた仕事を後からまとめてこなすので、CPU の時計で前後を測っても、GPU の時間は分からない。
// そこで、GPU 自身の時計（タイムスタンプ）を、区切りの始まりごとに読ませて、その差を時間にする。
// 「どの効果が重いか」を、当て推量ではなく数字で見分けるための道具。ふだん遊ぶときは止めてあり、何もしない。
//
// 結果は、そのフレームの終わりには待たずに、何フレームか後に読む（問い合わせを FRAME_SLOT_COUNT 組用意して順番に使う）。
// その場で待つと、CPU が GPU の仕事の終わりを待つあいだ次のフレームの準備ができず、測ること自体がフレームを遅くするため。
class GpuProfiler
{
public:
	// 1フレームに置ける区切りの数
	static constexpr uint32_t MAX_SECTION_COUNT = 16;

	bool Initialize(ID3D11Device* device);

	// true の間だけ測る
	void SetEnabled(bool isEnabled);

	// 1フレームの始まりと終わりに呼ぶ。終わりでは、前のフレームのうち、もう結果が出ているものだけを合計に足し込む（待たない）。
	// 始まりは SceneRenderer::Render、終わりは HUD まで描いた後（App::RenderGameFrame）。終わりを呼ばずに次の始まりが来たら、そこで前のフレームを閉じる
	void BeginFrame(ID3D11DeviceContext* context);
	void EndFrame(ID3D11DeviceContext* context);

	// 区切りの始まりに呼ぶ（前の区切りは、ここで終わる）。
	// name はログに出す名前（英数字）。文字列そのものは覚えずに場所だけ覚えるので、"shadow" のような、消えない文字列を渡すこと
	void Mark(ID3D11DeviceContext* context, const char* name);

	// まだ読んでいないフレームの結果を、出るまで待って全部読む（計測の最後に、結果を表示する前に呼ぶ）
	void Flush(ID3D11DeviceContext* context);

	// 合計を 0 に戻す（準備運動のフレームを捨てた後に呼ぶ）
	void ResetTotals();

	uint32_t GetSectionCount() const;
	const char* GetSectionName(uint32_t index) const;

	// その区切りの、1フレームあたりの平均（マイクロ秒）。区切りは名前で数える（そのフレームに無かった区切りは 0 として平均する）
	uint64_t GetAverageUs(uint32_t index) const;

	// 前のフレームの終わりから、次のフレームの始まりまでの GPU の時計の空き（1フレームあたりの平均、マイクロ秒）。
	// GPU が仕事を待って止まっていた時間（CPU が遅い・ほかのアプリと取り合っている など）。続けて測れたフレームだけで平均する
	uint64_t GetAverageGapUs() const;

	// いちばん新しく測り始めたフレームの通し番号（測っていないときは 0）。
	// 計測モードは、描いた直後にこれを覚えておき、GPU がそのフレームを終えた後で ReadFrameResult に渡す
	uint64_t GetCurrentFrameSerial() const;

	// 通し番号 serial のフレームの、GPU の時間（区切りの合計）と、時計が途中で狂ったか（disjoint）を読む。
	// GPU がそのフレームをもう終えていること（目印が済んだこと）を確かめてから呼ぶ。もう組を使い回して分からなければ false
	// gapUs は、その 1 つ前のフレームの終わりからの空き（分からなければ hasGap が false）
	bool ReadFrameResult(ID3D11DeviceContext* context, uint64_t serial, uint64_t& gpuUs, bool& isDisjoint, uint64_t& gapUs, bool& hasGap);

private:
	// 区切りの数 + 1 個（最後の区切りの終わりを読むぶん）
	static constexpr uint32_t TIMESTAMP_COUNT = MAX_SECTION_COUNT + 1;

	// 問い合わせの組の数。GPU は CPU より最大 2〜3 フレーム遅れて進むので、3 組あれば、使い回す前にたいてい結果が出ている
	static constexpr uint32_t FRAME_SLOT_COUNT = 3;

	// 1フレームぶんの問い合わせ
	struct FrameSlot
	{
		Microsoft::WRL::ComPtr<ID3D11Query> disjointQuery;
		Microsoft::WRL::ComPtr<ID3D11Query> timestampQueries[TIMESTAMP_COUNT];
		const char* names[MAX_SECTION_COUNT] = {};
		uint32_t markCount = 0;

		// GPU に頼んだが、まだ結果を読んでいない
		bool isPending = false;

		// このフレームの通し番号と、読んだ結果（区切りの合計・時計が狂ったか）
		uint64_t serial = 0;
		bool hasResult = false;
		uint64_t resultUs = 0;
		bool isResultDisjoint = false;

		// 前のフレームの終わりからの空き（前のフレームを、このフレームより先に読めたときだけ分かる）
		bool hasGap = false;
		uint64_t gapUs = 0;
	};

	FrameSlot m_slots[FRAME_SLOT_COUNT];
	uint32_t m_currentSlot = 0;
	uint64_t m_frameSerial = 0;
	const char* m_names[MAX_SECTION_COUNT] = {};
	uint64_t m_totalUs[MAX_SECTION_COUNT] = {};
	uint32_t m_sectionCount = 0;
	uint32_t m_frameCount = 0;

	// 最後に読んだフレームの通し番号と、その終わりの時計の値（次のフレームの始まりとの差が、フレームの間の空き）
	uint64_t m_lastResolvedSerial = 0;
	uint64_t m_lastResolvedEndTick = 0;
	uint64_t m_lastResolvedFrequency = 0;
	uint64_t m_totalGapUs = 0;
	uint32_t m_gapCount = 0;
	bool m_isEnabled = false;
	bool m_isFrameOpen = false;

	// その組の結果を読んで合計に足す。isWaiting が false なら、まだ出ていなければ何もせず false を返す
	bool ResolveSlot(ID3D11DeviceContext* context, FrameSlot& slot, bool isWaiting);
};
