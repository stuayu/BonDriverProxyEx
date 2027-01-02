#ifndef BDP_LINUX_WINDOWS_H
#define BDP_LINUX_WINDOWS_H
#ifdef _WIN32
#error "linux/compat/windows.h must not be used on Windows"
#endif
#include <cerrno>
#include <cctype>
#include <cstdarg>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <thread>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <unistd.h>
#include <dlfcn.h>
#include <atomic>
#include <algorithm>
#include <string>
#include <strings.h>
#include <vector>
#include <map>
#include <mutex>

// Types: match the Linux BonDriver ABI (char16_t / 32-bit DWORD).
typedef unsigned char BYTE;
typedef unsigned short WORD;
typedef unsigned int DWORD;
typedef int BOOL;
typedef long LONG;
typedef unsigned long ULONG;
typedef unsigned long long ULONGLONG;
typedef char16_t WCHAR;
typedef char16_t TCHAR;
typedef const char16_t *LPCTSTR;
typedef char16_t *LPTSTR;
typedef const char *LPCSTR;
typedef char *LPSTR;
typedef const WCHAR *LPCWSTR;
typedef WCHAR *LPWSTR;
typedef void *LPVOID;
typedef const void *LPCVOID;
typedef void *HANDLE;
typedef void *HINSTANCE;
typedef void *HMODULE;
typedef int SOCKET;
typedef void *HWND;
typedef void *HICON;
typedef void *HCURSOR;
typedef void *HBRUSH;
typedef void *HMENU;
typedef void *HPALETTE;
typedef unsigned long HRESULT;
typedef unsigned long EXECUTION_STATE;
typedef unsigned int UINT;
typedef unsigned int WPARAM;
typedef long LPARAM;
typedef long LRESULT;
typedef void *LPVOID;
#define TRUE 1
#define FALSE 0
#ifndef NULL
#define NULL nullptr
#endif
#define INVALID_HANDLE_VALUE ((HANDLE)-1)
#define INVALID_SOCKET (-1)
#define SOCKET_ERROR (-1)
#define INFINITE 0xFFFFFFFFu
#define WAIT_OBJECT_0 0u
#define WAIT_TIMEOUT 0x102u
#define WAIT_ABANDONED 0x80u
#define WAIT_FAILED 0xFFFFFFFFu
#define MAX_PATH 260
#define CP_ACP 0
#define FILE_APPEND_DATA 4
#define FILE_SHARE_READ 1
#define FILE_SHARE_WRITE 2
#define GENERIC_READ 0x80000000u
#define GENERIC_WRITE 0x40000000u
#define OPEN_EXISTING 3
#define CREATE_ALWAYS 2
#define OPEN_ALWAYS 4
#define FILE_ATTRIBUTE_NORMAL 0x80u
#define FILE_END 2
#define FILE_CURRENT 1
#define FILE_BEGIN 0
#define ERROR_SUCCESS 0
#define S_OK 0
#define ERROR_TIMEOUT 0x8000001Bu
#define SD_BOTH 2
#define SD_SEND 1
#define SD_RECEIVE 0
#define THREAD_PRIORITY_IDLE -15
#define THREAD_PRIORITY_LOWEST -2
#define THREAD_PRIORITY_BELOW_NORMAL -1
#define THREAD_PRIORITY_NORMAL 0
#define THREAD_PRIORITY_ABOVE_NORMAL 1
#define THREAD_PRIORITY_HIGHEST 2
#define THREAD_PRIORITY_TIME_CRITICAL 15
#define NORMAL_PRIORITY_CLASS 0x20u
#define IDLE_PRIORITY_CLASS 0x40u
#define HIGH_PRIORITY_CLASS 0x80u
#define REALTIME_PRIORITY_CLASS 0x100u
#define ABOVE_NORMAL_PRIORITY_CLASS 0x8000u
#define BELOW_NORMAL_PRIORITY_CLASS 0x4000u
#define ES_SYSTEM_REQUIRED 0x1u
#define ES_DISPLAY_REQUIRED 0x2u
#define ES_CONTINUOUS 0x80000000u
#define ES_AWAYMODE_REQUIRED 0x40u
#define COINIT_APARTMENTTHREADED 2u
#define COINIT_DISABLE_OLE1DDE 0x40u
#define COINIT_SPEED_OVER_MEMORY 0x80u
#define GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS 0x4u
#define GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT 0x2u
#define EXCEPTION_EXECUTE_HANDLER 1
#define VER_MAJORVERSION 0x2u
#define VER_GREATER_EQUAL 3
#define HIWORD(l) ((WORD)(((DWORD)(l) >> 16) & 0xFFFF))
#define LOWORD(l) ((WORD)((DWORD)(l) & 0xFFFF))
#define MAKEWORD(a,b) ((WORD)(((BYTE)(a)) | ((WORD)((BYTE)(b)) << 8)))
#define _countof(a) (sizeof(a)/sizeof((a)[0]))
#define WINAPI
#define CALLBACK
#define APIENTRY
#define __declspec(x)
#define __stdcall
#define __cdecl
#define __fastcall
#define _T(x) u##x
#define _countof(a) (sizeof(a)/sizeof((a)[0]))
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS 1
#endif
#ifndef _DEBUG
#define _DEBUG 0
#endif
#ifndef NDEBUG
// keep _DEBUG 0 for release-like build
#endif

struct CRITICAL_SECTION { pthread_mutex_t m; };
struct FILETIME { DWORD dwLowDateTime; DWORD dwHighDateTime; };
struct SYSTEMTIME {
  WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds;
};
struct OSVERSIONINFOEXA {
  DWORD dwOSVersionInfoSize, dwMajorVersion, dwMinorVersion, dwBuildNumber, dwPlatformId;
  char szCSDVersion[128]; DWORD dwServicePackMajor, dwServicePackMinor, dwSuiteMask;
  BYTE bProductType, bReserved;
};
struct SECURITY_ATTRIBUTES { DWORD nLength; void *lpSecurityDescriptor; BOOL bInheritHandle; };

inline void InitializeCriticalSection(CRITICAL_SECTION *cs){ pthread_mutexattr_t a; pthread_mutexattr_init(&a); pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE); pthread_mutex_init(&cs->m, &a); pthread_mutexattr_destroy(&a); }
inline void DeleteCriticalSection(CRITICAL_SECTION *cs){ pthread_mutex_destroy(&cs->m); }
inline void EnterCriticalSection(CRITICAL_SECTION *cs){ pthread_mutex_lock(&cs->m); }
inline void LeaveCriticalSection(CRITICAL_SECTION *cs){ pthread_mutex_unlock(&cs->m); }
inline BOOL InitializeCriticalSectionAndSpinCount(CRITICAL_SECTION *cs, DWORD){ InitializeCriticalSection(cs); return TRUE; }

// All waitable state (events and thread completion) is guarded by one mutex and
// announced on one condition variable, so waiting on several handles needs no polling.
// Never destroyed: detached threads may still be waiting while the process exits, and
// destroying a condition variable with waiters blocks forever.
inline std::mutex &bdpWaitMutex(){ static std::mutex *m = new std::mutex; return *m; }
inline std::condition_variable &bdpWaitCv(){ static std::condition_variable *c = new std::condition_variable; return *c; }

struct BdpHandle {
  enum Kind { kEvent, kThread, kFile, kModule } kind = kEvent;
  int signaled = 0; int manual = 0;
  std::thread *th = nullptr;
  // Shared with the thread itself: the handle may be closed while the thread still runs.
  std::shared_ptr<bool> done = std::make_shared<bool>(false);
  int fd = -1;
  ~BdpHandle(){ if(th && th->joinable()) th->detach(); delete th; if(fd>=0) ::close(fd); }
};
inline BdpHandle *bdpMakeHandle(BdpHandle::Kind k){ auto *h=new BdpHandle(); h->kind=k; return h; }
// Call with bdpWaitMutex() held.
inline bool bdpHandleSignaled(BdpHandle *h){
  if(!h) return false;
  if(h->kind==BdpHandle::kThread) return *h->done;
  if(h->kind==BdpHandle::kEvent) return h->signaled!=0;
  return false;
}
inline void bdpConsumeIfAuto(BdpHandle *h){
  if(h && h->kind==BdpHandle::kEvent && !h->manual) h->signaled=0;
}
inline DWORD bdpWaitHelper(HANDLE *arr, DWORD n, BOOL waitAll, DWORD ms){
  DWORD result = WAIT_TIMEOUT;
  auto ready = [&]() -> bool {
    if(waitAll){
      for(DWORD i=0;i<n;i++) if(!bdpHandleSignaled((BdpHandle*)arr[i])) return false;
      for(DWORD i=0;i<n;i++) bdpConsumeIfAuto((BdpHandle*)arr[i]);
      result = WAIT_OBJECT_0; return true;
    }
    for(DWORD i=0;i<n;i++) if(bdpHandleSignaled((BdpHandle*)arr[i])){
      bdpConsumeIfAuto((BdpHandle*)arr[i]); result = WAIT_OBJECT_0+i; return true;
    }
    return false;
  };
  std::unique_lock<std::mutex> lock(bdpWaitMutex());
  if(ms==INFINITE) bdpWaitCv().wait(lock, ready);
  else bdpWaitCv().wait_for(lock, std::chrono::milliseconds(ms), ready);
  return result;
}
inline HANDLE CreateEvent(void*, BOOL manual, BOOL initial, const void*){ auto *h=bdpMakeHandle(BdpHandle::kEvent); h->manual=manual?1:0; h->signaled=initial?1:0; return h; }
inline BOOL SetEvent(HANDLE h){ auto *p=(BdpHandle*)h; if(!p||p->kind!=BdpHandle::kEvent) return FALSE; { std::lock_guard<std::mutex> l(bdpWaitMutex()); p->signaled=1; } bdpWaitCv().notify_all(); return TRUE; }
inline BOOL ResetEvent(HANDLE h){ auto *p=(BdpHandle*)h; if(!p||p->kind!=BdpHandle::kEvent) return FALSE; std::lock_guard<std::mutex> l(bdpWaitMutex()); p->signaled=0; return TRUE; }
inline DWORD WaitForSingleObject(HANDLE h, DWORD ms){ return bdpWaitHelper(&h,1,FALSE,ms); }
inline DWORD WaitForMultipleObjects(DWORD n, HANDLE *arr, BOOL waitAll, DWORD ms){ return bdpWaitHelper(arr,n,waitAll,ms); }
inline BOOL CloseHandle(HANDLE h){ delete (BdpHandle*)h; return TRUE; }
typedef DWORD (WINAPI *LPTHREAD_START_ROUTINE)(LPVOID);
inline HANDLE CreateThread(void*, size_t, LPTHREAD_START_ROUTINE fn, LPVOID param, DWORD, DWORD *tid){
  auto *h=bdpMakeHandle(BdpHandle::kThread);
  auto done = h->done;
  h->th = new std::thread([done,fn,param]{ fn(param); { std::lock_guard<std::mutex> l(bdpWaitMutex()); *done=true; } bdpWaitCv().notify_all(); });
  if(tid) *tid = (DWORD)0;
  return h;
}
inline BOOL SetThreadPriority(HANDLE, int){ return TRUE; }
inline BOOL SetPriorityClass(void*, DWORD){ return TRUE; }
inline void *GetCurrentProcess(){ return nullptr; }
inline HANDLE GetCurrentThread(){ return nullptr; }
inline EXECUTION_STATE SetThreadExecutionState(EXECUTION_STATE es){ (void)es; return 0; }
inline DWORD GetLastError(){ return (DWORD)errno; }
inline void Sleep(DWORD ms){ if(ms) std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
inline DWORD GetTickCount(){ auto now=std::chrono::steady_clock::now().time_since_epoch(); return (DWORD)std::chrono::duration_cast<std::chrono::milliseconds>(now).count(); }
inline ULONGLONG GetTickCount64(){ auto now=std::chrono::steady_clock::now().time_since_epoch(); return (ULONGLONG)std::chrono::duration_cast<std::chrono::milliseconds>(now).count(); }
inline LONG InterlockedIncrement(LONG volatile *p){ return __sync_add_and_fetch(p,1); }
inline LONG InterlockedDecrement(LONG volatile *p){ return __sync_sub_and_fetch(p,1); }
inline LONG InterlockedExchange(LONG volatile *p, LONG v){ return __sync_lock_test_and_set(p, v); }
inline void OutputDebugStringA(const char*){}
inline void OutputDebugStringW(const WCHAR*){}
#define COINIT_MULTITHREADED 0
inline HRESULT CoInitializeEx(void*, DWORD){ return 0; }
inline void CoUninitialize(){}
#define SUCCEEDED(x) ((HRESULT)(x)>=0)
#define FAILED(x) ((HRESULT)(x)<0)

// UTF-8 <-> UTF-16 (char16_t) helpers
namespace bdp_detail {
inline std::string utf16ToUtf8(const char16_t *s){
  std::string out;
  for(const char16_t *p=s; *p; ){
    uint32_t cp; char16_t c=*p++;
    if(c>=0xD800 && c<=0xDBFF && p[1] && p[0]>=0xDC00 && p[0]<=0xDFFF){ cp=0x10000+((c-0xD800)<<10)+(p[0]-0xDC00); ++p; }
    else cp=c;
    if(cp<0x80) out.push_back((char)cp);
    else if(cp<0x800){ out.push_back((char)(0xC0|(cp>>6))); out.push_back((char)(0x80|(cp&0x3F))); }
    else if(cp<0x10000){ out.push_back((char)(0xE0|(cp>>12))); out.push_back((char)(0x80|((cp>>6)&0x3F))); out.push_back((char)(0x80|(cp&0x3F))); }
    else { out.push_back((char)(0xF0|(cp>>18))); out.push_back((char)(0x80|((cp>>12)&0x3F))); out.push_back((char)(0x80|((cp>>6)&0x3F))); out.push_back((char)(0x80|(cp&0x3F))); }
  }
  return out;
}
inline std::u16string utf8ToUtf16(const char *s){
  std::u16string out;
  const unsigned char *p=(const unsigned char*)s;
  while(*p){
    uint32_t cp; unsigned char c=*p++;
    if(c<0x80) cp=c;
    else if((c&0xE0)==0xC0 && p[0]){ cp=((c&0x1F)<<6)|(p[0]&0x3F); ++p; }
    else if((c&0xF0)==0xE0 && p[0] && p[1]){ cp=((c&0x0F)<<12)|((p[0]&0x3F)<<6)|(p[1]&0x3F); p+=2; }
    else if((c&0xF8)==0xF0 && p[0] && p[1] && p[2]){ cp=((c&0x07)<<18)|((p[0]&0x3F)<<12)|((p[1]&0x3F)<<6)|(p[2]&0x3F); p+=3; }
    else cp=0xFFFD;
    if(cp<0x10000) out.push_back((char16_t)cp);
    else { cp-=0x10000; out.push_back((char16_t)(0xD800+(cp>>10))); out.push_back((char16_t)(0xDC00+(cp&0x3FF))); }
  }
  return out;
}
inline std::u16string utf8ToUtf16(std::string const &s){ return utf8ToUtf16(s.c_str()); }
inline std::string pathFromAddress(void *ret){
  if(ret){ Dl_info info; if(dladdr(ret,&info) && info.dli_fname) return info.dli_fname; }
  char buf[PATH_MAX]; ssize_t n=readlink("/proc/self/exe",buf,sizeof(buf)-1); if(n>0){ buf[n]=0; return buf; }
  return "";
}
inline std::string dirFromAddress(void *ret){
  std::string f=pathFromAddress(ret); auto pos=f.find_last_of('/'); return pos==std::string::npos ? std::string(".") : f.substr(0,pos);
}
inline std::string callerPath(){ return pathFromAddress(nullptr); }
inline std::string normalizePath(const std::string &in){
  std::string s=in; for(auto &c:s) if(c=='\\') c='/';
  if(s.rfind("./",0)==0) s=s.substr(2);
  else if(s.rfind(".\\",0)==0) s=s.substr(2);
  return s;
}
inline bool fileExists(const std::string &p){ struct stat st; return ::stat(p.c_str(),&st)==0; }
}
// Ini parsing: section/key case-insensitive, ';' and '#' full-line comments, key=value.
namespace bdp_detail {
// compares section/key without case but keeps the spelling of the file, as Windows does
struct IniLess { typedef std::pair<std::string,std::string> K;
  static std::string low(const std::string &s){ std::string r; for(char c:s) r.push_back((char)std::tolower((unsigned char)c)); return r; }
  bool operator()(const K &a, const K &b) const { return std::make_pair(low(a.first),low(a.second)) < std::make_pair(low(b.first),low(b.second)); } };
typedef std::map<std::pair<std::string,std::string>, std::string, IniLess> IniMap;
inline IniMap readIni(const char *path){
  IniMap m;
  FILE *f=std::fopen(path,"r"); if(!f) return m;
  std::string section; char buf[65536];
  while(std::fgets(buf,sizeof(buf),f)){
    std::string line=buf; while(!line.empty() && (line.back()=='\n'||line.back()=='\r')) line.pop_back();
    size_t a=line.find_first_not_of(" \t"); if(a==std::string::npos) continue; if(line[a]==';'||line[a]=='#') continue;
    if(line[a]=='['){ auto b=line.find(']',a); if(b!=std::string::npos) section=line.substr(a+1,b-a-1); continue; }
    auto eq=line.find('=',a); if(eq==std::string::npos) continue;
    std::string k=line.substr(a,eq-a); while(!k.empty() && (k.back()==' '||k.back()=='\t')) k.pop_back();
    std::string v=line.substr(eq+1); while(!v.empty() && (v.front()==' '||v.front()=='\t')) v.erase(v.begin());
    m[{section,k}]=v;
  }
  std::fclose(f); return m;
}
template<typename M> inline bool iniLookup(const M &m, const char *sec, const char *key, std::string &out){
  auto it=m.find({sec,key}); if(it==m.end()) return false; out=it->second; return true;
}
}
inline DWORD GetPrivateProfileStringA(const char *sec, const char *key, const char *defv, char *dst, DWORD n, const char *file){
  std::string v=defv?defv:"";
  if(file && file[0]){ auto m=bdp_detail::readIni(file); std::string found; if(bdp_detail::iniLookup(m,sec,key,found)) v=found; }
  if(n>0){ DWORD c=(DWORD)std::min<size_t>(v.size(), n-1); std::memcpy(dst,v.data(),c); dst[c]=0; return c; }
  return 0;
}
inline DWORD GetPrivateProfileStringW(const WCHAR *sec, const WCHAR *key, const WCHAR *defv, WCHAR *dst, DWORD n, const WCHAR *file){
  std::string s=bdp_detail::utf16ToUtf8(sec), k=bdp_detail::utf16ToUtf8(key), d=defv?bdp_detail::utf16ToUtf8(defv):"", f=file?bdp_detail::utf16ToUtf8(file):"";
  char tmp2[65536]; DWORD got=GetPrivateProfileStringA(s.c_str(),k.c_str(),d.c_str(),tmp2,sizeof(tmp2),f.c_str()); (void)got;
  std::u16string conv=bdp_detail::utf8ToUtf16(tmp2);
  if(n>0){ DWORD c=(DWORD)std::min<size_t>(conv.size(), n-1); std::memcpy(dst,conv.data(),c*sizeof(WCHAR)); dst[c]=0; return c; }
  return 0;
}
inline int GetPrivateProfileIntA(const char *sec, const char *key, int defv, const char *file){
  char buf[65536]; if(GetPrivateProfileStringA(sec,key,"",buf,sizeof(buf),file) && buf[0]) return std::atoi(buf); return defv;
}
inline int GetPrivateProfileIntW(const WCHAR *sec, const WCHAR *key, int defv, const WCHAR *file){
  std::string s=bdp_detail::utf16ToUtf8(sec), k=bdp_detail::utf16ToUtf8(key), f=file?bdp_detail::utf16ToUtf8(file):"";
  return GetPrivateProfileIntA(s.c_str(),k.c_str(),defv,f.c_str());
}
inline DWORD GetPrivateProfileSectionA(const char *sec, char *dst, DWORD n, const char *file){
  if(n==0) return 0; if(file && file[0]){ auto m=bdp_detail::readIni(file); std::string ls; for(const char *p=sec;*p;p++) ls.push_back((char)std::tolower((unsigned char)*p));
    size_t used=0; for(auto &kv:m){ if(bdp_detail::IniLess::low(kv.first.first)!=ls) continue; std::string entry=kv.first.second+"="+kv.second; if(used+entry.size()+1>=n) break; std::memcpy(dst+used,entry.data(),entry.size()+1); used+=entry.size()+1; } if(used<n) dst[used]=0; return (DWORD)used; }
  dst[0]=0; return 0;
}
// Module / DLL loading
inline HMODULE LoadLibraryA(const char *name){
  if(!name||!*name) return NULL;
  std::string base=bdp_detail::normalizePath(name);
  std::vector<std::string> cands;
  auto add=[&](std::string v){ if(!v.empty() && std::find(cands.begin(),cands.end(),v)==cands.end()) cands.push_back(v); };
  add(base);
  if(base.size()>4 && base.compare(base.size()-4,4,".dll")==0) add(base.substr(0,base.size()-4)+".so");
  if(base.find('/')==std::string::npos){
    Dl_info di_; dladdr((void*)&LoadLibraryA, &di_); std::string d = di_.dli_fname ? std::string(di_.dli_fname) : std::string(); { auto pos=d.find_last_of('/'); d = pos==std::string::npos ? std::string(".") : d.substr(0,pos); } add(d+"/"+base);
    if(base.size()>4 && base.compare(base.size()-4,4,".dll")==0) add(d+"/"+base.substr(0,base.size()-4)+".so");
    add("./"+base);
  }
  // Also try .so form of a bare basename even when a .dll name was given in a directory
  for(const auto &c : cands){ void *h=dlopen(c.c_str(), RTLD_NOW|RTLD_LOCAL); if(h) return h; }
  return NULL;
}
inline HMODULE LoadLibraryW(const WCHAR *name){ return LoadLibraryA(bdp_detail::utf16ToUtf8(name).c_str()); }
inline HMODULE LoadLibrary(const WCHAR *name){ return LoadLibraryW(name); }
inline void *GetProcAddress(HMODULE h, const char *name){ return h ? dlsym(h, name) : nullptr; }
inline BOOL FreeLibrary(HMODULE h){ return h ? (dlclose(h)?FALSE:TRUE) : FALSE; }
inline HMODULE GetModuleHandle(const char *name){ (void)name; return nullptr; }
inline BOOL GetModuleHandleExW(DWORD flags, const WCHAR *addr, HMODULE *out){
  (void)flags; if(!out) return FALSE;
  // Return a non-NULL token; GetModuleFileNameW resolves via caller address.
  *out = (HMODULE)1; (void)addr; return TRUE;
}
inline DWORD GetModuleFileNameA(HMODULE, char *dst, DWORD n){
  Dl_info di_; std::string p = dladdr((void*)&GetModuleFileNameA, &di_) && di_.dli_fname ? std::string(di_.dli_fname) : bdp_detail::pathFromAddress(nullptr);
  if(n>0){ DWORD c=(DWORD)std::min<size_t>(p.size(), n-1); std::memcpy(dst,p.data(),c); dst[c]=0; return c; }
  return 0;
}
inline DWORD GetModuleFileNameW(HMODULE, WCHAR *dst, DWORD n){
  char tmp[PATH_MAX]; DWORD got=GetModuleFileNameA(nullptr,tmp,sizeof(tmp));
  std::u16string conv=bdp_detail::utf8ToUtf16(got?tmp:"");
  if(n>0){ DWORD c=(DWORD)std::min<size_t>(conv.size(), n-1); std::memcpy(dst,conv.data(),c*sizeof(WCHAR)); dst[c]=0; return c; }
  return 0;
}
// wchar_t overloads for DropLog.h (std::wstring)
inline DWORD GetModuleFileNameW(HMODULE, wchar_t *dst, DWORD n){
  char tmp[PATH_MAX]; DWORD got=GetModuleFileNameA(nullptr,tmp,sizeof(tmp));
  if(n>0){ DWORD c=(DWORD)std::min<size_t>(got, n-1); for(DWORD i=0;i<c;i++) dst[i]=(wchar_t)(unsigned char)tmp[i]; dst[c]=0; return c; }
  return 0;
}
// File I/O
inline HANDLE CreateFileA(const char *path, DWORD access, DWORD share, void*, DWORD disp, DWORD attrs, void*){
  (void)share;(void)attrs;
  int flags = (access & GENERIC_WRITE) ? O_WRONLY : O_RDONLY;
  if(access & (GENERIC_READ|GENERIC_WRITE)) flags |= O_CREAT;
  if(disp==CREATE_ALWAYS) flags|=O_CREAT|O_TRUNC;
  else if(disp==OPEN_ALWAYS) flags|=O_CREAT;
  int fd=::open(path, flags, 0666); if(fd<0) return INVALID_HANDLE_VALUE;
  auto *h=bdpMakeHandle(BdpHandle::kFile); h->fd=fd; return h;
}
inline HANDLE CreateFileW(const WCHAR *path, DWORD access, DWORD share, void*, DWORD disp, DWORD attrs, void*){
  std::string p=bdp_detail::utf16ToUtf8(path); return CreateFileA(p.c_str(),access,share,nullptr,disp,attrs,nullptr);
}
inline HANDLE CreateFileW(const wchar_t *path, DWORD access, DWORD share, void*, DWORD disp, DWORD attrs, void*){
  std::string p; for(const wchar_t *q=path;*q;q++) p.push_back((char)(unsigned char)*q);
  return CreateFileA(p.c_str(),access,share,nullptr,disp,attrs,nullptr);
}
inline BOOL WriteFile(HANDLE h, const void *buf, DWORD len, DWORD *written, void*){
  auto *p=(BdpHandle*)h; if(!p||p->kind!=BdpHandle::kFile) return FALSE;
  ssize_t n=::write(p->fd, buf, len); if(written) *written = n>0?(DWORD)n:0; return n>=0;
}
inline BOOL ReadFile(HANDLE h, void *buf, DWORD len, DWORD *read, void*){
  auto *p=(BdpHandle*)h; if(!p||p->kind!=BdpHandle::kFile) return FALSE;
  ssize_t n=::read(p->fd, buf, len); if(read) *read = n>0?(DWORD)n:0; return n>=0;
}
inline DWORD SetFilePointer(HANDLE h, LONG off, LONG *hi, DWORD method){
  auto *p=(BdpHandle*)h; if(!p||p->kind!=BdpHandle::kFile) return (DWORD)-1;
  int whence = method==FILE_BEGIN?SEEK_SET:(method==FILE_CURRENT?SEEK_CUR:SEEK_END);
  off_t r=::lseek(p->fd, off, whence); return (DWORD)r;
}
inline BOOL DeleteFileA(const char *p){ return ::remove(p)==0; }
inline BOOL DeleteFileW(const WCHAR *p){ return DeleteFileA(bdp_detail::utf16ToUtf8(p).c_str()); }
inline BOOL MoveFileA(const char *a, const char *b){ return ::rename(a,b)==0; }
inline BOOL GetLocalTime(SYSTEMTIME *st){
  std::time_t t=std::time(nullptr); std::tm tmv; localtime_r(&t,&tmv);
  st->wYear=(WORD)(tmv.tm_year+1900); st->wMonth=(WORD)(tmv.tm_mon+1); st->wDayOfWeek=(WORD)tmv.tm_wday; st->wDay=(WORD)tmv.tm_mday;
  st->wHour=(WORD)tmv.tm_hour; st->wMinute=(WORD)tmv.tm_min; st->wSecond=(WORD)tmv.tm_sec; st->wMilliseconds=0; return TRUE;
}
inline BOOL SystemTimeToFileTime(const SYSTEMTIME *st, FILETIME *ft){
  std::tm tmv{}; tmv.tm_year=st->wYear-1900; tmv.tm_mon=st->wMonth-1; tmv.tm_mday=st->wDay; tmv.tm_hour=st->wHour; tmv.tm_min=st->wMinute; tmv.tm_sec=st->wSecond; tmv.tm_isdst=-1;
  std::time_t tt=std::mktime(&tmv);   // seconds since 1601-01-01 = seconds since epoch + 11644473600
  ULONGLONG sec = (ULONGLONG)((__int128)tt + 11644473600LL);
  ULONGLONG ticks = sec*10000000ULL + (ULONGLONG)st->wMilliseconds*10000ULL;
  ft->dwLowDateTime=(DWORD)ticks; ft->dwHighDateTime=(DWORD)(ticks>>32); return TRUE;
}
inline LONG CompareFileTime(const FILETIME *a, const FILETIME *b){
  ULONGLONG av=((ULONGLONG)a->dwHighDateTime<<32)|a->dwLowDateTime; ULONGLONG bv=((ULONGLONG)b->dwHighDateTime<<32)|b->dwLowDateTime;
  return av<bv?-1:(av>bv?1:0);
}
inline char *lstrcpyA(char *d, const char *s){ return std::strcpy(d, s); }
inline size_t lstrlenA(const char *s){ return std::strlen(s); }
inline char *lstrcatA(char *d, const char *s){ return std::strcat(d, s); }
inline int wsprintfA(char *dst, const char *fmt, ...){
  va_list ap; va_start(ap,fmt); int n=std::vsnprintf(dst, INT_MAX, fmt, ap); va_end(ap); return n;
}
inline int _snprintf(char *dst, size_t n, const char *fmt, ...){ va_list ap; va_start(ap,fmt); int r=std::vsnprintf(dst, n, fmt, ap); va_end(ap); return r; }
inline int _stricmp(const char *a, const char *b){ return strcasecmp(a,b); }
inline int MultiByteToWideChar(UINT cp, DWORD flags, const char *src, int srcLen, WCHAR *dst, int dstLen){
  (void)cp;(void)flags;
  std::string s = srcLen<0 ? std::string(src) : std::string(src, (size_t)srcLen);
  std::u16string conv=bdp_detail::utf8ToUtf16(s);
  if(dstLen<0) dstLen=(int)conv.size()+1;
  int c=(int)std::min<size_t>(conv.size(), dstLen>0?(size_t)dstLen-1:0);
  if(dst) { std::memcpy(dst,conv.data(),c*sizeof(WCHAR)); if(dstLen>0) dst[c]=0; }
  return c;
}
inline int WideCharToMultiByte(UINT cp, DWORD flags, const WCHAR *src, int srcLen, char *dst, int dstLen, const char*, BOOL*, void*){
  (void)cp;(void)flags;(void)dstLen;
  std::string conv=bdp_detail::utf16ToUtf8(src);
  if(dst){ size_t c=std::min(conv.size(), dstLen>0?(size_t)dstLen-1:0); std::memcpy(dst,conv.data(),c); if(dstLen>0) dst[c]=0; }
  return (int)conv.size();
}
inline BOOL VerifyVersionInfoA(void*, DWORD, ULONGLONG){ return TRUE; }
inline ULONGLONG VerSetConditionMask(ULONGLONG mask, DWORD type, DWORD cond){ (void)mask;(void)type; return (ULONGLONG)cond<<((type&7)*8); }
inline void ExitProcess(UINT code){ std::exit((int)code); }
#endif
