#ifndef __B25_DECODER_ADAPTER_H__
#define __B25_DECODER_ADAPTER_H__

#ifdef USE_B25_DECODER_DLL

#include <windows.h>
#include <mutex>
#include <vector>

/////////////////////////////////////////////////////////////////////////////
// IB25Decoderインターフェイスの外部DLLを
// B25Decoderクラスに適合させるアダプタクラス
/////////////////////////////////////////////////////////////////////////////

class B25DecoderAdapter {
public:
	B25DecoderAdapter()
		: m_pB25(NULL)
		, m_index(-1)
	{};
	~B25DecoderAdapter() { unload(); };
	inline int init() { return m_pB25->Initialize(multi2_round); };
	inline int reset() { return m_pB25->Reset(); };
	inline void decode(BYTE *pSrc, DWORD dwSrcSize, BYTE **ppDst, DWORD *pdwDstSize) { m_pB25->Decode(pSrc, dwSrcSize, ppDst, pdwDstSize); };

	// デコーダは一度生成したらRelease()せず、プールに戻して再利用する。
	// libaribb25のDLL版はRelease()がロックを保持したままdelete thisするので、
	// 実行中に呼ぶと解放済みメモリに触れてしまう。DLLも解放しない。
	BOOL load()
	{
		unload();
		std::lock_guard<std::mutex> lock(mutex());
		std::vector<Entry> &entries = pool();

		int index = -1;
		for (int i = 0; i < (int)entries.size(); i++)
		{
			const Entry &e = entries[i];
			// 初期化済みのものは、設定が同じ場合のみ再利用する
			if (!e.bUsed && (e.pB25 == NULL || (e.strip == strip && e.emm_proc == emm_proc && e.multi2_round == multi2_round)))
			{
				index = i;
				break;
			}
		}
		if (index < 0)
		{
			IB25Decoder *pRaw = create();
			if (pRaw == NULL)
				return FALSE;
			// 古いDLL(2018-03より前のlibaribb25等)は毎回同じインスタンスを返す。
			// 複数の配信で共有すると壊れるので、使用中なら2つ目は使わない
			for (const Entry &e : entries)
			{
				if (e.pRaw == pRaw)
					return FALSE;
			}
			Entry e = { pRaw, NULL, FALSE, 0, 0, 0 };
			entries.push_back(e);
			index = (int)entries.size() - 1;
		}

		Entry &e = entries[index];
		if (e.pB25 == NULL)
		{
			// 失敗してもインスタンスはプールに残し、次回また初期化する
			if (e.pRaw->Initialize(multi2_round) == FALSE)
				return FALSE;
			try
			{
				e.pB25 = dynamic_cast<IB25Decoder2 *>(e.pRaw);
			}
#ifdef _WIN32
			catch (std::__non_rtti_object&)
#else
			catch (...)
#endif
			{
				e.pB25 = NULL;
			}
			if (e.pB25 == NULL)
				return FALSE;
			e.pB25->DiscardNullPacket(static_cast<bool>(strip));
			e.pB25->DiscardScramblePacket(false);
			e.pB25->EnableEmmProcess(static_cast<bool>(emm_proc));
			e.strip = strip;
			e.emm_proc = emm_proc;
			e.multi2_round = multi2_round;
		}
		else
		{
			// 前の配信の状態を捨てる
			e.pB25->Reset();
		}
		e.bUsed = TRUE;
		m_index = index;
		m_pB25 = e.pB25;
		return TRUE;
	};
	void unload()
	{
		if (m_index >= 0)
		{
			std::lock_guard<std::mutex> lock(mutex());
			pool()[m_index].bUsed = FALSE;
			m_index = -1;
			m_pB25 = NULL;
		}
	};
	BOOL is_loaded() { return m_pB25 != NULL; };

	// initialize parameter
	static int strip;
	static int emm_proc;
	static int multi2_round;

private:
	struct Entry {
		IB25Decoder *pRaw;
		IB25Decoder2 *pB25;	// 初期化が済むまではNULL
		BOOL bUsed;
		int strip;
		int emm_proc;
		int multi2_round;
	};
	static std::vector<Entry> &pool() { static std::vector<Entry> v; return v; };
	static std::mutex &mutex() { static std::mutex m; return m; };
	// mutex()を取得した状態で呼ぶこと
	static IB25Decoder *create()
	{
		static HMODULE hModule = NULL;
		if (hModule == NULL)
		{
			LPCTSTR names[] = { _T(".\\B25Decoder.dll"), _T(".\\libaribb25.dll"), _T(".\\B1Decoder.dll"), _T(".\\libaribb1.dll") };
			for (LPCTSTR name : names)
			{
				if ((hModule = ::LoadLibrary(name)) != NULL)
					break;
			}
			if (hModule == NULL)
				return NULL;
		}
		IB25Decoder *(*func)() = (IB25Decoder *(*)())::GetProcAddress(hModule, "CreateB25Decoder");
		return func ? func() : NULL;
	};

	IB25Decoder2 *m_pB25;
	int m_index;
};

#endif	// USE_B25_DECODER_DLL

#endif	// __B25_DECODER_ADAPTER_H__
