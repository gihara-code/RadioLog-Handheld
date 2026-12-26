#include "ui/fonts_imgui.h"

#include "ui/theme.h"

#include <sys/stat.h>

namespace radiolog::fonts {

namespace {
ImFont* loaded = nullptr;
}

Status load(const std::string& resourceDir) {
    ImGuiIO& io = ImGui::GetIO();
    const std::string path = resourceDir + "/fonts/Roboto-Medium.ttf";
    struct stat info{};
    if (stat(path.c_str(), &info) == 0) {
        ImFontConfig config;
        config.OversampleH = 2;
        config.PixelSnapH = true;
        loaded = io.Fonts->AddFontFromFileTTF(path.c_str(), theme::COMPACT.font[(int)theme::Font::Body], &config);
    }
    if (loaded) { return Status::success(); }
    loaded = io.Fonts->AddFontDefault(); // so para o app continuar utilizavel
    return Status::failure("Fonte ausente ou ilegível: " + path);
}

ImFont* face() { return loaded ? loaded : ImGui::GetFont(); }

}
