#pragma once
#include "sgn/source_mode2_route.hpp"

namespace sgn::retail
{
void build_multiplayer_standings_44d030(FrontendState &);
void advance_multiplayer_tournament_44dd10(FrontendState &, SourcePageFactoryServices &, SourceNavigationPageServices &,
                                           CampaignScoreMusic &, SourceMode2RouteServices &);
} // namespace sgn::retail
