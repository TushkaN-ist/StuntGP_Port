std::uint32_t source_host_counts_until_tick(const RetailTickClock &clock, std::uint32_t observed) noexcept
{
    // 4424AD..4424CF: EAX=observed-scheduled; CDQ/XOR/SUB magnitude (INT_MIN
    // stays 0x80000000); threshold=increment*30 with 32-bit wrap (LEA/LEA/SHL).
    const std::uint32_t delta = observed - clock.scheduled;
    const std::uint32_t sign = 0u - (delta >> 31);
    const std::uint32_t magnitude = (delta ^ sign) - sign;
    const std::uint32_t threshold = clock.increment * 30u;
    if (magnitude > threshold)
        return 0u; // 4424D4 JBE not taken: 4424D6/4424D7 store observed-1
    if (clock.scheduled < observed)
        return 0u; // 442834/441F1F CMP, JNC not taken
    // scheduled >= observed here and scheduled-observed <= threshold.
    return clock.scheduled - observed + 1u;
}
