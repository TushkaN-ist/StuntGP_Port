#pragma once

#include "web_hints.hpp"
#include "sgn/retail_frontend_language.hpp"
#include <algorithm>
#include <string>

namespace web_hints {
// The original language arena is packed back to back with no room to
// expand a label. Keep the original handles and wrap positions. Only
// strings with device hints need separate, writable drawing buffers.
struct Label {
    unsigned id;
    std::array<std::string, 3> text{};
};
inline Label labels[]{
    {40},{41},{60},{61},{83},{84},{85},{199},{208},{225},{226},{529},{530},
    {536},{537},{543},{544},{551},{557},{558},{610},{614},{617},{620},{623},
    {626},{646},{657},{686},{722},{729}
};

inline void replace_word(std::string &text, std::string_view word, std::string_view replacement) {
    const auto letter = [](char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); };
    for (auto pos = text.find(word); pos != text.npos; pos = text.find(word, pos + replacement.size())) {
        const auto end = pos + word.size();
        if ((!pos || !letter(text[pos - 1])) && (end == text.size() || !letter(text[end])))
            text.replace(pos, word.size(), replacement);
    }
}

inline void load_labels(unsigned language, std::span<const std::uint32_t> handles,
                        std::span<const std::uint8_t> arena) {
    static constexpr const char *names[]{
        "CONTROLS", "BESTURING", "STEUERUNG", "KONTROLLER", "COMANDI", "CONTROLES", "COMMANDES"};
    static constexpr const char *touch_title[]{
        "TAP TO CONTINUE", "TIK OM DOOR TE GAAN", "ZUM FORTFAHREN TIPPEN", "TRYCK F\xD6R ATT FORTS\xC4TTA",
        "TOCCA PER CONTINUARE", "TOCA PARA CONTINUAR", "TOUCHEZ POUR CONTINUER"};
    const unsigned lang = column(language);
    for (auto &entry : labels) {
        const auto id = entry.id;
        const auto handle = handles[id];
        if (!handle || handle > arena.size()) continue;
        const auto source = arena.subspan(handle - 1);
        const auto length = std::find(source.begin(), source.end(), 0) - source.begin();
        for (unsigned device = 0; device < 3; ++device) {
            auto &line = entry.text[device];
            line.assign(reinterpret_cast<const char *>(source.data()), length);
            if (id == 83 || id == 84) {
                line = names[lang];
                continue;
            }
            if (id == 85 && lang == 0) {
                constexpr const char *help[]{"View keyboard and mouse controls.", "View touch controls.",
                                            "View gamepad controls and adjust the stick."};
                line = help[device];
                continue;
            }
            if ((id == 40 || id == 41) && device == touch) {
                line = touch_title[lang];
                continue;
            }
            const char *accept = device == desktop ? "ENTER" : device == touch ? "OK" : "A";
            const char *back = device == desktop ? "ESC" : device == touch ? "BACK" : "B";
            if (id == 199 || id == 208 || id == 722 || id == 41)
                for (auto key : {"START BUTTON", "STARTKNOP", "START", "INICIO"})
                    replace_word(line, key, accept);
            if (device != desktop) {
                for (auto key : {"ENTER","EINGABE","RETUR","INVIO","INTRO","ENTREE","ENTR\xC9" "E","A-KNOP"})
                    replace_word(line, key, accept);
                replace_word(line, "ESC", back);
                if (device == touch && !lang) {
                    replace_word(line, "Press", "Tap");
                    replace_word(line, "PRESS", "TAP");
                }
            }
        }
    }
}

inline std::span<std::uint8_t> menu_label(sgn::retail::FrontendLanguageStrings strings, unsigned handle) {
    if (!handle) return {};
    for (auto &entry : labels) {
        if (strings.text_handles[entry.id] != handle) continue;
        auto &line = entry.text[mode()];
        if (line.empty()) return {};
        return {reinterpret_cast<std::uint8_t *>(line.data()), line.size() + 1};
    }
    return {};
}
} // namespace web_hints
