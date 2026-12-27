// NEW HOST (Vita): the 42E72B numeric receiver. ARM has no x87 control word,
// so the receiver drives the byte-verified shadow-CW port
// (source_numeric_port.cpp): the shadow starts at the CRT default 0x027F and
// the read-modify-write pair stays self-consistent, exactly like the port
// oracle contract documents.
#include "sgn/source_numeric_control.hpp"
#include <stdexcept>

extern "C" std::uint32_t sgn_source_read_x87_control_port() noexcept;
extern "C" void sgn_source_write_x87_control_port(std::uint32_t control) noexcept;

namespace sgn::retail
{
namespace
{
class VitaControl final : public SourceX87Control
{
  public:
    std::uint16_t fstcw() override
    {
        const auto word = static_cast<std::uint16_t>(sgn_source_read_x87_control_port());
        if ((word & 0x3fu) != 0x3fu)
            throw std::runtime_error(
                "source numeric receiver requires masked exceptions; unmasked trap equivalence is not implemented");
        return word;
    }
    void fldcw(std::uint16_t word) override
    {
        sgn_source_write_x87_control_port(word); // shadow CW: the Vita hardware boundary
    }
};
} // namespace
void prepare_source_numeric_win64_429510()
{
    VitaControl native;
    prepare_source_numeric_429510(native);
}
} // namespace sgn::retail
