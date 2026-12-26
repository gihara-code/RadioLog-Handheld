#include "ui/screen.h"

#include <algorithm>

namespace radiolog {

Layout computeLayout(DisplaySize display, const Settings& settings) {
    const float width = (float)display.width, height = (float)display.height;
    UiProfile profile = settings.uiProfile;
    // Perfil manual cuja soma de paineis nao cabe volta ao automatico.
    if ((profile == UiProfile::Wide && display.width < 1200)
        || (profile == UiProfile::FullHd && display.width < 1800)) {
        profile = UiProfile::Auto;
    }
    if (profile == UiProfile::Auto) {
        profile = display.width >= 1600 ? UiProfile::FullHd
            : display.width >= 960 ? UiProfile::Wide : UiProfile::Compact;
    }
    Layout layout;
    layout.profile = profile;
    layout.metrics = profile == UiProfile::FullHd ? &theme::FULL_HD
        : profile == UiProfile::Wide ? &theme::WIDE : &theme::COMPACT;
    layout.content = { 0, layout.metrics->topBar, width,
        std::max(0.0f, height - layout.metrics->topBar - layout.metrics->footer) };
    return layout;
}

}
