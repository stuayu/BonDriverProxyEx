#pragma once
#ifdef HAVE_UI
#pragma push_macro("new")
#undef new
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <winver.h>
#include <string>
#include <vector>
#include <map>
#include <algorithm>
#include <cwctype>
#include <stdint.h>
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "version.lib")

namespace AutoUpdate {
enum State { IDLE, CHECKING, LATEST, AVAILABLE, APPLYING, FAILED };
struct Status { State state; wchar_t current[32]; wchar_t latest[32]; };
typedef bool (*FreezeFn)(bool force);
typedef void (*UnfreezeFn)();

namespace Detail {
static SRWLOCK lock = SRWLOCK_INIT;
static Status status = {};
static HANDLE worker = NULL, stopEvent = NULL, wakeEvent = NULL;
static HWND target = NULL;
static UINT message = 0;
static int updateMode = -1, intervalHours = 24;
static bool checkRequested = false, applyRequested = false;
static FreezeFn freeze = NULL;
static UnfreezeFn unfreeze = NULL;
static std::wstring assetUrl, assetDigest;
static bool deferred = false;	// 接続中のため適用を待っている
static const wchar_t *const pidVar = L"BONDRIVERPROXYEX_UPDATE_PARENT_PID";
static const wchar_t *const oldExeVar = L"BONDRIVERPROXYEX_UPDATE_OLD_EXE";
static const wchar_t *const oldDllVar = L"BONDRIVERPROXYEX_UPDATE_OLD_DLL";
static std::wstring ownVersion, previousExe, previousDll;	// ownVersion は起動時の版
static bool startedByUpdate = false;
static std::wstring ReadyName(DWORD pid) { return L"Local\\BonDriverProxyEx.Ready." + std::to_wstring((unsigned long long)pid); }

static bool Stopped() { return stopEvent && WaitForSingleObject(stopEvent, 0) == WAIT_OBJECT_0; }
static void SetState(State s) {
    AcquireSRWLockExclusive(&lock); status.state = s; HWND h = target; UINT m = message; ReleaseSRWLockExclusive(&lock);
    if (h && m) PostMessageW(h, m, 0, 0);
}
static bool ModulePath(std::wstring &out) {
    std::vector<wchar_t> b(32768); DWORD n = GetModuleFileNameW(NULL, b.data(), (DWORD)b.size());
    if (!n || n >= b.size()) return false; out.assign(b.data(), n); return true;
}
// exe の隣のログに1行足す (UTF-8)
static void Log(const std::wstring &text) {
    std::wstring path; if (!ModulePath(path)) return; path += L".update.log";
    SYSTEMTIME t; GetLocalTime(&t); wchar_t head[64];
    swprintf_s(head, L"%04u-%02u-%02u %02u:%02u:%02u ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    std::wstring line = head + text + L"\r\n";
    int n = WideCharToMultiByte(CP_UTF8, 0, line.c_str(), (int)line.size(), NULL, 0, NULL, NULL); if (!n) return;
    std::vector<char> u(n); WideCharToMultiByte(CP_UTF8, 0, line.c_str(), (int)line.size(), u.data(), n, NULL, NULL);
    HANDLE f = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return; DWORD w = 0; WriteFile(f, u.data(), (DWORD)n, &w, NULL); CloseHandle(f);
}
static std::wstring Directory(const std::wstring &p) { size_t i = p.find_last_of(L"\\/"); return i == std::wstring::npos ? L"" : p.substr(0, i); }
static bool Version(const std::wstring &s, unsigned v[4]) {
    size_t p = 0; for (int i = 0; i < 4; ++i) {
        if (p == s.size() || s[p] < L'0' || s[p] > L'9') return false;
        unsigned n = 0; while (p < s.size() && s[p] >= L'0' && s[p] <= L'9') {
            unsigned d = s[p++] - L'0'; if (n > 6553 || (n == 6553 && d > 5)) return false; n = n * 10 + d;
        } v[i] = n; if (i != 3 && (p == s.size() || s[p++] != L'.')) return false;
    } return p == s.size();
}
static bool CurrentVersion(std::wstring &s) {
    std::wstring path; if (!ModulePath(path)) return false;
    DWORD ignored = 0, size = GetFileVersionInfoSizeW(path.c_str(), &ignored); if (!size) return false;
    std::vector<BYTE> data(size); VS_FIXEDFILEINFO *info = NULL; UINT len = 0;
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data()) || !VerQueryValueW(data.data(), L"\\", (void **)&info, &len) || len < sizeof(*info) || info->dwSignature != 0xFEEF04BD) return false;
    wchar_t b[32]; if (swprintf_s(b, L"%u.%u.%u.%u", HIWORD(info->dwProductVersionMS), LOWORD(info->dwProductVersionMS), HIWORD(info->dwProductVersionLS), LOWORD(info->dwProductVersionLS)) < 0) return false;
    s = b; return true;
}
// 起動できなかった版は .update.skip に控えて、次の更新対象から外す
static void Skip(const std::wstring &version) {
    std::wstring path; if (!ModulePath(path)) return; path += L".update.skip";
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL); if (f == INVALID_HANDLE_VALUE) return;
    DWORD w = 0; WriteFile(f, version.c_str(), (DWORD)(version.size() * sizeof(wchar_t)), &w, NULL); CloseHandle(f);
}
static bool Skipped(const std::wstring &version) {
    std::wstring path; if (!ModulePath(path)) return false; path += L".update.skip";
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL); if (f == INVALID_HANDLE_VALUE) return false;
    wchar_t b[32] = {}; DWORD got = 0; BOOL ok = ReadFile(f, b, sizeof(b) - sizeof(wchar_t), &got, NULL); CloseHandle(f);
    return ok && version == b;
}
// 必要な JSON 型をすべて検証し、重複キーは拒否する。
struct Json { enum Kind { Null, Bool, Number, String, Array, Object } kind; bool b; std::wstring s; std::vector<Json> a; std::map<std::wstring, Json> o; Json(): kind(Null), b(false) {} };
struct Parser {
    const std::wstring &s; size_t p; unsigned nodes;
    Parser(const std::wstring &x): s(x), p(0), nodes(0) {}
    void ws() { while (p < s.size() && (s[p] == L' ' || s[p] == L'\r' || s[p] == L'\n' || s[p] == L'\t')) ++p; }
    bool str(std::wstring &v) {
        if (p >= s.size() || s[p++] != L'"') return false;
        while (p < s.size()) { wchar_t c = s[p++]; if (c == L'"') return true; if (c < 32) return false;
            if (c == L'\\') { if (p == s.size()) return false; c = s[p++];
                if (c == L'u') { if (p + 4 > s.size()) return false; unsigned n = 0; for (int i = 0; i < 4; ++i) { wchar_t h = s[p++]; unsigned d = h >= L'0' && h <= L'9' ? h-L'0' : h >= L'a' && h <= L'f' ? h-L'a'+10 : h >= L'A' && h <= L'F' ? h-L'A'+10 : 99; if (d > 15) return false; n = n*16+d; } c = (wchar_t)n; }
                else if (c == L'b') c = L'\b'; else if (c == L'f') c = L'\f'; else if (c == L'n') c = L'\n'; else if (c == L'r') c = L'\r'; else if (c == L't') c = L'\t'; else if (c != L'"' && c != L'\\' && c != L'/') return false;
            } v += c;
        } return false;
    }
    bool value(Json &v, int depth) {
        ws(); if (++nodes > 100000 || depth > 64 || p >= s.size()) return false;
        wchar_t c = s[p]; if (c == L'"') { v.kind=Json::String; return str(v.s); }
        if (c == L'{' || c == L'[') { ++p; v.kind = c == L'{' ? Json::Object : Json::Array; ws(); wchar_t end = c == L'{' ? L'}' : L']'; if (p < s.size() && s[p] == end) { ++p; return true; }
            for (;;) { std::wstring key; if (c == L'{') { ws(); if (!str(key)) return false; ws(); if (p == s.size() || s[p++] != L':') return false; }
                Json child; if (!value(child, depth+1)) return false; if (c == L'{') { if (!v.o.emplace(key, child).second) return false; } else v.a.push_back(child);
                ws(); if (p == s.size()) return false; wchar_t sep = s[p++]; if (sep == end) return true; if (sep != L',') return false;
            }
        }
        if (s.compare(p,4,L"true")==0) { p+=4; v.kind=Json::Bool; v.b=true; return true; }
        if (s.compare(p,5,L"false")==0) { p+=5; v.kind=Json::Bool; return true; }
        if (s.compare(p,4,L"null")==0) { p+=4; return true; }
        size_t start=p; if (s[p]==L'-') ++p; if (p==s.size()) return false;
        if (s[p]==L'0') ++p; else { if (s[p]<L'1'||s[p]>L'9') return false; while (p<s.size() && s[p]>=L'0' && s[p]<=L'9') ++p; }
        if (p<s.size() && s[p]==L'.') { ++p; size_t q=p; while(p<s.size()&&s[p]>=L'0'&&s[p]<=L'9') ++p; if(q==p)return false; }
        if (p<s.size() && (s[p]==L'e'||s[p]==L'E')) { ++p; if(p<s.size()&&(s[p]==L'+'||s[p]==L'-'))++p; size_t q=p; while(p<s.size()&&s[p]>=L'0'&&s[p]<=L'9')++p; if(q==p)return false; }
        v.kind=Json::Number; return p>start;
    }
};
static const Json *Field(const Json &v, const wchar_t *name, Json::Kind kind) { if (v.kind != Json::Object) return NULL; auto i = v.o.find(name); return i != v.o.end() && i->second.kind == kind ? &i->second : NULL; }
static bool Utf8(const std::vector<BYTE> &bytes, std::wstring &out) {
    if (bytes.empty() || bytes.size() > INT_MAX) return false; int n=MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char*)bytes.data(), (int)bytes.size(), NULL, 0); if (!n) return false;
    out.resize(n); return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char*)bytes.data(), (int)bytes.size(), &out[0], n)==n;
}
static bool Http(const std::wstring &url, std::vector<BYTE> &out, size_t limit) {
    URL_COMPONENTSW c = {}; c.dwStructSize=sizeof(c); c.dwHostNameLength=(DWORD)-1; c.dwUrlPathLength=(DWORD)-1; c.dwExtraInfoLength=(DWORD)-1;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &c) || c.nScheme != INTERNET_SCHEME_HTTPS || c.nPort != INTERNET_DEFAULT_HTTPS_PORT || !c.dwHostNameLength) return false;
    std::wstring host(c.lpszHostName,c.dwHostNameLength), path(c.lpszUrlPath,c.dwUrlPathLength); if (c.dwExtraInfoLength) path.append(c.lpszExtraInfo,c.dwExtraInfoLength);
    HINTERNET session=WinHttpOpen(L"BonDriverProxyEx updater", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0); if (!session) return false;
    WinHttpSetTimeouts(session,10000,10000,10000,10000);
    HINTERNET conn=WinHttpConnect(session,host.c_str(),c.nPort,0), req=NULL; bool ok=false;
    if (conn) req=WinHttpOpenRequest(conn,L"GET",path.c_str(),NULL,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE);
    if (req) {
        DWORD policy=WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP; WinHttpSetOption(req,WINHTTP_OPTION_REDIRECT_POLICY,&policy,sizeof(policy));
        if (WinHttpSendRequest(req,L"Accept: application/vnd.github+json\r\n",(DWORD)-1L,WINHTTP_NO_REQUEST_DATA,0,0,0) && WinHttpReceiveResponse(req,NULL)) {
            DWORD code=0, n=sizeof(code); if (WinHttpQueryHeaders(req,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,WINHTTP_HEADER_NAME_BY_INDEX,&code,&n,WINHTTP_NO_HEADER_INDEX) && code==200) {
                ok=true; for (;;) { if (Stopped()) { ok=false; break; } BYTE b[32768]; DWORD got=0; if (!WinHttpReadData(req,b,sizeof(b),&got)) { ok=false; break; } if (!got) break; if (out.size()+got>limit) { ok=false; break; } out.insert(out.end(),b,b+got); }
            }
        }
    }
    if(req)WinHttpCloseHandle(req); if(conn)WinHttpCloseHandle(conn); WinHttpCloseHandle(session); return ok;
}
static bool Sha256(const BYTE *data, size_t size, std::wstring &out) {
    BCRYPT_ALG_HANDLE alg=NULL; BCRYPT_HASH_HANDLE hash=NULL; DWORD objSize=0, result=0; BYTE digest[32]; bool ok=false;
    if (BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,NULL,0)>=0 && BCryptGetProperty(alg,BCRYPT_OBJECT_LENGTH,(PUCHAR)&objSize,sizeof(objSize),&result,0)>=0) {
        std::vector<BYTE> obj(objSize); if (BCryptCreateHash(alg,&hash,obj.data(),objSize,NULL,0,0)>=0) {
            bool good=true; while(size) { ULONG n=(ULONG)(size>0x40000000 ? 0x40000000 : size); if(BCryptHashData(hash,(PUCHAR)data,n,0)<0){good=false;break;} data+=n; size-=n; }
            if(good && BCryptFinishHash(hash,digest,sizeof(digest),0)>=0) { static const wchar_t hex[]=L"0123456789abcdef"; out.clear(); for(BYTE x:digest){out+=hex[x>>4];out+=hex[x&15];} ok=true; }
        } if(hash) BCryptDestroyHash(hash);
    } if(alg) BCryptCloseAlgorithmProvider(alg,0); return ok;
}
static bool Check() {
    AcquireSRWLockExclusive(&lock); assetUrl.clear(); assetDigest.clear(); ReleaseSRWLockExclusive(&lock);
    SetState(CHECKING); std::wstring current; std::vector<BYTE> bytes; std::wstring text; Json root;
    current=ownVersion; if (current.empty() || !Http(L"https://api.github.com/repos/stuayu/BonDriverProxyEx/releases/latest",bytes,4*1024*1024) || !Utf8(bytes,text)) return false;
    Parser parser(text); if(!parser.value(root,0)) return false; parser.ws(); if(parser.p!=text.size()) return false;
    const Json *draft=Field(root,L"draft",Json::Bool), *pre=Field(root,L"prerelease",Json::Bool), *tag=Field(root,L"tag_name",Json::String), *assets=Field(root,L"assets",Json::Array);
    unsigned a[4], b[4]; if(!draft||!pre||draft->b||pre->b||!tag||!assets||!Version(current,a)||!Version(tag->s,b)||tag->s.size()>=32) return false;
    AcquireSRWLockExclusive(&lock); wcsncpy_s(status.current,current.c_str(),_TRUNCATE); wcsncpy_s(status.latest,tag->s.c_str(),_TRUNCATE); assetUrl.clear(); assetDigest.clear(); ReleaseSRWLockExclusive(&lock);
    int cmp=0; for(int i=0;i<4;++i) if(a[i]!=b[i]) {cmp=a[i]<b[i] ? -1:1;break;}
    if(cmp>=0) { SetState(LATEST); return true; }
    if(Skipped(tag->s)) { Log(tag->s + L" は起動に失敗したので適用しません"); SetState(LATEST); return true; }
#ifdef _WIN64
    std::wstring name=L"BonDriverProxyEx_x64_";
#else
    std::wstring name=L"BonDriverProxyEx_Win32_";
#endif
#ifdef USE_B25_DECODER_DLL
    name+=L"Release_DLL.zip";
#else
    name+=L"Release.zip";
#endif
    unsigned found=0; std::wstring url,digest;
    for(const Json &item: assets->a) { const Json *n=Field(item,L"name",Json::String); if(!n||n->s!=name) continue; ++found; const Json *u=Field(item,L"browser_download_url",Json::String), *d=Field(item,L"digest",Json::String); if(!u||!d) return false; url=u->s; digest=d->s; }
    const std::wstring prefix=L"https://github.com/stuayu/BonDriverProxyEx/releases/download/";
    if(found!=1 || url.compare(0,prefix.size(),prefix)!=0 || url.find_first_of(L"?#\\\r\n",prefix.size())!=std::wstring::npos || url.size()<=prefix.size() || digest.size()!=71 || digest.compare(0,7,L"sha256:")!=0) return false;
    for(size_t i=7;i<digest.size();++i) { wchar_t c=digest[i]; if(!((c>=L'0'&&c<=L'9')||(c>=L'a'&&c<=L'f'))) return false; }
    AcquireSRWLockExclusive(&lock); assetUrl=url; assetDigest=digest.substr(7); ReleaseSRWLockExclusive(&lock); SetState(AVAILABLE); return true;
}
static bool WriteBytes(const std::wstring &path, const std::vector<BYTE> &data) {
    HANDLE f=CreateFileW(path.c_str(),GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL); if(f==INVALID_HANDLE_VALUE)return false;
    bool ok=true; size_t pos=0; while(pos<data.size()) { DWORD written=0, n=(DWORD)((data.size()-pos)>1048576 ? 1048576 : data.size()-pos); if(!WriteFile(f,data.data()+pos,n,&written,NULL)||written!=n){ok=false;break;} pos+=n; }
    if(!CloseHandle(f))ok=false; return ok;
}
static bool ReadFileBytes(const std::wstring &path, std::vector<BYTE> &data) {
    HANDLE f=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL); if(f==INVALID_HANDLE_VALUE)return false;
    LARGE_INTEGER size; bool ok=GetFileSizeEx(f,&size) && size.QuadPart>=0 && size.QuadPart<=256LL*1024*1024;
    if(ok) { data.resize((size_t)size.QuadPart); size_t p=0; while(p<data.size()){DWORD got=0,n=(DWORD)((data.size()-p)>1048576?1048576:data.size()-p); if(!ReadFile(f,data.data()+p,n,&got,NULL)||!got){ok=false;break;}p+=got;} }
    CloseHandle(f); return ok;
}
static bool SameFile(const std::wstring &a,const std::wstring &b) {
    std::vector<BYTE> x,y; std::wstring hx,hy; return ReadFileBytes(a,x)&&ReadFileBytes(b,y)&&Sha256(x.data(),x.size(),hx)&&Sha256(y.data(),y.size(),hy)&&hx==hy;
}
static void RemoveTree(const std::wstring &dir) {
    WIN32_FIND_DATAW fd; HANDLE f=FindFirstFileW((dir+L"\\*").c_str(),&fd);
    if(f!=INVALID_HANDLE_VALUE) { do { if(!wcscmp(fd.cFileName,L".")||!wcscmp(fd.cFileName,L".."))continue; std::wstring p=dir+L"\\"+fd.cFileName;
        if((fd.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) && !(fd.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)) RemoveTree(p);
        else if(fd.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) RemoveDirectoryW(p.c_str()); else { SetFileAttributesW(p.c_str(),FILE_ATTRIBUTE_NORMAL); DeleteFileW(p.c_str()); }
    } while(FindNextFileW(f,&fd)); FindClose(f); } RemoveDirectoryW(dir.c_str());
}
static bool FindPayload(const std::wstring &dir, std::wstring &exe, std::wstring &dll, unsigned depth) {
    if(depth>32 || Stopped())return false; WIN32_FIND_DATAW fd; HANDLE f=FindFirstFileW((dir+L"\\*").c_str(),&fd); if(f==INVALID_HANDLE_VALUE)return false; bool ok=true;
    do { if(!wcscmp(fd.cFileName,L".")||!wcscmp(fd.cFileName,L".."))continue; std::wstring p=dir+L"\\"+fd.cFileName;
        if(fd.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT){ok=false;break;}
        if(fd.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) { if(!FindPayload(p,exe,dll,depth+1)){ok=false;break;} }
        else if(!_wcsicmp(fd.cFileName,L"BonDriverProxyEx.exe")) { if(!exe.empty()){ok=false;break;} exe=p; }
        else if(!_wcsicmp(fd.cFileName,L"B61Decoder.dll")) { if(!dll.empty()){ok=false;break;} dll=p; }
    } while(FindNextFileW(f,&fd)); DWORD e=GetLastError(); FindClose(f); return ok && e==ERROR_NO_MORE_FILES;
}
static std::wstring Quote(const std::wstring &s) {
    std::wstring r=L"\""; size_t slashes=0; for(wchar_t c:s) { if(c==L'\\'){++slashes;continue;} if(c==L'"'){r.append(slashes*2+1,L'\\');r+=c;}else{r.append(slashes,L'\\');r+=c;} slashes=0; } r.append(slashes*2,L'\\'); return r+L"\"";
}
static bool RunTar(const std::wstring &archive,const std::wstring &dest) {
    wchar_t system[MAX_PATH+1]; UINT n=GetSystemDirectoryW(system,MAX_PATH); if(!n||n>=MAX_PATH)return false;
    std::wstring tar=std::wstring(system)+L"\\tar.exe";
    std::wstring command=Quote(tar)+L" -xf "+Quote(archive)+L" -C "+Quote(dest)+L" --no-same-owner --no-same-permissions";
    STARTUPINFOW si={}; si.cb=sizeof(si); si.dwFlags=STARTF_USESHOWWINDOW; si.wShowWindow=SW_HIDE; PROCESS_INFORMATION pi={};
#ifndef _WIN64
    PVOID previous=NULL; BOOL redirected=Wow64DisableWow64FsRedirection(&previous);
#endif
    BOOL launched=CreateProcessW(tar.c_str(),&command[0],NULL,NULL,FALSE,CREATE_NO_WINDOW,NULL,NULL,&si,&pi);
#ifndef _WIN64
    if(redirected)Wow64RevertWow64FsRedirection(previous);
#endif
    if(!launched)return false;
    HANDLE waits[2]={pi.hProcess,stopEvent}; DWORD w=WaitForMultipleObjects(2,waits,FALSE,120000); if(w!=WAIT_OBJECT_0) { TerminateProcess(pi.hProcess,1); WaitForSingleObject(pi.hProcess,INFINITE); }
    DWORD code=1; bool ok=w==WAIT_OBJECT_0 && GetExitCodeProcess(pi.hProcess,&code) && code==0; CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return ok;
}
static bool TempDirectory(std::wstring &out) {
    wchar_t base[MAX_PATH+1], name[MAX_PATH+1]; DWORD n=GetTempPathW(MAX_PATH,base); if(!n||n>=MAX_PATH || !GetTempFileNameW(base,L"bup",0,name))return false;
    if(!DeleteFileW(name)||!CreateDirectoryW(name,NULL))return false; out=name; return true;
}
static bool ParentEnvironment(std::vector<wchar_t> &env, const std::wstring &oldExe, const std::wstring &oldDll) {
    LPWCH block=GetEnvironmentStringsW(); if(!block)return false; size_t varlen=wcslen(pidVar); std::vector<std::wstring> entries;
    for(const wchar_t *p=block;*p;p+=wcslen(p)+1) { size_t n=wcslen(p); if(n>varlen && p[varlen]==L'=' && !_wcsnicmp(p,pidVar,varlen))continue; entries.push_back(p); }
    FreeEnvironmentStringsW(block); wchar_t item[128]; if(swprintf_s(item,L"%s=%lu",pidVar,GetCurrentProcessId())<0)return false; entries.push_back(item);
    entries.push_back(std::wstring(oldExeVar)+L"="+oldExe); if(!oldDll.empty())entries.push_back(std::wstring(oldDllVar)+L"="+oldDll);
    std::sort(entries.begin(),entries.end(),[](const std::wstring &a,const std::wstring &b){return _wcsicmp(a.c_str(),b.c_str())<0;});
    for(const std::wstring &entry:entries)env.insert(env.end(),entry.c_str(),entry.c_str()+entry.size()+1); env.push_back(0); return true;
}
static bool Restart(const std::wstring &exe, const std::wstring &oldExe, const std::wstring &oldDll) {
    std::wstring cmd=GetCommandLineW(); if(cmd.empty())return false;
    DWORD n=GetCurrentDirectoryW(0,NULL); if(!n)return false; std::vector<wchar_t> cwd(n); if(!GetCurrentDirectoryW(n,cwd.data()))return false;
    std::vector<wchar_t> env; if(!ParentEnvironment(env,oldExe,oldDll))return false;
    HANDLE ready=CreateEventW(NULL,TRUE,FALSE,ReadyName(GetCurrentProcessId()).c_str()); if(!ready)return false;
    STARTUPINFOW si={}; si.cb=sizeof(si); PROCESS_INFORMATION pi={};
    if(!CreateProcessW(exe.c_str(),&cmd[0],NULL,NULL,FALSE,CREATE_UNICODE_ENVIRONMENT,env.data(),cwd.data(),&si,&pi)){CloseHandle(ready);return false;}
    // 新しい版が設定を読み終えた合図を待つ。来なければ止めて元に戻す
    HANDLE waits[2] = { ready, pi.hProcess };
    bool ok = WaitForMultipleObjects(2, waits, FALSE, 30000) == WAIT_OBJECT_0;
    if (!ok) { TerminateProcess(pi.hProcess, 1); WaitForSingleObject(pi.hProcess, 10000); }
    CloseHandle(ready); CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return ok;
}
static bool Apply(bool force) {
#ifdef _DEBUG
    (void)force; return false;
#else
    std::wstring url,digest; AcquireSRWLockShared(&lock); url=assetUrl; digest=assetDigest; ReleaseSRWLockShared(&lock); if(url.empty())return false;
    // 接続中はダウンロードせずに待つ
    if (!force) { if (!freeze || !unfreeze || !freeze(false)) { deferred = true; return false; } unfreeze(); }
    SetState(APPLYING); std::vector<BYTE> bytes; std::wstring hash;
    if(!Http(url,bytes,256*1024*1024)||!Sha256(bytes.data(),bytes.size(),hash)||hash!=digest||Stopped())return false;
    std::wstring temp; if(!TempDirectory(temp))return false; std::wstring archive=temp+L"\\package.zip", unpack=temp+L"\\contents", srcExe,srcDll,exe,dir; bool success=false;
    if(WriteBytes(archive,bytes) && CreateDirectoryW(unpack.c_str(),NULL) && RunTar(archive,unpack) && FindPayload(unpack,srcExe,srcDll,0) && !srcExe.empty() && ModulePath(exe)) {
        dir=Directory(exe); HANDLE dh=CreateFileW(dir.c_str(),0,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,NULL);
        std::vector<wchar_t> canonical(32768); DWORD cn=dh==INVALID_HANDLE_VALUE?0:GetFinalPathNameByHandleW(dh,canonical.data(),(DWORD)canonical.size(),FILE_NAME_NORMALIZED|VOLUME_NAME_DOS); if(dh!=INVALID_HANDLE_VALUE)CloseHandle(dh);
        if(cn && cn<canonical.size()) {
            std::wstring key(canonical.data(),cn); std::transform(key.begin(),key.end(),key.begin(),[](wchar_t c){return (wchar_t)towupper(c);}); std::wstring keyHash;
            if(Sha256((const BYTE*)key.data(),key.size()*sizeof(wchar_t),keyHash)) {
                HANDLE mutex=CreateMutexW(NULL,FALSE,(L"Global\\BonDriverProxyEx.Update."+keyHash).c_str());
                if(mutex) { HANDLE waits[2]={mutex,stopEvent}; DWORD w=WaitForMultipleObjects(2,waits,FALSE,INFINITE);
                    if(w==WAIT_OBJECT_0 || w==WAIT_ABANDONED_0) {
                        // 既存のバックアップは手動復旧用に残し、上書きしない。
                        std::wstring old=exe+L".old", dll=dir+L"\\B61Decoder.dll", dllOld=dll+L".old", newExe=exe+L".update-new", newDll=dll+L".update-new";
                        // 前回の控えは消す。他のプロセスが使用中で消せないときは別名にする
                        DeleteFileW(old.c_str()); DeleteFileW(dllOld.c_str());
                        if(GetFileAttributesW(old.c_str())!=INVALID_FILE_ATTRIBUTES) old+=std::to_wstring((unsigned long long)GetTickCount64());
                        if(GetFileAttributesW(dllOld.c_str())!=INVALID_FILE_ATTRIBUTES) dllOld+=std::to_wstring((unsigned long long)GetTickCount64());
                        bool dllExists=GetFileAttributesW(dll.c_str())!=INVALID_FILE_ATTRIBUTES; bool changeDll=!srcDll.empty() && (!dllExists || !SameFile(srcDll,dll));
                        bool prepared=GetFileAttributesW(old.c_str())==INVALID_FILE_ATTRIBUTES && (!changeDll || !dllExists || GetFileAttributesW(dllOld.c_str())==INVALID_FILE_ATTRIBUTES);
                        bool ownExe=false,ownDll=false,movedExe=false,movedDll=false,placedExe=false,placedDll=false,frozen=false;
                        if(prepared && !Stopped()) { ownExe=CopyFileW(srcExe.c_str(),newExe.c_str(),TRUE)!=FALSE; prepared=ownExe; }
                        if(prepared && changeDll) { ownDll=CopyFileW(srcDll.c_str(),newDll.c_str(),TRUE)!=FALSE; prepared=ownDll; }
                        if(prepared && !Stopped() && freeze && unfreeze) { frozen=freeze(force); prepared=frozen; if(!frozen) deferred=true; } else prepared=false;
                        if(prepared && !Stopped()) { movedExe=MoveFileW(exe.c_str(),old.c_str())!=FALSE; prepared=movedExe; }
                        if(prepared && changeDll && dllExists) { movedDll=MoveFileW(dll.c_str(),dllOld.c_str())!=FALSE; prepared=movedDll; }
                        if(prepared) { placedExe=MoveFileW(newExe.c_str(),exe.c_str())!=FALSE; if(placedExe)ownExe=false; prepared=placedExe; }
                        if(prepared && changeDll) { placedDll=MoveFileW(newDll.c_str(),dll.c_str())!=FALSE; if(placedDll)ownDll=false; prepared=placedDll; }
                        if(prepared && !Stopped()) { success=Restart(exe,old,movedDll?dllOld:std::wstring()); if(!success) { std::wstring v; AcquireSRWLockShared(&lock); v=status.latest; ReleaseSRWLockShared(&lock); Skip(v); } }
                        if(!success) {
                            if(placedDll)DeleteFileW(dll.c_str()); if(movedDll)MoveFileW(dllOld.c_str(),dll.c_str());
                            if(placedExe)DeleteFileW(exe.c_str()); if(movedExe)MoveFileW(old.c_str(),exe.c_str());
                            if(frozen)unfreeze();
                        }
                        if(ownExe)DeleteFileW(newExe.c_str()); if(ownDll)DeleteFileW(newDll.c_str());
                        ReleaseMutex(mutex);
                    } CloseHandle(mutex);
                }
            }
        }
    }
    RemoveTree(temp); if(!deferred) Log(success ? L"更新しました。再起動します" : L"更新の適用に失敗しました"); if(success) { AcquireSRWLockShared(&lock); HWND h=target; UINT m=message; ReleaseSRWLockShared(&lock); if(h&&m)PostMessageW(h,m,1,0); } return success;
#endif
}
static DWORD WINAPI Thread(void *) {
    ULONGLONG next=GetTickCount64()+30000, retry=0;
    while(!Stopped()) {
        ULONGLONG now=GetTickCount64(), due=retry && retry<next ? retry : next; DWORD wait=due<=now?0:(DWORD)((due-now)>60000?60000:due-now); HANDLE waits[2]={stopEvent,wakeEvent}; DWORD w=WaitForMultipleObjects(2,waits,FALSE,wait); if(w==WAIT_OBJECT_0)break;
        bool check=false,apply=false; int mode,hours; AcquireSRWLockExclusive(&lock); check=checkRequested; apply=applyRequested; checkRequested=applyRequested=false; mode=updateMode; hours=intervalHours; ReleaseSRWLockExclusive(&lock);
        now=GetTickCount64(); if(now>=next) { if(mode!=-1)check=true; next=now+(ULONGLONG)hours*3600000ULL; }
        bool automatic=false;
        if(check) { retry=0; if(!Check()) { if(!Stopped()){ Log(L"更新の確認に失敗しました"); SetState(FAILED); } } else if(mode==1) { AcquireSRWLockShared(&lock); automatic=status.state==AVAILABLE; ReleaseSRWLockShared(&lock); } }
        else if(retry && now>=retry) automatic=true;
        if(automatic&&!apply&&!Stopped()) { retry=0; deferred=false; if(Apply(false)) break; if(!Stopped()) { if(deferred) { SetState(AVAILABLE); retry=GetTickCount64()+60000; } else SetState(FAILED); } }
        if(apply&&!Stopped()) { retry=0; deferred=false; if(Apply(true)) break; if(!Stopped())SetState(FAILED); }
    } return 0;
}
} // namespace Detail

void WaitForPreviousProcess() {
    wchar_t path[32768];
    DWORD len=GetEnvironmentVariableW(Detail::oldExeVar,path,32768); if(len && len<32768) Detail::previousExe=path;
    len=GetEnvironmentVariableW(Detail::oldDllVar,path,32768); if(len && len<32768) Detail::previousDll=path;
    SetEnvironmentVariableW(Detail::oldExeVar,NULL); SetEnvironmentVariableW(Detail::oldDllVar,NULL);
    wchar_t value[32]; DWORD n=GetEnvironmentVariableW(Detail::pidVar,value,32); SetEnvironmentVariableW(Detail::pidVar,NULL); if(!n||n>=32)return;
    DWORD pid=0; for(DWORD i=0;i<n;++i){if(value[i]<L'0'||value[i]>L'9'||pid>(MAXDWORD-(value[i]-L'0'))/10)return;pid=pid*10+(value[i]-L'0');} if(!pid||pid==GetCurrentProcessId())return;
    HANDLE p=OpenProcess(SYNCHRONIZE,FALSE,pid);
    Detail::startedByUpdate=true;
    HANDLE ready=OpenEventW(EVENT_MODIFY_STATE,FALSE,Detail::ReadyName(pid).c_str()); if(ready){SetEvent(ready);CloseHandle(ready);}
    if(p){WaitForSingleObject(p,60000);CloseHandle(p);}
}
bool StartedByUpdate() { return Detail::startedByUpdate; }
// 更新後の版が待ち受けできないときに、前の版へ戻して起動し直す
void RevertToPrevious() {
    using namespace Detail;
    std::wstring exe, version; if(previousExe.empty() || !ModulePath(exe)) return;
    if(CurrentVersion(version)) Skip(version);
    std::wstring bad=exe+L".bad"; DeleteFileW(bad.c_str());
    if(!MoveFileW(exe.c_str(),bad.c_str())) return;
    if(!MoveFileW(previousExe.c_str(),exe.c_str())) { MoveFileW(bad.c_str(),exe.c_str()); return; }
    if(!previousDll.empty()) { std::wstring dll=Directory(exe)+L"\\B61Decoder.dll", badDll=dll+L".bad"; DeleteFileW(badDll.c_str()); if(MoveFileW(dll.c_str(),badDll.c_str())) MoveFileW(previousDll.c_str(),dll.c_str()); }
    Log(L"待ち受けに失敗したので前の版に戻しました");
    std::wstring cmd=GetCommandLineW(); STARTUPINFOW si={}; si.cb=sizeof(si); PROCESS_INFORMATION pi={};
    if(CreateProcessW(exe.c_str(),&cmd[0],NULL,NULL,FALSE,0,NULL,NULL,&si,&pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
}
void Start(HWND notify,UINT msg,int mode,int checkHours,FreezeFn freeze,UnfreezeFn unfreeze) {
    using namespace Detail; AcquireSRWLockExclusive(&lock); if(worker){ReleaseSRWLockExclusive(&lock);return;}
    target=notify; message=msg; updateMode=mode; intervalHours=checkHours>0?checkHours:24; if(intervalHours>24*365)intervalHours=24*365; Detail::freeze=freeze; Detail::unfreeze=unfreeze; status={}; status.state=IDLE; assetUrl.clear();assetDigest.clear();checkRequested=applyRequested=false;
    std::wstring current; if(CurrentVersion(current)) ownVersion=current, wcsncpy_s(status.current,current.c_str(),_TRUNCATE);
    stopEvent=CreateEventW(NULL,TRUE,FALSE,NULL); wakeEvent=CreateEventW(NULL,FALSE,FALSE,NULL);
    if(stopEvent&&wakeEvent)worker=CreateThread(NULL,0,Thread,NULL,0,NULL);
    if(!worker){if(stopEvent)CloseHandle(stopEvent);if(wakeEvent)CloseHandle(wakeEvent);stopEvent=wakeEvent=NULL;status.state=FAILED;}
    ReleaseSRWLockExclusive(&lock);
}
void Stop() {
    using namespace Detail; AcquireSRWLockExclusive(&lock); HANDLE t=worker; if(t && stopEvent)SetEvent(stopEvent); ReleaseSRWLockExclusive(&lock);
    if(t)WaitForSingleObject(t,INFINITE);
    AcquireSRWLockExclusive(&lock); if(worker==t && t){CloseHandle(worker);worker=NULL;CloseHandle(stopEvent);CloseHandle(wakeEvent);stopEvent=wakeEvent=NULL;} target=NULL; ReleaseSRWLockExclusive(&lock);
}
void CheckNow() { using namespace Detail; AcquireSRWLockExclusive(&lock); if(worker){checkRequested=true;SetEvent(wakeEvent);} ReleaseSRWLockExclusive(&lock); }
void ApplyNow() { using namespace Detail; AcquireSRWLockExclusive(&lock); if(worker){applyRequested=true;SetEvent(wakeEvent);} ReleaseSRWLockExclusive(&lock); }
Status GetStatus() { using namespace Detail; AcquireSRWLockShared(&lock); Status s=status; ReleaseSRWLockShared(&lock); return s; }
} // namespace AutoUpdate
#pragma pop_macro("new")
#endif // HAVE_UI
