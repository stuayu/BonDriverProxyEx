#include "scard_shim.h"

typedef LONG (WINAPI *EstablishFn)(DWORD, LPCVOID, LPCVOID, LPSCARDCONTEXT);
typedef LONG (WINAPI *ReleaseFn)(SCARDCONTEXT);
typedef LONG (WINAPI *ListReadersFn)(SCARDCONTEXT, LPCWSTR, LPWSTR, LPDWORD);
typedef LONG (WINAPI *ConnectFn)(SCARDCONTEXT, LPCWSTR, DWORD, DWORD, LPSCARDHANDLE, LPDWORD);
typedef LONG (WINAPI *DisconnectFn)(SCARDHANDLE, DWORD);
typedef LONG (WINAPI *TransmitFn)(SCARDHANDLE, LPCSCARD_IO_REQUEST, LPCBYTE, DWORD, LPSCARD_IO_REQUEST, LPBYTE, LPDWORD);

static EstablishFn pEstablish = SCardEstablishContext;
static ReleaseFn pRelease = SCardReleaseContext;
static ListReadersFn pListReaders = SCardListReadersW;
static ConnectFn pConnect = SCardConnectW;
static DisconnectFn pDisconnect = SCardDisconnect;
static TransmitFn pTransmit = SCardTransmit;

void bdp_scard_load(const wchar_t *dll)
{
	HMODULE module;

	if (dll == NULL || dll[0] == L'\0')
		return;

	module = LoadLibraryExW(dll, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
	pEstablish = module ? (EstablishFn)GetProcAddress(module, "SCardEstablishContext") : NULL;
	pRelease = module ? (ReleaseFn)GetProcAddress(module, "SCardReleaseContext") : NULL;
	pListReaders = module ? (ListReadersFn)GetProcAddress(module, "SCardListReadersW") : NULL;
	pConnect = module ? (ConnectFn)GetProcAddress(module, "SCardConnectW") : NULL;
	pDisconnect = module ? (DisconnectFn)GetProcAddress(module, "SCardDisconnect") : NULL;
	pTransmit = module ? (TransmitFn)GetProcAddress(module, "SCardTransmit") : NULL;

	if (!pEstablish || !pRelease || !pListReaders || !pConnect || !pDisconnect || !pTransmit)
	{
		OutputDebugStringW(L"BonDriverProxyEx: cannot use the card DLL specified by [CardReader] Dll\n");
		pEstablish = NULL;
	}
}

// pEstablish が NULL ならコンテキストが作れないので、他の関数は呼ばれない
LONG bdp_SCardEstablishContext(DWORD scope, LPCVOID r1, LPCVOID r2, LPSCARDCONTEXT context)
{
	return pEstablish ? pEstablish(scope, r1, r2, context) : SCARD_E_NO_SERVICE;
}

LONG bdp_SCardReleaseContext(SCARDCONTEXT context)
{
	return pRelease(context);
}

LONG bdp_SCardListReaders(SCARDCONTEXT context, LPCWSTR groups, LPWSTR readers, LPDWORD len)
{
	return pListReaders(context, groups, readers, len);
}

LONG bdp_SCardConnect(SCARDCONTEXT context, LPCWSTR reader, DWORD share, DWORD protocols, LPSCARDHANDLE card, LPDWORD protocol)
{
	return pConnect(context, reader, share, protocols, card, protocol);
}

LONG bdp_SCardDisconnect(SCARDHANDLE card, DWORD disposition)
{
	return pDisconnect(card, disposition);
}

LONG bdp_SCardTransmit(SCARDHANDLE card, LPCSCARD_IO_REQUEST sendPci, LPCBYTE send, DWORD sendLen, LPSCARD_IO_REQUEST recvPci, LPBYTE recv, LPDWORD recvLen)
{
	return pTransmit(card, sendPci, send, sendLen, recvPci, recv, recvLen);
}
