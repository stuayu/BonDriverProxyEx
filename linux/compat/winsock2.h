#ifndef BDP_LINUX_WINSOCK2_H
#define BDP_LINUX_WINSOCK2_H
#include <windows.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
typedef struct sockaddr SOCKADDR;
typedef struct sockaddr_in SOCKADDR_IN;
typedef struct sockaddr_in6 SOCKADDR_IN6;
typedef struct sockaddr_storage SOCKADDR_STORAGE;
typedef struct sockaddr_in SOCKADDR_IN;
#ifndef SO_EXCLUSIVEADDRUSE
#define SO_EXCLUSIVEADDRUSE SO_REUSEADDR
#endif
struct WSADATA { WORD wVersion, wHighVersion; char szDescription[257]; char szSystemStatus[129]; unsigned short iMaxSockets, iMaxUdpDg; char *lpVendorInfo; };
inline int WSAStartup(WORD, WSADATA*){ return 0; }
inline int WSACleanup(){ return 0; }
inline int WSAGetLastError(){ return errno; }
inline int closesocket(int s){ return ::close(s); }
inline int ioctlsocket(int s, long cmd, unsigned long *arg){
  if(cmd==FIONBIO){ int flags=::fcntl(s,F_GETFL,0); if(*arg) flags|=O_NONBLOCK; else flags&=~O_NONBLOCK; return ::fcntl(s,F_SETFL,flags); }
  return -1;
}
// shutdown() is the one from <sys/socket.h>: a wrapper with the same name and signature would call itself.
#endif
