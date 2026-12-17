#pragma once

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#define _O_RDONLY O_RDONLY
#define _O_WRONLY O_WRONLY
#define _O_RDWR O_RDWR
#define _O_APPEND O_APPEND
#define _O_CREAT O_CREAT
#define _O_TRUNC O_TRUNC
#define _O_EXCL O_EXCL
#define _O_BINARY 0
#define _O_TEXT 0
#define _S_IWRITE 0x0080
#define _S_IREAD 0x0100

#define _open open
#define _close close
#define _read read
#define _write write
#define _lseek lseek
#define _tell(fd) lseek((fd), 0, SEEK_CUR)
#define _filelength(fd) static_cast<off_t>([](int descriptor) { struct stat status; return fstat(descriptor, &status) == 0 ? status.st_size : -1; }(fd))
