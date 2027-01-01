// The words of Undub (undub.h)
#include "undub.h"

namespace launcher {
namespace {

constexpr UndubWords japanese_voices = {
    "Undub (Japanese voices)",
    "Choose Japanese disc",
    "Keeps the text in English. Requires the Japanese disc (SLPS-01420).",
    "UNDUB",
    "Drop the Japanese disc here",
    "Requires a disc image of the Japanese release: SLPS-01420. Only its voices are used.",
};
constexpr UndubWords english_voices = {
    "English voices",
    "Choose North American disc",
    "Keeps the text in Japanese. Requires the North American disc (SLUS-00863).",
    "ENGLISH VOICES",
    "Drop the North American disc here",
    "Requires a disc image of the North American release: SLUS-00863. Only its voices are used.",
};

} // namespace

const UndubWords &undub_words(std::string_view disc_language) {
    return disc_language == "ja" ? english_voices : japanese_voices;
}

} // namespace launcher
