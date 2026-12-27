#pragma once
#include "sgn/source_application_entry.hpp"
#include "sgn/retail_scene_transition.hpp"
#include "sgn/source_main_menu_children.hpp"
#include <sstream>

namespace sgn
{
class SourceMenuUnreconstructed final : public retail::SourceApplicationEntryServices,
                                        public retail::SceneTransitionServices,
                                        public retail::SourceMainMenuRequiredServices
{
    [[noreturn]] static void missing(const char *operation, std::uint32_t identity)
    {
        std::ostringstream message;
        message << "Source menu: unreconstructed " << operation << " (0x" << std::hex << identity << ')';
        throw FormatError(message.str());
    }

  public:
    void show_cursor(bool) override
    {
        missing("unexpected cursor receiver", 0x44ea82);
    }
    std::uint32_t initialize_window_44e890(const retail::SourceApplicationEntryArguments &) override
    {
        missing("unexpected window receiver", 0x44e890);
    }
    void invoke(retail::SourceApplicationCall call) override
    {
        missing("application operation", static_cast<std::uint32_t>(call));
    }
    void perform(retail::SceneOperation call) override
    {
        missing("scene operation", static_cast<std::uint32_t>(call));
    }
    void select_audio_environment(std::uint32_t) override
    {
        missing("audio environment", 0x460af0);
    }
    void initialize_menu_viewport(std::uint32_t) override
    {
        missing("unexpected viewport receiver", 0x424c30);
    }
    void reset_tick_clock() override
    {
        missing("unexpected clock receiver", 0x442100);
    }
    std::uint32_t create_remaining_page(retail::FrontendState &, std::uint32_t, std::uint32_t kind) override
    {
        missing("page factory selector", kind);
    }
    void close_remaining_page(retail::FrontendState &, std::uint32_t, std::uint32_t callback) override
    {
        missing("page close", callback);
    }
    void remaining_page_event(retail::FrontendState &, std::uint32_t, std::uint32_t callback, std::uint32_t,
                              std::uint32_t) override
    {
        missing("page event", callback);
    }
    void run_remaining_mode(retail::FrontendState &, std::uint32_t, std::uint32_t entry) override
    {
        missing("game mode", entry);
    }
};
}
