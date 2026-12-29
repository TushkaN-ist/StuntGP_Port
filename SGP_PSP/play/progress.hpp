#pragma once
#include <array>

namespace sgpplay {
enum class Mode {arcade, exhibition, time_trial, stunt, championship};
struct Settings {
    unsigned audio=2;
    // The old little-endian value was a 32-bit 0 or 30. Its upper
    // half becomes the detail preference without changing save offsets.
    unsigned short fps=0, detail=0;
    unsigned difficulty=1, sponsor=1, slot=1;
    char name[4]="PSP";
};
struct GridCar {
    unsigned model, livery, ai_skill, ai_mode;
    char name[4];
    unsigned tyre, tuning[64];
};
struct Standing { unsigned sponsor, points, wins, grid; };
struct Series {
    unsigned model, track, laps, round, total, needed, points, credits, grid;
    bool active, branch, bonus;
    unsigned rank, sponsor, wins, challenge_seconds;
    Standing standings[6]; // sorted by points, wins, then reverse grid
    unsigned parts[11];   // carsetup.csv order, component index zero = built-in
    GridCar roster[6];    // grid order, player at grid-1
};
struct Result {
    unsigned track, model, place, time_ms, lap_ms, score;
    unsigned places[6]; // finish places 1..6 in start grid order
    unsigned speed, best_mask; // best race, lap, speed, stunt score = 1,2,4,8
};
struct Commit : Result {
    bool valid, saved, record, advanced, completed, failed;
    unsigned new_cars, new_tracks; // bit (1u << id)
    unsigned points, prize, round;
};
struct Record { unsigned time_ms, lap_ms, score, wins, speed; };

// Only select the folder before loading. A null path restores the PSP default.
void set_save_folder(const char* path);
const char* profile_folder();
void prepare_profile_folder();
void load_progress();
bool save_progress();
Settings& settings();
Mode mode();
void set_mode(Mode);
bool car_unlocked(unsigned model);
bool track_unlocked(unsigned track);
bool car_available(unsigned model);
bool track_available(unsigned track);
GridCar stock_car(unsigned model, unsigned livery=0);
// Zero laps selects the track preset.
struct Exhibition { unsigned laps{}, difficulty{}, opponents{5}; };
inline Exhibition exhibition{};
Series exhibition_grid(unsigned model);

// Slots and rounds are one-based. Arcade uses its own independent slot.
bool begin_series(unsigned model);
bool resume_series();
bool has_series();
const Series& series();
const Series& slot_series(unsigned slot);
unsigned arcade_branch(unsigned choice); // 0 = left, 1 = right. Returns track id.
bool choose_branch(unsigned choice);
unsigned campaign_track(unsigned round);
unsigned sponsor_budget(unsigned sponsor);
unsigned car_price(unsigned model);
unsigned garage_value();
bool buy_car(unsigned model);
const char* part_name(unsigned kind);
unsigned part_min(unsigned kind);
unsigned part_max(unsigned kind);
unsigned part_price(unsigned kind, unsigned level);
unsigned part_trade_in(unsigned kind);
std::array<unsigned,3> part_ratings(unsigned kind, unsigned preview);
int part_cost(unsigned kind, unsigned level); // net, negative for a refund
bool buy_part(unsigned kind, unsigned level);

Commit finish_race(const Result&,bool continuing_trial=false);
const Commit& result();
void clear_result();
const Record& records(unsigned track);
const Record& records(Mode, unsigned track);
unsigned best_score(Mode);
unsigned best_round(Mode);
unsigned trial_target_ms(unsigned track);
} // namespace sgpplay
