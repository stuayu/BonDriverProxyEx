// ONID/TSID に応じて B25 と B1 のデコーダを切り替える (libaribb25 組み込み版用)
#pragma once
#include <stdlib.h>
#include <utility>
#include <vector>
#include "B1Decoder.h"
#include "scard_shim.h"

extern "C" void set_b1_card_reader_name(const wchar_t *name);

class cCasDecoder {
public:
	enum eType { TYPE_B25, TYPE_B1 };

	cCasDecoder() : m_type(Lookup(0xffffffff)), m_key(0), m_count(0) {}

	int init() { return (m_type == TYPE_B1) ? InitB1() : m_b25.init(); }

	// 選局のたびに呼ぶ
	int reset()
	{
		m_count = 0;
		return (m_type == TYPE_B1) ? m_b1.reset() : m_b25.reset();
	}

	void decode(BYTE *pSrc, DWORD dwSrcSize, BYTE **ppDst, DWORD *pdwDstSize)
	{
		if (!Rules().empty())
			Detect(pSrc, dwSrcSize);
		if (m_type == TYPE_B1)
			m_b1.decode(pSrc, dwSrcSize, ppDst, pdwDstSize);
		else
			m_b25.decode(pSrc, dwSrcSize, ppDst, pdwDstSize);
	}

	// ini の [CardReader] と [CAS] を読む
	static void LoadSettings(const char *szIniPath)
	{
		wchar_t ini[MAX_PATH + 16];
		::MultiByteToWideChar(CP_ACP, 0, szIniPath, -1, ini, MAX_PATH + 16);

		wchar_t name[1024];
		::GetPrivateProfileStringW(L"CardReader", L"B1Name", L"", name, 1024, ini);
		set_b1_card_reader_name(name);

		wchar_t dll[MAX_PATH];
		::GetPrivateProfileStringW(L"CardReader", L"Dll", L"", dll, MAX_PATH, ini);
		if (dll[0] != L'\0')
		{
			// 相対パスは exe のあるフォルダから
			wchar_t path[MAX_PATH * 2];
			if (dll[0] != L'\\' && dll[1] != L':')
			{
				wcscpy_s(path, ini);
				wchar_t *p = wcsrchr(path, L'\\');
				if (p)
					p[1] = L'\0';
				wcscat_s(path, dll);
			}
			else
				wcscpy_s(path, dll);
			bdp_scard_load(path);
		}

		// 書式は EDCB の BonCtrl.ini と同じ「ONID(16進4桁)TSID(16進4桁)=方式」、FFFF は全て
		std::vector<char> section(32768);
		::GetPrivateProfileSectionA("CAS", section.data(), (DWORD)section.size(), szIniPath);
		Rules().clear();
		for (const char *p = section.data(); *p; p += strlen(p) + 1)
		{
			char *end;
			const DWORD key = (DWORD)strtoul(p, &end, 16);
			if (end != p + 8 || *end != '=')
				continue;
			if (_stricmp(end + 1, "B1") == 0)
				Rules().push_back(std::make_pair(key, TYPE_B1));
			else if (_stricmp(end + 1, "B25") == 0)
				Rules().push_back(std::make_pair(key, TYPE_B25));
		}
	}

private:
	static std::vector<std::pair<DWORD, eType> > &Rules()
	{
		static std::vector<std::pair<DWORD, eType> > v;
		return v;
	}

	// ONID+TSID, ONID+FFFF, FFFFFFFF の順。どれもなければ B25
	static eType Lookup(DWORD key)
	{
		const DWORD keys[] = { key, key | 0xffff, 0xffffffff };
		for (DWORD k : keys)
			for (const auto &r : Rules())
				if (r.first == k)
					return r.second;
		return TYPE_B25;
	}

	int InitB1()
	{
		B1Decoder::strip = B25Decoder::strip;
		B1Decoder::multi2_round = B25Decoder::multi2_round;
		B1Decoder::emm_proc = 0;	// libaribb1 は EMM 未対応
		return m_b1.init();
	}

	// 自ストリームの SDT (PID 0x11, table_id 0x42) から ONID と TSID を読む。
	// 選局直後は前のチャンネルのデータが混じり得るので、2回続けて同じ値になってから切り替える
	void Detect(const BYTE *p, DWORD size)
	{
		for (DWORD i = 0; i + 188 <= size;)
		{
			if (p[i] != 0x47 || (i + 188 < size && p[i + 188] != 0x47))
			{
				i++;
				continue;
			}
			const BYTE *ts = p + i;
			i += 188;

			// TEI なし、PUSI あり、PID 0x11
			if ((ts[1] & 0xdf) != 0x40 || ts[2] != 0x11 || !(ts[3] & 0x10))
				continue;
			int off = 4;
			if (ts[3] & 0x20)
				off += 1 + ts[4];
			if (off >= 188)
				continue;
			off += 1 + ts[off];	// pointer_field
			if (off + 10 > 188 || ts[off] != 0x42)
				continue;

			const DWORD tsid = (ts[off + 3] << 8) | ts[off + 4];
			const DWORD onid = (ts[off + 8] << 8) | ts[off + 9];
			const DWORD key = (onid << 16) | tsid;
			if (m_count == 0 || key != m_key)
			{
				m_key = key;
				m_count = 1;
			}
			else if (m_count == 1)
			{
				m_count = 2;
				Switch(Lookup(key));
			}
		}
	}

	void Switch(eType type)
	{
		if (type == m_type)
			return;
		if (m_type == TYPE_B1)
			m_b1.release();
		else
			m_b25.release();
		m_type = type;
		init();	// 失敗してもデコーダが一定間隔で再試行する
	}

	B25Decoder m_b25;
	B1Decoder m_b1;
	eType m_type;
	DWORD m_key;
	int m_count;
};
