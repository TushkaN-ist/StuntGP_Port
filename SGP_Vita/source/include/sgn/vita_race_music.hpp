#pragma once
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>

namespace sgn::vita
{
class RaceMusic
{
  public:
    RaceMusic();
    ~RaceMusic();
    RaceMusic(const RaceMusic &) = delete;
    RaceMusic &operator=(const RaceMusic &) = delete;
    bool start(const std::filesystem::path &root, std::uint32_t track, bool loop = true, int initial_volume_db = 0);
    int set_volume_db(int volume);
    int set_pan_db(int pan);
    bool finished() const { return finished_.load(); }
    void pause(bool paused) { paused_.store(paused); }

  private:
    struct Stream;
    std::unique_ptr<Stream> stream_;
    static int play(unsigned, void *);
    static int prefetch(unsigned, void *);
    bool fill_chunk(unsigned slot);
    int reader_{-1};
    bool loop_{true};
    unsigned rate_{};
    int apply_levels(int volume, int pan);
    int volume_db_{}, pan_db_{};
    std::atomic<bool> finished_{};
    int file_{-1}, port_{-1}, thread_{-1};
    std::int64_t data_offset_{};
    std::uint32_t data_size_{};
    std::atomic<bool> stopping_{}, paused_{};
};
}
