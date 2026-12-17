#pragma once

#include <Windows.h>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

using SOCKET = int;
using u_long = unsigned long;

#ifndef INVALID_SOCKET
#define INVALID_SOCKET (-1)
#define SOCKET_ERROR (-1)
#define WSAEWOULDBLOCK EWOULDBLOCK
#define WSAECONNRESET ECONNRESET
#define WSAEMSGSIZE EMSGSIZE
#define WSAENOTSOCK ENOTSOCK
#define WSAEISCONN EISCONN
#define WSAECONNABORTED ECONNABORTED
#define WSAEOPNOTSUPP EOPNOTSUPP
#define WSAEFAULT EFAULT
#define WSAEINVAL EINVAL
#define WSANOTINITIALISED 10093
#define WSAVERNOTSUPPORTED 10092
#define SO_EXCLUSIVEADDRUSE 0x10000
#define SIO_UDP_CONNRESET 0x10001
#define MAKEWORD(low, high) ((static_cast<uint16_t>(low)) | (static_cast<uint16_t>(high) << 8))
#endif

struct WSADATA
{
    uint16_t wVersion;
    uint16_t wHighVersion;
    char szDescription[257];
    char szSystemStatus[129];
    uint16_t iMaxSockets;
    uint16_t iMaxUdpDg;
    char* lpVendorInfo;
};

inline int WSAStartup(uint16_t version, WSADATA* data)
{
    if (data)
    {
        data->wVersion = version;
        data->wHighVersion = version;
    }
    return 0;
}
inline int WSACleanup() { return 0; }
inline int WSAGetLastError() { return errno; }
inline int closesocket(SOCKET socket) { return close(socket); }

inline int ioctlsocket(SOCKET socket, long command, u_long* parameter)
{
    if (command == 0x8004667e) command = FIONBIO;
    return ioctl(socket, command, parameter);
}

inline int WSAIoctl(SOCKET, unsigned long command, void*, unsigned long, void*, unsigned long,
                    DWORD* returned, void*, void*)
{
    if (command == SIO_UDP_CONNRESET)
    {
        if (returned) *returned = 0;
        return 0;
    }
    errno = ENOTSUP;
    return SOCKET_ERROR;
}

inline int setsockopt(SOCKET socket, int level, int option, const char* value, int length)
{
    if (option == SO_EXCLUSIVEADDRUSE) return 0;
    if (option == 4) option = SO_REUSEADDR;
    return ::setsockopt(socket, level, option, static_cast<const void*>(value), static_cast<socklen_t>(length));
}
