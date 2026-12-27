#pragma once
#include <algorithm>
#include <filesystem>
#include <string>
#include <string_view>

namespace sgn::vita
{
// The original PC data uses Windows path spelling. Find the actual names on
// the mounted volume before passing the path to the Vita C runtime.
inline std::filesystem::path retail_asset_path(const std::filesystem::path &root, std::string_view source_name)
{
    std::string name(source_name);
    for (char &c : name)
        if (c == '\\')
            c = '/';
    const std::filesystem::path path(name);
    if (path.has_root_path())
        return root / path;

    const auto fold = [](auto c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c; };
    auto parent = root;
    for (const auto &part : path)
    {
        if (part.empty() || part == ".")
            continue;
        auto selected = part;
        if (part != "..")
        {
            std::error_code ec;
            const std::filesystem::directory_iterator end;
            bool matched = false;
            for (std::filesystem::directory_iterator it(parent, ec); !ec && it != end; it.increment(ec))
            {
                const auto entry = it->path().filename();
                if (entry.native() == part.native())
                {
                    selected = entry;
                    break;
                }
                const auto &a = entry.native(), &b = part.native();
                if (a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(),
                        [&](auto x, auto y) { return fold(x) == fold(y); }) &&
                    (!matched || a < selected.native()))
                {
                    selected = entry;
                    matched = true;
                }
            }
        }
        parent /= selected;
    }
    return parent;
}
}
