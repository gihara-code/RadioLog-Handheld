#pragma once

#include "audio/sink.h"
#include "platform/input.h"

#include <memory>
#include <string>
#include <vector>

// Fachada do SDL2/EGL/ImGui backend. So src/platform inclui SDL.

namespace radiolog {

struct WindowOptions {
    int width = 0, height = 0;      // 0 = tela cheia no tamanho do compositor
    std::string script;             // RADIOLOG_SCRIPT: "2:down;3:confirm;5:shot=a.png;6:quit"
};

struct PumpResult {
    bool quit = false;
    bool resized = false;
    bool resumed = false;           // CLOCK_BOOTTIME avancou mais que MONOTONIC
    bool visible = true;            // sem foco/minimizada: nao desenhar
    bool woken = false;
    std::vector<ActionEvent> actions;
    float leftX = 0, leftY = 0, rightX = 0, rightY = 0; // -1..1, zona morta aplicada
};

struct DisplaySize {
    int width = 0, height = 0;      // pixels reais; 0 ate o compositor informar
};

class IPlatform {
public:
    virtual ~IPlatform() = default;
    virtual Status open(const WindowOptions& options) = 0;
    // Dorme ate evento, wake(), prazo do InputMapper ou timeoutMs (-1 = sem).
    virtual PumpResult pump(int timeoutMs) = 0;
    virtual void wake() = 0;        // qualquer thread
    virtual DisplaySize display() const = 0;
    virtual void beginFrame() = 0;  // novo quadro ImGui
    virtual void endFrame() = 0;    // desenha e apresenta
    virtual Status screenshot(const std::string& pngPath) = 0; // antes do swap
    virtual void setControls(const ControlConfig& config) = 0;
    virtual ButtonSet physicalButtons() const = 0; // tela de teste/remapeamento
    virtual std::string deviceTree() const = 0;
    virtual Opt<int> batteryPercent() const = 0;   // lido no maximo a cada 30 s
    virtual std::unique_ptr<IAudioSink> createSink() = 0;
};

std::unique_ptr<IPlatform> createSdlPlatform();

}
