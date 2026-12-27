#pragma once

#include "sgn/source_main_page_navigation.hpp"
#include "sgn/source_title_page.hpp"

namespace sgn::retail
{
// PageQuickScore, selector 33, is shared by multiplayer exhibition and tournament.
std::uint32_t create_frontend_multiplayer_score_page_43e000(FrontendState &, std::uint32_t key,
                                                            SourceNavigationPageServices &, SourceMainPageServices &);
void destroy_frontend_multiplayer_score_page_456910(FrontendState &, std::uint32_t page);
std::uint32_t dispatch_frontend_multiplayer_score_page_456950(FrontendState &, std::uint32_t page, std::uint32_t event,
                                                              SourceNavigationPageServices &, CampaignScoreMusic &,
                                                              SourceMainPageServices &, SourceTitlePageServices &);
} // namespace sgn::retail
