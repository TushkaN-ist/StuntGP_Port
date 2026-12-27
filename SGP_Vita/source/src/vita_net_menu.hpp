#pragma once
#include <array>
#include <cstdint>
namespace sgn::retail {
class FrontendState;
class SourceMainMenuChildren;
class SourceMenuWidgetDrawChildren;
struct CampaignScoreMusic;
}

namespace sgpplay::net {
// Return false to pass an event on to the original split-screen menu.
bool menu_event(sgn::retail::FrontendState &, std::uint32_t page, std::uint32_t event,
                sgn::retail::SourceMainMenuChildren &, sgn::retail::CampaignScoreMusic &);
void menu_close();
bool picker_disconnected();
unsigned opponent_limit();
void track_summary(sgn::retail::FrontendState &, sgn::retail::SourceMenuWidgetDrawChildren &);
bool track_button(sgn::retail::FrontendState &, unsigned row, unsigned layer, unsigned style,
                  const std::array<std::uint32_t, 11> &);
}
