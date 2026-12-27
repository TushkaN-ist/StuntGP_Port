#pragma once
#include "sgn/source_main_page_navigation.hpp"

namespace sgn::retail
{
struct SourceTitlePageServices;
std::uint32_t create_frontend_tournament_options(FrontendState &, std::uint32_t music_key,
                                                 SourceNavigationPageServices &, SourceMainPageServices &);
void destroy_frontend_tournament_options(FrontendState &, std::uint32_t page);
std::uint32_t dispatch_frontend_tournament_options(FrontendState &, std::uint32_t page, std::uint32_t event,
                                                   SourceNavigationPageServices &, CampaignScoreMusic &,
                                                   SourceMainPageServices &, SourceTitlePageServices &);
} // namespace sgn::retail
