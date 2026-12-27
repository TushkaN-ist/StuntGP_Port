#pragma once

#include <emscripten.h>
#include <array>
#include <cstdint>
#include <span>
#include <string_view>

namespace web_hints {
enum Mode { desktop, touch, gamepad };
inline Mode mode() {
    const auto value = EM_ASM_INT({ return Module['inputMode'] | 0; });
    return value == 1 ? touch : value == 2 ? gamepad : desktop;
}

inline const char *pick(const char *pc, const char *phone, const char *pad) {
    const auto device = mode();
    return device == touch ? phone : device == gamepad ? pad : pc;
}

inline std::span<const std::uint8_t> bytes(const char *text) {
    return {reinterpret_cast<const std::uint8_t *>(text), std::char_traits<char>::length(text) + 1};
}

inline unsigned column(unsigned language) {
    return language >= 1 && language <= 7 ? language - 1 : 0;
}

inline auto continue_prompt(unsigned language) {
    static constexpr const char *prompts[][3]{
        {"PRESS ENTER", "TAP OK", "PRESS A"},
        {"DRUK OP ENTER", "TIK OP OK", "DRUK OP A"},
        {"EINGABE DRUECKEN", "OK ANTIPPEN", "A DRUECKEN"},
        {"TRYCK RETUR", "TRYCK OK", "TRYCK A"},
        {"PREMI INVIO", "TOCCA OK", "PREMI A"},
        {"PULSA INTRO", "TOCA OK", "PULSA A"},
        {"APPUYEZ SUR ENTREE", "TOUCHEZ OK", "APPUYEZ SUR A"}
    };
    return bytes(prompts[column(language)][mode()]);
}

// Keep the driving reference identical in the frontend and pause panel.
// The Vita renderer receives Latin-1 text after the usual menu conversion.
enum Action { pedals, steer, turbo, stunt, camera, recover, pause, gear, navigate, confirm };
struct Binding {
    std::u8string_view labels[7];
    const char *keys[3];
};
inline constexpr Binding bindings[]{
    {{u8"Gas / Brake", u8"Gas / Rem", u8"Gas / Bremse", u8"Gas / Broms", u8"Gas / Freno", u8"Gas / Freno", u8"Gaz / Frein"},
     {"W / S   OR   UP / DOWN", "PEDALS", "RT / LT"}},
    {{u8"Steer", u8"Sturen", u8"Lenken", u8"Styr", u8"Sterzo", u8"Dirección", u8"Direction"},
     {"A / D   OR   LEFT / RIGHT", "ARROWS", "LEFT STICK"}},
    {{u8"Turbo", u8"Turbo", u8"Turbo", u8"Turbo", u8"Turbo", u8"Turbo", u8"Turbo"},
     {"SPACE", "HOLD TURBO", "X"}},
    {{u8"Stunt / Drift", u8"Stunt / Drift", u8"Stunt / Drift", u8"Trick / Sladd", u8"Acrobazia / Drift", u8"Acrobacia / Derrape", u8"Cascade / Dérapage"},
     {"SHIFT", "HOLD STUNT", "Y"}},
    {{u8"Camera", u8"Camera", u8"Kamera", u8"Kamera", u8"Telecamera", u8"Cámara", u8"Caméra"},
     {"C", "TAP CAMERA", "D-PAD UP"}},
    {{u8"Reset car", u8"Auto terug", u8"Auto zurück", u8"Återställ bil", u8"Ripristina auto", u8"Recolocar coche", u8"Replacer la voiture"},
     {"R", "TAP RESET", "VIEW / SELECT"}},
    {{u8"Pause", u8"Pauze", u8"Pause", u8"Paus", u8"Pausa", u8"Pausa", u8"Pause"},
     {"ESC / ENTER", "TAP PAUSE", "START"}},
    {{u8"Manual shift", u8"Schakelen", u8"Schalten", u8"Växla", u8"Cambio manuale", u8"Cambio manual", u8"Boîte manuelle"},
     {"Z", "SHIFT GEAR", "A"}},
    {{u8"Navigate", u8"Navigatie", u8"Navigation", u8"Navigera", u8"Navigazione", u8"Navegar", u8"Navigation"},
     {"MOUSE, ARROWS OR WASD", "TAP OR USE ARROWS", "LEFT STICK OR D-PAD"}},
    {{u8"Select / Back", u8"Kiezen / Terug", u8"Wählen / Zurück", u8"Välj / Tillbaka", u8"Scegli / Indietro", u8"Elegir / Volver", u8"Valider / Retour"},
     {"ENTER OR Z / ESC", "OK / BACK", "A / B"}}
};

inline const char *device_name(Mode device) {
    constexpr const char *names[]{"KEYBOARD AND MOUSE", "TOUCH CONTROLS", "GAMEPAD"};
    return names[device];
}
} // namespace web_hints
