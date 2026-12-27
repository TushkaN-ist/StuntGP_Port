#pragma once
// File imports of the recovered CRT. Descriptor buffering, guest handle tokens
// and save formats stay in source_native_crt.cpp.
#include "sgn/gl/vita_gl_compat.hpp"
#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <array>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

using BOOL = int;
using LONG = std::int32_t;
#define INVALID_HANDLE_VALUE reinterpret_cast<HANDLE>(~std::uintptr_t{})
struct SECURITY_ATTRIBUTES {
  DWORD size;
  void *descriptor;
  BOOL inherit;
};
using FILETIME = std::time_t;
struct WIN32_FIND_DATAA {
  DWORD dwFileAttributes, nFileSizeLow, nFileSizeHigh;
  FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime;
  char cFileName[260];
};
inline thread_local DWORD vita_crt_error{};
inline DWORD GetLastError() { return vita_crt_error; }
inline void SetLastError(DWORD v) { vita_crt_error = v; }
inline bool crt_failed() {
  switch (errno) {
  case ENOENT:
    vita_crt_error = 2;
    break;
  case ENOTDIR:
    vita_crt_error = 3;
    break;
  case EACCES:
    vita_crt_error = 5;
    break;
  case EBADF:
    vita_crt_error = 6;
    break;
  case ENOMEM:
    vita_crt_error = 8;
    break;
  case EEXIST:
    vita_crt_error = 80;
    break;
  case ENOSPC:
    vita_crt_error = 112;
    break;
  default:
    vita_crt_error = 87;
    break;
  }
  return false;
}
inline HANDLE file_handle(int fd) {
  return fd < 0 ? INVALID_HANDLE_VALUE
                : reinterpret_cast<HANDLE>(static_cast<std::uintptr_t>(fd) + 1);
}
inline int file_descriptor(HANDLE h) {
  return static_cast<int>(reinterpret_cast<std::uintptr_t>(h) - 1);
}
inline std::string vita_file_name(const char *p) {
  std::string name(p);
  std::replace(name.begin(), name.end(), '\\', '/');
  return name;
}
inline HANDLE CreateFileA(const char *p, DWORD access, DWORD,
                          SECURITY_ATTRIBUTES *, DWORD disposition, DWORD,
                          void *) {
  int flags = access & 0x40000000u ? (access & 0x80000000u ? O_RDWR : O_WRONLY)
                                   : O_RDONLY;
  switch (disposition) {
  case 1:
    flags |= O_CREAT | O_EXCL;
    break;
  case 2:
    flags |= O_CREAT | O_TRUNC;
    break;
  case 3:
    break;
  case 4:
    flags |= O_CREAT;
    break;
  case 5:
    flags |= O_TRUNC;
    break;
  default:
    SetLastError(87);
    return INVALID_HANDLE_VALUE;
  }
  const auto fd = open(vita_file_name(p).c_str(), flags, 0666);
  if (fd < 0)
    crt_failed();
  return file_handle(fd);
}
inline BOOL CloseHandle(HANDLE h) {
  return close(file_descriptor(h)) == 0 || crt_failed();
}
inline BOOL ReadFile(HANDLE h, void *b, DWORD n, DWORD *out, void *) {
  const auto got = read(file_descriptor(h), b, n);
  if (got < 0)
    return crt_failed();
  *out = got;
  return true;
}
inline BOOL WriteFile(HANDLE h, const void *b, DWORD n, DWORD *out, void *) {
  const auto got = write(file_descriptor(h), b, n);
  if (got < 0)
    return crt_failed();
  *out = got;
  return true;
}
inline BOOL FlushFileBuffers(HANDLE h) {
  return fsync(file_descriptor(h)) == 0 || crt_failed();
}
inline DWORD SetFilePointer(HANDLE h, LONG offset, void *, DWORD method) {
  const auto pos = lseek(file_descriptor(h), offset, method);
  if (pos < 0)
    crt_failed();
  return static_cast<DWORD>(pos);
}
inline std::array<HANDLE, 3> &vita_standard_handles() {
  static std::array<HANDLE, 3> handles{file_handle(0), file_handle(1), file_handle(2)};
  return handles;
}
inline HANDLE GetStdHandle(DWORD code) {
  const auto index = static_cast<DWORD>(-10) - code;
  if (index < 3) return vita_standard_handles()[index];
  SetLastError(87);
  return INVALID_HANDLE_VALUE;
}
inline BOOL SetStdHandle(DWORD code, HANDLE handle) {
  const auto index = static_cast<DWORD>(-10) - code;
  if (index >= 3) { SetLastError(87); return false; }
  vita_standard_handles()[index] = handle;
  return true;
}
inline DWORD GetFileType(HANDLE h) {
  struct stat s{};
  if (fstat(file_descriptor(h), &s) < 0) {
    crt_failed();
    return 0;
  }
  return S_ISCHR(s.st_mode) ? 2 : S_ISFIFO(s.st_mode) ? 3 : 1;
}
inline void SetHandleCount(DWORD) {} // old DOS handle-table reservation

inline HANDLE FindFirstFileA(const char *p, WIN32_FIND_DATAA *entry) {
  // The save file-size query passes the exact bounded card pathname.
  const auto path = vita_file_name(p);
  struct stat s{};
  if (stat(path.c_str(), &s) < 0) {
    crt_failed();
    return INVALID_HANDLE_VALUE;
  }
  auto name = path.substr(path.find_last_of('/') + 1);
  if (name.size() >= sizeof(entry->cFileName)) {
    SetLastError(206);
    return INVALID_HANDLE_VALUE;
  }
  std::memcpy(entry->cFileName, name.c_str(), name.size() + 1);
  entry->dwFileAttributes = S_ISDIR(s.st_mode) ? 16 : 128;
  entry->ftCreationTime = s.st_ctime;
  entry->ftLastAccessTime = s.st_atime;
  entry->ftLastWriteTime = s.st_mtime;
  entry->nFileSizeLow = static_cast<DWORD>(s.st_size);
  entry->nFileSizeHigh = static_cast<std::uint64_t>(s.st_size) >> 32;
  const auto fd = open(path.c_str(), O_RDONLY);
  if (fd < 0)
    crt_failed();
  return file_handle(fd);
}
inline BOOL FindClose(HANDLE h) { return CloseHandle(h); }

constexpr unsigned MAX_LEADBYTES = 12;
struct CPINFO {
  unsigned MaxCharSize{};
  unsigned char LeadByte[MAX_LEADBYTES]{};
};
inline BOOL GetCPInfo(unsigned code, CPINFO *info) {
  if (code != 0 && code != 1252 && code != 437)
    return false;
  info->MaxCharSize = 1;
  return true;
}
inline unsigned GetOEMCP() { return 437; }
inline std::pair<std::uint8_t, std::uint8_t> vita_crt_case(unsigned v) {
  if ((v >= 'A' && v <= 'Z') || (v >= 0xc0 && v <= 0xde && v != 0xd7))
    return {0x10, v + 32};
  if ((v >= 'a' && v <= 'z') || (v >= 0xe0 && v <= 0xfe && v != 0xf7))
    return {0x20, v - 32};
  constexpr std::uint8_t extra[][2] = {
      {0x8a, 0x9a}, {0x8c, 0x9c}, {0x8e, 0x9e}, {0x9f, 0xff}};
  for (auto &pair : extra) {
    if (v == pair[0])
      return {0x10, pair[1]};
    if (v == pair[1])
      return {0x20, pair[0]};
  }
  return {};
}
