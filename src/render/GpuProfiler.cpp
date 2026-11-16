#include "render/GpuProfiler.h"

bool GpuProfiler::Initialize(ID3D11Device* device)
{
	// 「時計が途中で狂わなかったか」と「時計が1秒に何回進むか」を教えてくれる問い合わせ
	D3D11_QUERY_DESC description{};
	description.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
	if (FAILED(device->CreateQuery(&description, &m_disjointQuery)))
	{
		return false;
	}

	// GPU の時計の、今の値を読む問い合わせ
	description.Query = D3D11_QUERY_TIMESTAMP;
	for (Microsoft::WRL::ComPtr<ID3D11Query>& query : m_timestampQueries)
	{
		if (FAILED(device->CreateQuery(&description, &query)))
		{
			return false;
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
	m_markCount = 0;
	context->Begin(m_disjointQuery.Get());
}

void GpuProfiler::Mark(ID3D11DeviceContext* context, const char* name)
{
	if (!m_isEnabled || m_markCount >= MAX_SECTION_COUNT)
	{
		return;
	}
	m_names[m_markCount] = name;
	context->End(m_timestampQueries[m_markCount].Get());
	m_markCount++;
}

void GpuProfiler::EndFrame(ID3D11DeviceContext* context)
{
	if (!m_isEnabled)
	{
		return;
	}

	// 最後の区切りの終わり
	context->End(m_timestampQueries[m_markCount].Get());
	context->End(m_disjointQuery.Get());

	D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint{};
	WaitForData(context, m_disjointQuery.Get(), &disjoint, sizeof(disjoint));

	uint64_t ticks[TIMESTAMP_COUNT] = {};
	for (uint32_t i = 0; i <= m_markCount; i++)
	{
		WaitForData(context, m_timestampQueries[i].Get(), &ticks[i], sizeof(uint64_t));
	}

	// 途中で時計が狂ったフレーム（省電力の切り替えなど）は、数字が当てにならないので捨てる
	if (disjoint.Disjoint || disjoint.Frequency == 0)
	{
		return;
	}

	constexpr uint64_t US_PER_SEC = 1000000;
	for (uint32_t i = 0; i < m_markCount; i++)
	{
		// 時計の進んだ数 ÷ 1秒に進む数 = 秒。マイクロ秒にするため、先に 100 万を掛ける
		m_totalUs[i] += (ticks[i + 1] - ticks[i]) * US_PER_SEC / disjoint.Frequency;
	}
	m_sectionCount = m_markCount;
	m_frameCount++;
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

void GpuProfiler::WaitForData(ID3D11DeviceContext* context, ID3D11Query* query, void* data, uint32_t byteSize)
{
	// GPU の仕事が済むまで、結果は読めない。読めるようになるまで、聞き続ける
	while (context->GetData(query, data, byteSize, 0) != S_OK)
	{
	}
}
