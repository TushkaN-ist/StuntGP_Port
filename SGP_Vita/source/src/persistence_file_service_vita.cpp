// NEW HOST (Vita): PersistenceFileService with the same source admission and
// durable replacement semantics, mapped onto the Vita filesystem. The Vita
// IO surface (newlib over ux0:/app0:) has no reparse points, no FILETIME
// replace API and no wide paths, so each Win32 primitive maps to its
// std::filesystem equivalent while the bounded-root, bounded-file and
// throw-on-commit-failure policy stays byte-for-byte the same contract.
#include "sgn/persistence_file_service.hpp"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>
#include <psp2/kernel/processmgr.h>

namespace sgn
{
using namespace retail;
namespace
{
// "ux0:/data/StuntGP" and friends look relative to the C++ path grammar but
// are absolute device roots on the Vita IO layer.
bool vita_device_root(const std::filesystem::path &path)
{
    const std::string text = path.string();
    return text.size() >= 5 && text[1] == 'x' && text.find(':') != std::string::npos && text.find('/') != std::string::npos;
}
void no_reparse(const std::filesystem::path &path)
{
    // No reparse points exist on the Vita filesystems; the check degrades to
    // the same exists/admission outcome without a last-error surface.
    std::error_code ec;
    if (std::filesystem::is_symlink(std::filesystem::symlink_status(path, ec)))
        throw std::runtime_error("persistence path is a reparse point");
}
void no_reparse_chain(const std::filesystem::path &path)
{
    no_reparse(path);
    no_reparse(path.parent_path());
}
void replace_file(const std::filesystem::path &path, std::span<const std::uint8_t> bytes, std::uint64_t &sequence)
{
    std::filesystem::path temporary;
    for (unsigned attempt = 0; attempt < 256; ++attempt)
    {
        temporary = path.parent_path() /
                    ("." + path.filename().string() + ".sgn." + std::to_string(sceKernelGetProcessId()) + "." +
                     std::to_string(++sequence) + ".tmp");
        std::error_code ec;
        if (!std::filesystem::exists(temporary, ec) && !ec)
            break;
        temporary.clear();
    }
    if (temporary.empty())
        throw std::runtime_error("persistence temporary name exhaustion");
    try
    {
        {
            std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
            if (!output)
                throw std::runtime_error("create persistence temporary file");
            output.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            output.flush();
            if (!output)
                throw std::runtime_error("write persistence temporary file");
        }
        no_reparse(path.parent_path());
        no_reparse(path);
        // POSIX rename replaces the destination atomically; the WRITE_THROUGH
        // intent degrades to the close-then-rename ordering.
        std::filesystem::rename(temporary, path);
    }
    catch (...)
    {
        std::error_code ec;
        std::filesystem::remove(temporary, ec);
        throw;
    }
}
} // namespace
struct PersistenceFileService::Impl
{
    struct File
    {
        std::filesystem::path path;
        std::vector<std::uint8_t> bytes;
        std::size_t offset{}, limit{};
        bool writing{}, text{};
    };
    std::filesystem::path root;
    std::map<PersistenceFileHandle, File> files;
    PersistenceFileHandle next{1};
    std::uint64_t sequence{};
    explicit Impl(std::filesystem::path value) : root(std::move(value))
    {
        const bool absolute = root.is_absolute() || vita_device_root(root);
        if (!absolute || root == root.root_path())
            throw std::invalid_argument("persistence root must name an explicit absolute directory");
        root = root.lexically_normal();
        no_reparse_chain(root);
        std::error_code ec;
        if (!std::filesystem::is_directory(root, ec) || ec)
            throw std::invalid_argument("persistence root must already exist");
    }
    std::filesystem::path card_path(std::uint32_t card) const
    {
        if (card > 8)
            throw std::out_of_range("persistence card selector outside host range0..8");
        no_reparse_chain(root);
        const auto parent = root / "save";
        no_reparse(parent);
        const auto result = parent / ("card0" + std::to_string(card));
        no_reparse(result);
        return result;
    }
    std::filesystem::path path(PersistenceFile file) const
    {
        no_reparse_chain(root);
        std::filesystem::path result;
        switch (file.kind)
        {
        case PersistenceFileKind::setup:
            result = card_path(file.card) / "setup.bin";
            break;
        case PersistenceFileKind::detail:
            result = root / "detail.cfg";
            break;
        case PersistenceFileKind::language:
            result = root / "language.cfg";
            break;
        default:
            throw std::invalid_argument("unknown persistence file kind");
        }
        no_reparse(result);
        return result;
    }
    std::filesystem::path replay_path(std::uint32_t card, std::string_view name) const
    {
        // Same original NEW host admission shared by existence and CRT route.
        if (name.size() < 10 || name.size() > 20 || !name.starts_with("ghost") || !name.ends_with(".bin"))
            throw std::invalid_argument("replay basename leaves the source ghost file domain");
        auto digits = name.substr(5, name.size() - 9);
        if (digits.front() == '-')
            digits.remove_prefix(1);
        if (digits.empty() || !std::all_of(digits.begin(), digits.end(), [](char c) { return c >= '0' && c <= '9'; }))
            throw std::invalid_argument("replay basename contains non-decimal path bytes");
        const auto result = card_path(card) / std::string(name);
        no_reparse(result);
        return result;
    }
    File &get(PersistenceFileHandle handle)
    {
        const auto found = files.find(handle);
        if (found == files.end())
            throw std::logic_error("unknown persistence file handle");
        return found->second;
    }
};
PersistenceFileService::PersistenceFileService(std::filesystem::path root)
    : impl_(std::make_unique<Impl>(std::move(root)))
{
}
PersistenceFileService::~PersistenceFileService() = default;
void PersistenceFileService::format_card(std::uint32_t card)
{
    const auto path = impl_->card_path(card);
    std::filesystem::create_directories(path);
    (void)impl_->card_path(card);
}
bool PersistenceFileService::card_directory_exists(std::uint32_t card)
{
    std::error_code ec;
    return std::filesystem::is_directory(impl_->card_path(card), ec) && !ec;
}
std::int32_t PersistenceFileService::file_size(PersistenceFile file)
{
    const auto path = impl_->path(file);
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec) || ec)
        return -1;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec)
        return -1;
    if (size > std::numeric_limits<std::int32_t>::max())
        throw std::runtime_error("persistence file exceeds source signed-size domain");
    return static_cast<std::int32_t>(size);
}
PersistenceFileHandle PersistenceFileService::open(PersistenceFile name, PersistenceAccess access)
{
    const auto path = impl_->path(name);
    const bool writing = access == PersistenceAccess::write_binary || access == PersistenceAccess::write_text;
    const bool text = access == PersistenceAccess::read_text || access == PersistenceAccess::write_text;
    const std::size_t limit = name.kind == PersistenceFileKind::setup ? persistence_size : 4096;
    std::error_code ec;
    if (!std::filesystem::is_directory(path.parent_path(), ec) || ec || std::filesystem::is_directory(path, ec))
        return 0;
    for (const auto &[id, file] : impl_->files)
    {
        (void)id;
        if (file.path == path)
            throw std::logic_error("persistence file already open");
    }
    Impl::File file{path, {}, 0, limit, writing, text};
    if (!writing)
    {
        if (!std::filesystem::is_regular_file(path, ec) || ec)
            return 0;
        const auto size = std::filesystem::file_size(path, ec);
        if (ec)
            return 0;
        if (size > limit)
            throw std::runtime_error("persistence input exceeds bounded host file size");
        std::ifstream input(path, std::ios::binary);
        if (!input)
            return 0;
        file.bytes.resize(static_cast<std::size_t>(size));
        input.read(reinterpret_cast<char *>(file.bytes.data()), static_cast<std::streamsize>(file.bytes.size()));
        file.bytes.resize(static_cast<std::size_t>(input.gcount()));
        if (input.bad())
            throw std::runtime_error("persistence input read failed");
    }
    const auto handle = impl_->next++;
    impl_->files.emplace(handle, std::move(file));
    return handle;
}
std::size_t PersistenceFileService::read(PersistenceFileHandle handle, std::span<std::uint8_t> output)
{
    auto &file = impl_->get(handle);
    if (file.writing)
        throw std::logic_error("read from persistence writer");
    const auto count = std::min(output.size(), file.bytes.size() - file.offset);
    std::copy_n(file.bytes.begin() + static_cast<std::ptrdiff_t>(file.offset), count, output.begin());
    file.offset += count;
    return count;
}
std::size_t PersistenceFileService::write(PersistenceFileHandle handle, std::span<const std::uint8_t> input)
{
    auto &file = impl_->get(handle);
    if (!file.writing)
        throw std::logic_error("write to persistence reader");
    if (input.size() > file.limit - file.bytes.size())
        throw std::length_error("persistence write exceeds host bound");
    file.bytes.insert(file.bytes.end(), input.begin(), input.end());
    return input.size();
}
void PersistenceFileService::scan_decimal(PersistenceFileHandle handle, std::int32_t &value)
{
    auto &file = impl_->get(handle);
    if (file.writing || !file.text)
        throw std::logic_error("decimal scan requires persistence text reader");
    (void)scan_persistence_decimal(std::span<const std::uint8_t>(file.bytes).subspan(file.offset), value);
    file.offset = file.bytes.size();
}
void PersistenceFileService::print_decimal(PersistenceFileHandle handle, std::int32_t value)
{
    const auto text = format_persistence_decimal(value);
    (void)write(handle, {reinterpret_cast<const std::uint8_t *>(text.data()), text.size()});
}
void PersistenceFileService::close(PersistenceFileHandle handle)
{
    auto file = std::move(impl_->get(handle));
    impl_->files.erase(handle);
    if (file.writing)
    {
        no_reparse_chain(impl_->root);
        if (file.path.parent_path() != impl_->root)
            no_reparse(impl_->root / "save");
        replace_file(file.path, file.bytes, impl_->sequence);
    }
}
bool PersistenceFileService::source_setup_exists(std::uint32_t card)
{
    std::error_code ec;
    const auto path = impl_->path({PersistenceFileKind::setup, card});
    return std::filesystem::is_regular_file(path, ec) && !ec;
}
bool PersistenceFileService::source_replay_exists(std::uint32_t card, std::string_view name)
{
    std::error_code ec;
    const auto path = impl_->replay_path(card, name);
    return std::filesystem::is_regular_file(path, ec) && !ec;
}
std::vector<std::uint8_t> PersistenceFileService::source_replay_native_path(std::uint32_t card, std::string_view name)
{
    // The Vita native path domain is narrow UTF-8 bytes: the admitted basename
    // already round-trips, so the encoding conversion chain of the Win32 host
    // reduces to the path text itself (NUL-terminated).
    const auto path = impl_->replay_path(card, name).string();
    std::vector<std::uint8_t> result(path.begin(), path.end());
    result.push_back(0);
    return result;
}
std::uint32_t PersistenceFileService::source_create_card(std::uint32_t card,
                                                         const std::function<void(std::uint32_t)> &report_os_error)
{
    const auto path = impl_->card_path(card);
    std::error_code ec;
    if (std::filesystem::create_directory(path, ec) && !ec)
        return 0;
    report_os_error(ec ? ec.value() : 0);
    return 8;
}
std::uint32_t PersistenceFileService::source_card_used_bytes(std::uint32_t card,
                                                             const std::function<void(std::uint32_t)> &report_os_error)
{
    const auto directory = impl_->card_path(card);
    std::error_code ec;
    if (!std::filesystem::is_directory(directory, ec) || ec)
        return 0xffffffffu;
    std::uint32_t total = 0;
    for (std::filesystem::directory_iterator it(directory, ec), end; it != end; it.increment(ec))
    {
        if (ec)
        {
            report_os_error(ec.value());
            break;
        }
        std::error_code file_ec;
        if (!it->is_directory(file_ec) && !file_ec)
            total += static_cast<std::uint32_t>(it->file_size(file_ec)); // source 32-bit sum wraps
    }
    return total; // source32-bit sum wraps; no recursion or filesystem free-space substitution
}

} // namespace sgn
