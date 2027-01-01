#ifndef BDP_LINUX_TCHAR_H
#define BDP_LINUX_TCHAR_H
#include <windows.h>
#include <cstring>
#include <cstdio>
#include <cwchar>
inline size_t _tcslen(const char16_t *s){ size_t n=0; while(s[n]) ++n; return n; }
inline char16_t *_tcsrchr(char16_t *s, char16_t c){ char16_t *r=nullptr; for(;*s;s++) if(*s==c) r=const_cast<char16_t*>(s); return r; }
inline int _tcscmp(const char16_t *a, const char16_t *b){ while(*a && *a==*b){++a;++b;} return (int)*a-(int)*b; }
inline int _tcscpy_s(char16_t *dst, size_t n, const char16_t *src){ size_t l=_tcslen(src); if(l+1>n) return 1; std::memcpy(dst,src,(l+1)*sizeof(char16_t)); return 0; }
inline char16_t *_tcscat(char16_t *dst, const char16_t *src){ size_t d=_tcslen(dst); std::memcpy(dst+d,src,(_tcslen(src)+1)*sizeof(char16_t)); return dst; }
inline int wsprintf(char16_t *dst, const char16_t *fmt, ...){ (void)dst;(void)fmt; return 0; }
inline int _tprintf(const char16_t*, ...){ return 0; }
inline void _tsetlocale(int, const char16_t*){}
inline int _tsplitpath_s(const char16_t*, char*, size_t, char*, size_t, char*, size_t, char*, size_t){ return 0; }
inline int _tmakepath_s(char16_t*, size_t, const char16_t*, const char16_t*, const char16_t*, const char16_t*){ return 0; }
#endif
