#pragma once
// NEW HOST (GL runtime preamble): force-included (/FI) first in every GL
// runtime translation unit. It defines the shim guards, so the REAL shared
// headers (sgn/polygon_d3d12.hpp, sgn/renderer.hpp, sgn/material_d3d12.hpp,
// sgn/font_material_d3d12.hpp) collapse to empty when the glue includes them
// later, and then pulls the GL shim headers. This is required because MSVC
// resolves quoted includes up the includer chain before -I paths, so an
// include-gl overlay directory alone cannot shadow a shared header that the
// glue includes through another header living in include/sgn/.
#define SGN_GL_RUNTIME_SHIM_POLYGON_D3D12_HPP
#define SGN_GL_RUNTIME_SHIM_RENDERER_HPP
#define SGN_GL_RUNTIME_SHIM_MATERIAL_D3D12_HPP
#define SGN_GL_RUNTIME_SHIM_FONT_MATERIAL_D3D12_HPP
#if defined(__VITA__)
// The Vita host seam: input words, handle typedefs and the small OS query
// surface the shared glue names. Every runtime TU sees it (force include).
#include "sgn/gl/vita_gl_compat.hpp"
#endif
#include "sgn/polygon_d3d12.hpp"
#include "sgn/renderer.hpp"
#include "sgn/material_d3d12.hpp"
#include "sgn/font_material_d3d12.hpp"

#if defined(__VITA__)
// MSVC CRT secure functions the glue calls unconditionally; newlib lacks
// them. Same contracts: 0 on success, errno on failure / allocation failure.
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
inline int fopen_s(FILE **file, const char *path, const char *mode)
{
    if (!file)
        return EINVAL;
    *file = std::fopen(path, mode);
    return *file ? 0 : errno;
}
#ifndef _TRUNCATE
#define _TRUNCATE (static_cast<std::size_t>(-1))
#endif
// Wide environment is fixed-off on the Vita host (the pad has one fixed
// widescreen surface; no SGN_ASPECT session override exists).
#include <cwchar>
inline int _wdupenv_s(wchar_t **out, std::size_t *len, const wchar_t *)
{
    if (out)
        *out = nullptr;
    if (len)
        *len = 0;
    return 0;
}
inline int strncpy_s(char *dest, std::size_t dest_size, const char *src, std::size_t count)
{
    // MSVC contract: always NUL-terminates within dest_size; _TRUNCATE copies
    // the fit and reports STRUNCATE (a benign status, not a hard error).
    constexpr std::size_t truncate_all = static_cast<std::size_t>(-1);
    if (!dest || dest_size == 0)
        return EINVAL;
    if (!src)
    {
        dest[0] = '\0';
        return 0;
    }
    const std::size_t src_len = std::strlen(src);
    const std::size_t room = dest_size - 1;
    if (count == truncate_all || (count < src_len ? count : src_len) <= room)
    {
        const std::size_t copy = count == truncate_all ? (src_len < room ? src_len : room) : (count < room ? count : room);
        std::memcpy(dest, src, copy);
        dest[copy] = '\0';
        return 0;
    }
    dest[0] = '\0';
    return ERANGE;
}
inline int _dupenv_s(char **out, std::size_t *len, const char *name)
{
    const char *found = std::getenv(name);
    if (!found)
    {
        if (out)
            *out = nullptr;
        if (len)
            *len = 0;
        return 0;
    }
    const std::size_t n = std::strlen(found) + 1;
    auto buffer = static_cast<char *>(std::malloc(n));
    if (!buffer)
    {
        if (out)
            *out = nullptr;
        if (len)
            *len = 0;
        return ENOMEM;
    }
    std::memcpy(buffer, found, n);
    if (out)
        *out = buffer;
    if (len)
        *len = n;
    return 0;
}
#endif
