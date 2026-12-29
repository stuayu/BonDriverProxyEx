// IB61Decoder.h: IB61Decoder クラスのインターフェイス
// IB25Decoder.h (libaribb25 / HaijinW 版) と同じ形にし、
// B25DecoderAdapter と同じ要領で DLL として読み込めるようにする。
// 入力は TS ではなく TLV/MMTS (BS4K/BS8K チューナの生出力)、
// 出力は復号済み TLV/MMTS。188 バイト単位の TS 前提はない。
//
// 備考: 元の IB25Decoder.h は windows.h 前提のため Visual Studio
// 専用だったが、テストを mingw / Linux の clang でもビルドできる
// ように Win32 型だけフォールバックで定義している。

#pragma once

#if defined(_WIN32)
#include <windows.h>
#else
#include <cstddef>
#include <cstdint>
typedef unsigned char BYTE;
typedef unsigned long DWORD;
typedef unsigned short WORD;
typedef int BOOL;
#ifndef TRUE
#define TRUE 1
#endif
#ifndef FALSE
#define FALSE 0
#endif
#endif

///////////////////////////////////////////////////////////////////////////////
// B61デコーダインタフェース
// Initialize は冪等 (再呼び出しは Reset 相当)。
// Release は this を delete する (CB25Decoder::Release と同じ契約)。
// Decode / Flush が返す *ppDst は次回 Decode/Flush/Reset/Release まで有効。
///////////////////////////////////////////////////////////////////////////////

class IB61Decoder
{
public:
	virtual const BOOL Initialize(DWORD dwReserved = 0) = 0;
	virtual void Release(void) = 0;

	virtual const BOOL Decode(BYTE *pSrcBuf, const DWORD dwSrcSize, BYTE **ppDstBuf, DWORD *pdwDstSize) = 0;
	virtual const BOOL Flush(BYTE **ppDstBuf, DWORD *pdwDstSize) = 0;
	virtual const BOOL Reset(void) = 0;
};


///////////////////////////////////////////////////////////////////////////////
// B61デコーダインタフェース2
///////////////////////////////////////////////////////////////////////////////

class IB61Decoder2 : public IB61Decoder
{
public:
	enum	// エラー種別 (B25 の DS_* 相当)
	{
		DS_NO_ERROR		= 0x00000000UL,		// エラーなし正常
		DS_ACAS_ERROR	= 0x00000001UL,		// ACASカードエラー
		DS_UNDECRYPTED	= 0x00000002UL		// 復号できなかったパケットがあった
	};

	virtual void SetStripNullPacket(const bool bEnable = true) = 0;
	virtual void SetStripHeaderCompressed(const bool bEnable = true) = 0;

	virtual const DWORD GetInputPacketNum(void) const = 0;
	virtual const DWORD GetOutputPacketNum(void) const = 0;
	virtual const DWORD GetSyncErrNum(void) const = 0;
	virtual const DWORD GetFormatErrNum(void) const = 0;
	virtual const DWORD GetScramblePacketNum(void) const = 0;
	virtual const DWORD GetEcmProcessNum(void) const = 0;
};
