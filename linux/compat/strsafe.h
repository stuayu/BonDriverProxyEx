#ifndef BDP_LINUX_STRSAFE_H
#define BDP_LINUX_STRSAFE_H
#include <windows.h>
inline int StringCchPrintfW(WCHAR*, size_t, const WCHAR*, ...){ return 0; }
#endif
