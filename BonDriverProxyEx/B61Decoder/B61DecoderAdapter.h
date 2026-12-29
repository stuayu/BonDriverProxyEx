// B61DecoderAdapter.h: B61Decoder.dll を LoadLibrary で読み込むアダプタ。
// B25Decoder/B25DecoderAdapter.h と同じ形。Initialize は CB61Decoder 側で
// 冪等なので load() 内と init() の二重呼び出しでも問題ない。
#ifndef __B61_DECODER_ADAPTER_H__
#define __B61_DECODER_ADAPTER_H__

#include <exception>
#include <tchar.h>
#include <windows.h>

#include "IB61Decoder.h"

class B61DecoderAdapter {
public:
	B61DecoderAdapter()
		: m_pB61(NULL)
		, m_hModule(NULL)
	{};
	~B61DecoderAdapter() { unload(); };
	inline int init() { return m_pB61->Initialize() ? 1 : 0; };
	inline void release() { unload(); };
	inline BOOL is_loaded() { return m_pB61 != NULL; };

	inline void decode(BYTE *pSrc, DWORD dwSrcSize, BYTE **ppDst, DWORD *pdwDstSize)
	{
		if (m_pB61)
			m_pB61->Decode(pSrc, dwSrcSize, ppDst, pdwDstSize);
	};
	inline int reset() { return m_pB61 ? (m_pB61->Reset() ? 1 : 0) : 0; };

	BOOL load()
	{
		unload();

		m_hModule = ::LoadLibrary(_T(".\\B61Decoder.dll"));
		if (m_hModule == NULL)
			return FALSE;
		IB61Decoder *(*func)();
		func = (IB61Decoder *(*)())::GetProcAddress(m_hModule, "CreateB61Decoder");
		if (!func) {
			unload();
			return FALSE;
		}
		IB61Decoder *pB61 = func();
		BOOL ret = TRUE;
		if (pB61->Initialize() == FALSE) {
			pB61->Release();
			ret = FALSE;
		} else {
			try {
				m_pB61 = dynamic_cast<IB61Decoder2 *>(pB61);
				if (m_pB61 != NULL) {
					m_pB61->SetStripNullPacket(static_cast<bool>(strip));
					m_pB61->SetStripHeaderCompressed(static_cast<bool>(stripHdr));
				}
			} catch (std::exception &) {
				m_pB61 = NULL;
				pB61->Release();
				ret = FALSE;
			}
		}
		if (ret == FALSE)
			unload();

		return ret;
	};
	void unload()
	{
		if (m_pB61 != NULL) {
			// Release() はインスタンスを delete する。
			m_pB61->Release();
			m_pB61 = NULL;
		}
		if (m_hModule != NULL) {
			::FreeLibrary(m_hModule);
			m_hModule = NULL;
		}
	};

	// initialize parameter
	static int strip;
	static int stripHdr;

private:
	IB61Decoder2 *m_pB61;
	HMODULE m_hModule;
};

#endif // __B61_DECODER_ADAPTER_H__
