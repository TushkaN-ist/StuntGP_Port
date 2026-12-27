#pragma once
#include "sgn/source_main_page_navigation.hpp"
#include "sgn/source_title_page.hpp"

namespace sgn::retail
{
std::uint32_t create_player_assignment_page(FrontendState &, std::uint32_t music_key);
void dispatch_player_assignment_page(FrontendState &, std::uint32_t page, std::uint32_t event,
                                     SourceNavigationPageServices &, CampaignScoreMusic &,
                                     SourceMainPageServices &, SourceTitlePageServices &);
}
