#include "render/GpuProfiler.h"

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

	// 次の組を使う。3 フレーム前に頼んだ結果がまだ出ていなければ、待たずにそのフレームは捨てる（数字が1フレーム減るだけ）
	m_currentSlot = (m_currentSlot + 1) % FRAME_SLOT_COUNT;
	FrameSlot& slot = m_slots[m_currentSlot];
	if (slot.isPending)
	{
		ResolveSlot(context, slot, false);
		slot.isPending = false;
	}
	slot.markCount = 0;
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

	// 途中で時計が狂ったフレーム（省電力の切り替えなど）は、数字が当てにならないので捨てる
	if (disjoint.Disjoint || disjoint.Frequency == 0)
	{
		return true;
	}

	constexpr uint64_t US_PER_SEC = 1000000;
	for (uint32_t i = 0; i < slot.markCount; i++)
	{
		// 時計の進んだ数 ÷ 1秒に進む数 = 秒。マイクロ秒にするため、先に 100 万を掛ける
		m_totalUs[i] += (ticks[i + 1] - ticks[i]) * US_PER_SEC / disjoint.Frequency;
		m_names[i] = slot.names[i];
	}
	m_sectionCount = slot.markCount;
	m_frameCount++;
	return true;
}
