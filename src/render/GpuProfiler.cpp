#include "render/GpuProfiler.h"
#include <cstring>

bool GpuProfiler::Initialize(ID3D11Device* device)
{
	for (FrameSlot& slot : m_slots)
	{
		// 「時計が途中で狂わなかったか」と「時計が1秒に何回進むか」を教えてくれる問い合わせ
		D3D11_QUERY_DESC description{};
		description.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
		if (FAILED(device->CreateQuery(&description, &slot.disjointQuery)))
		{
			return false;
		}

		// GPU の時計の、今の値を読む問い合わせ
		description.Query = D3D11_QUERY_TIMESTAMP;
		for (Microsoft::WRL::ComPtr<ID3D11Query>& query : slot.timestampQueries)
		{
			if (FAILED(device->CreateQuery(&description, &query)))
			{
				return false;
			}
		}
	}
	return true;
}

void GpuProfiler::SetEnabled(bool isEnabled)
{
	m_isEnabled = isEnabled;
}

void GpuProfiler::BeginFrame(ID3D11DeviceContext* context)
{
	if (!m_isEnabled)
	{
		return;
	}
	// 前のフレームの終わり（EndFrame）が呼ばれていなければ、ここで閉じる
	if (m_isFrameOpen)
	{
		EndFrame(context);
	}

	// 次の組を使う。3 フレーム前に頼んだ結果がまだ出ていなければ、待たずにそのフレームは捨てる（数字が1フレーム減るだけ）
	m_currentSlot = (m_currentSlot + 1) % FRAME_SLOT_COUNT;
	FrameSlot& slot = m_slots[m_currentSlot];
	if (slot.isPending)
	{
		ResolveSlot(context, slot, false);
		slot.isPending = false;
	}
	slot.markCount = 0;
	m_frameSerial++;
	slot.serial = m_frameSerial;
	slot.hasResult = false;
	context->Begin(slot.disjointQuery.Get());
	m_isFrameOpen = true;
}

void GpuProfiler::Mark(ID3D11DeviceContext* context, const char* name)
{
	FrameSlot& slot = m_slots[m_currentSlot];
	if (!m_isEnabled || !m_isFrameOpen || slot.markCount >= MAX_SECTION_COUNT)
	{
		return;
	}
	slot.names[slot.markCount] = name;
	context->End(slot.timestampQueries[slot.markCount].Get());
	slot.markCount++;
}

void GpuProfiler::EndFrame(ID3D11DeviceContext* context)
{
	if (!m_isEnabled || !m_isFrameOpen)
	{
		return;
	}

	// 最後の区切りの終わり
	FrameSlot& current = m_slots[m_currentSlot];
	context->End(current.timestampQueries[current.markCount].Get());
	context->End(current.disjointQuery.Get());
	current.isPending = true;
	m_isFrameOpen = false;

	// 前のフレームのうち、もう結果が出ているものだけを読む（出ていないものは、次のフレームでまた見る）
	for (uint32_t age = FRAME_SLOT_COUNT - 1; age > 0; age--)
	{
		FrameSlot& slot = m_slots[(m_currentSlot + FRAME_SLOT_COUNT - age) % FRAME_SLOT_COUNT];
		if (slot.isPending && ResolveSlot(context, slot, false))
		{
			slot.isPending = false;
		}
	}
}

void GpuProfiler::Flush(ID3D11DeviceContext* context)
{
	// 古いものから順に、出るまで待って読む
	for (uint32_t age = FRAME_SLOT_COUNT; age > 0; age--)
	{
		FrameSlot& slot = m_slots[(m_currentSlot + FRAME_SLOT_COUNT - age + 1) % FRAME_SLOT_COUNT];
		if (slot.isPending)
		{
			ResolveSlot(context, slot, true);
			slot.isPending = false;
		}
	}
}

void GpuProfiler::ResetTotals()
{
	for (uint64_t& totalUs : m_totalUs)
	{
		totalUs = 0;
	}
	m_frameCount = 0;
	m_sectionCount = 0;
	m_totalGapUs = 0;
	m_gapCount = 0;
}

uint32_t GpuProfiler::GetSectionCount() const
{
	return m_sectionCount;
}

const char* GpuProfiler::GetSectionName(uint32_t index) const
{
	return m_names[index];
}

uint64_t GpuProfiler::GetAverageUs(uint32_t index) const
{
	return (m_frameCount > 0) ? m_totalUs[index] / m_frameCount : 0;
}

uint64_t GpuProfiler::GetAverageGapUs() const
{
	return (m_gapCount > 0) ? m_totalGapUs / m_gapCount : 0;
}

uint64_t GpuProfiler::GetCurrentFrameSerial() const
{
	return m_isEnabled ? m_frameSerial : 0;
}

bool GpuProfiler::ReadFrameResult(ID3D11DeviceContext* context, uint64_t serial, uint64_t& gpuUs, bool& isDisjoint, uint64_t& gapUs, bool& hasGap)
{
	if (serial == 0)
	{
		return false;
	}
	for (FrameSlot& slot : m_slots)
	{
		if (slot.serial != serial)
		{
			continue;
		}
		// まだ読んでいなければ、ここで読む（GPU はこのフレームを終えているので、すぐ読める）
		if (slot.isPending)
		{
			ResolveSlot(context, slot, true);
			slot.isPending = false;
		}
		gpuUs = slot.resultUs;
		isDisjoint = slot.isResultDisjoint;
		gapUs = slot.gapUs;
		hasGap = slot.hasGap;
		return slot.hasResult;
	}
	return false;
}

bool GpuProfiler::ResolveSlot(ID3D11DeviceContext* context, FrameSlot& slot, bool isWaiting)
{
	// 待たないときは、GPU に「早く進めて」と急がせもしない（DONOTFLUSH）。描く指示の流れを乱さないため
	const UINT flags = isWaiting ? 0 : D3D11_ASYNC_GETDATA_DONOTFLUSH;

	// 最後の区切りの終わりは、ほかのどれよりも後に GPU が書くので、それが読めれば全部読める
	uint64_t ticks[TIMESTAMP_COUNT] = {};
	D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint{};
	for (;;)
	{
		const bool isReady = context->GetData(slot.timestampQueries[slot.markCount].Get(), &ticks[slot.markCount], sizeof(uint64_t), flags) == S_OK
			&& context->GetData(slot.disjointQuery.Get(), &disjoint, sizeof(disjoint), flags) == S_OK;
		if (isReady)
		{
			break;
		}
		if (!isWaiting)
		{
			return false;
		}
	}
	for (uint32_t i = 0; i < slot.markCount; i++)
	{
		while (context->GetData(slot.timestampQueries[i].Get(), &ticks[i], sizeof(uint64_t), 0) != S_OK)
		{
		}
	}

	// 途中で時計が狂ったフレーム（省電力の切り替えなど）は、数字が当てにならないので捨てる（狂ったことだけは覚えておく）
	slot.hasResult = true;
	slot.resultUs = 0;
	slot.hasGap = false;
	slot.gapUs = 0;
	slot.isResultDisjoint = disjoint.Disjoint || disjoint.Frequency == 0;
	if (slot.isResultDisjoint)
	{
		m_lastResolvedSerial = 0;
		return true;
	}

	constexpr uint64_t US_PER_SEC = 1000000;

	// 1 つ前のフレームをすぐ前に読んでいて、時計の速さも同じなら、その終わりからこのフレームの始まりまでが、フレームの間の空き
	if (m_lastResolvedSerial != 0 && slot.serial == m_lastResolvedSerial + 1 && m_lastResolvedFrequency == disjoint.Frequency
		&& ticks[0] >= m_lastResolvedEndTick)
	{
		slot.gapUs = (ticks[0] - m_lastResolvedEndTick) * US_PER_SEC / disjoint.Frequency;
		slot.hasGap = true;
		m_totalGapUs += slot.gapUs;
		m_gapCount++;
	}
	m_lastResolvedSerial = slot.serial;
	m_lastResolvedEndTick = ticks[slot.markCount];
	m_lastResolvedFrequency = disjoint.Frequency;
	for (uint32_t i = 0; i < slot.markCount; i++)
	{
		// 時計の進んだ数 ÷ 1秒に進む数 = 秒。マイクロ秒にするため、先に 100 万を掛ける
		const uint64_t sectionUs = (ticks[i + 1] - ticks[i]) * US_PER_SEC / disjoint.Frequency;
		slot.resultUs += sectionUs;

		// 合計は、区切りの名前ごとに足す（フレームによって区切りの並びが変わっても、別の区切りの時間が混ざらない）。
		// 初めて見た名前は、見た順に後ろへ足す
		uint32_t section = 0;
		while (section < m_sectionCount && std::strcmp(m_names[section], slot.names[i]) != 0)
		{
			section++;
		}
		if (section == m_sectionCount)
		{
			if (m_sectionCount >= MAX_SECTION_COUNT)
			{
				continue;
			}
			m_names[section] = slot.names[i];
			m_totalUs[section] = 0;
			m_sectionCount++;
		}
		m_totalUs[section] += sectionUs;
	}
	m_frameCount++;
	return true;
}
