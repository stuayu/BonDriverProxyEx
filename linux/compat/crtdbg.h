#ifndef BDP_LINUX_CRTDBG_H
#define BDP_LINUX_CRTDBG_H
#include <cstdio>
#define _CRT_WARN 1
#define _CRT_ERROR 2
#define _CRTDBG_MODE_FILE 0
#define _CRTDBG_MODE_DEBUG 1
#define _CRTDBG_ALLOC_MEM_DF 1
#define _CRTDBG_LEAK_CHECK_DF 2
inline int _RPT0(int, const char *f){ std::fprintf(stderr,"%s",f); return 0; }
inline int _RPT1(int, const char *f, ...){ std::fprintf(stderr,f); return 0; }
inline int _RPT2(int, const char *f, ...){ std::fprintf(stderr,f); return 0; }
inline int _RPT3(int, const char *f, ...){ std::fprintf(stderr,f); return 0; }
inline int _RPT4(int, const char *f, ...){ std::fprintf(stderr,f); return 0; }
inline int _CrtSetDbgFlag(int){ return 0; }
inline int _CrtSetReportMode(int, int){ return 0; }
inline void _CrtSetReportFile(int, void*){}
struct _CrtMemState { int dummy; };
inline void _CrtMemCheckpoint(_CrtMemState*){}
inline int _CrtMemDifference(_CrtMemState*, _CrtMemState*, _CrtMemState*){ return 0; }
inline void _CrtMemDumpStatistics(_CrtMemState*){}
inline void _CrtMemDumpAllObjectsSince(_CrtMemState*){}
#endif
