// libaribb25 のカードアクセスを差し替えるための窓口
#pragma once
#include <windows.h>
#include <winscard.h>

#ifdef __cplusplus
extern "C" {
#endif

// dll が空なら OS の WinSCard、指定があればその WinSCard 互換 DLL (BonCasClient.dll など) を使う。
// 指定した DLL が読めない場合は OS 側に切り替えず、カードアクセスを失敗させる。
void bdp_scard_load(const wchar_t *dll);

LONG bdp_SCardEstablishContext(DWORD scope, LPCVOID r1, LPCVOID r2, LPSCARDCONTEXT context);
LONG bdp_SCardReleaseContext(SCARDCONTEXT context);
LONG bdp_SCardListReaders(SCARDCONTEXT context, LPCWSTR groups, LPWSTR readers, LPDWORD len);
LONG bdp_SCardConnect(SCARDCONTEXT context, LPCWSTR reader, DWORD share, DWORD protocols, LPSCARDHANDLE card, LPDWORD protocol);
LONG bdp_SCardDisconnect(SCARDHANDLE card, DWORD disposition);
LONG bdp_SCardTransmit(SCARDHANDLE card, LPCSCARD_IO_REQUEST sendPci, LPCBYTE send, DWORD sendLen, LPSCARD_IO_REQUEST recvPci, LPBYTE recv, LPDWORD recvLen);

#ifdef __cplusplus
}
#endif
