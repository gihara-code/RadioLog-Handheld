#include "platform/input.h"

#include <json.hpp>

#include <algorithm>
#include <cctype>
#include <initializer_list>

namespace radiolog {

namespace {

constexpr uint64_t REPEAT_DELAY_MS = 320, REPEAT_MS = 95, FAST_AFTER_MS = 1500, FAST_MS = 48;
constexpr uint64_t RESET_MS = 3000, RESET_VISIBLE_MS = 1000, RESET_TICK_MS = 50;
constexpr int ACTION_COUNT = (int)Action::Count;

const char* const BUTTON_IDS[BUTTON_COUNT] = { "a", "b", "x", "y", "l1", "r1", "l2", "r2",
    "select", "start", "l3", "r3", "up", "down", "left", "right" };
const char* const ACTION_IDS[ACTION_COUNT] = { "up", "down", "left", "right", "confirm", "back",
    "filter", "annotate", "menu", "alternate", "previous", "next", "sectionPrevious",
    "sectionNext", "exit", "resetControls" };

bool isDpad(Button b) { return b >= Button::Up && b <= Button::Right; }
bool remappable(Action a) { return a >= Action::Confirm && a <= Action::SectionNext; }

// A troca e a propria inversa: serve nos dois sentidos.
Button swapped(const ControlConfig& config, Button b) {
    if (config.swapAB && b == Button::A) { return Button::B; }
    if (config.swapAB && b == Button::B) { return Button::A; }
    if (config.swapXY && b == Button::X) { return Button::Y; }
    if (config.swapXY && b == Button::Y) { return Button::X; }
    return b;
}

Action actionFor(const ControlConfig& config, Button physical) {
    Button logical = swapped(config, physical);
    for (int i = 0; i < ACTION_COUNT; i++) {
        if (config.bindings[i] == logical) { return (Action)i; }
    }
    return Action::Count;
}

bool knownProfile(const std::string& id) {
    for (const DeviceProfile& p : deviceProfiles()) {
        if (id == p.id) { return true; }
    }
    return false;
}

}

ControlConfig::ControlConfig() {
    bindings.fill(Button::None);
    auto set = [&](Action a, Button b) { bindings[(int)a] = b; };
    set(Action::Up, Button::Up);
    set(Action::Down, Button::Down);
    set(Action::Left, Button::Left);
    set(Action::Right, Button::Right);
    set(Action::Confirm, Button::A);
    set(Action::Back, Button::B);
    set(Action::Filter, Button::X);
    set(Action::Annotate, Button::Y);
    set(Action::Menu, Button::Start);
    set(Action::Alternate, Button::Select);
    set(Action::Previous, Button::L1);
    set(Action::Next, Button::L2);
    set(Action::SectionPrevious, Button::R1);
    set(Action::SectionNext, Button::R2);
}

const std::vector<DeviceProfile>& deviceProfiles() {
    static const std::vector<DeviceProfile> list = {
        { "auto", "Automático", false },
        { "rg35xxh", "RG35XX H", false },
        { "r36s", "R36S", false },
        { "x55", "X55", false },
        { "airx", "Mangmi Air X", true },
        { "custom", "Personalizado", false },
    };
    return list;
}

std::string detectProfile(const std::string& deviceTree) {
    std::string text = deviceTree;
    for (char& c : text) { c = (char)std::tolower((unsigned char)c); }
    auto has = [&](std::initializer_list<const char*> parts) {
        for (const char* part : parts) {
            if (text.find(part) != std::string::npos) { return true; }
        }
        return false;
    };
    if (has({ "rg35xx h", "rg35xx-h" })) { return "rg35xxh"; }
    if (has({ "x55" })) { return "x55"; }
    if (has({ "air x", "airx", "air-x", "mangmi" })) { return "airx"; }
    if (has({ "r36s", "r35s", "rg351", "odroid-go", "rk3326" })) { return "r36s"; }
    return "";
}

bool facesByPosition(const std::string& detected, int vendor) {
    return detected == "x55" && vendor == 0x054c;
}

const DeviceProfile& effectiveProfile(const ControlConfig& config, const std::string& detected) {
    bool automatic = config.profile == "auto" || config.profile == "custom";
    const std::string& id = automatic && !detected.empty() ? detected : config.profile;
    for (const DeviceProfile& profile : deviceProfiles()) {
        if (id == profile.id) { return profile; }
    }
    return deviceProfiles().front();
}

Status bindAction(ControlConfig& config, Action action, Button button) {
    if (!remappable(action)) { return Status::failure("Esta função não pode ser remapeada."); }
    if ((int)button < 0 || (int)button >= BUTTON_COUNT || isDpad(button)) {
        return Status::failure("O direcional não pode ser usado em outra função.");
    }
    Button logical = swapped(config, button);
    Button old = config.bindings[(int)action];
    for (int i = 0; i < ACTION_COUNT; i++) {
        if (config.bindings[i] == logical) { config.bindings[i] = old; }
    }
    config.bindings[(int)action] = logical;
    return Status::success();
}

Button buttonFor(const ControlConfig& config, Action action) {
    if ((int)action < 0 || (int)action >= ACTION_COUNT) { return Button::None; }
    return swapped(config, config.bindings[(int)action]);
}

const char* buttonLabel(Button button) {
    static const char* const labels[BUTTON_COUNT] = { "A", "B", "X", "Y", "L1", "R1", "L2", "R2",
        "SELECT", "START", "L3", "R3", "Cima", "Baixo", "Esquerda", "Direita" };
    int i = (int)button;
    return i >= 0 && i < BUTTON_COUNT ? labels[i] : "-";
}

const char* actionLabel(Action action) {
    static const char* const labels[ACTION_COUNT] = { "Cima", "Baixo", "Esquerda", "Direita",
        "Confirmar", "Voltar", "Filtro / velocidade", "Anotar", "Menu", "Alternar / modificador",
        "Anterior / página acima", "Próxima / página abaixo", "Trecho anterior", "Trecho seguinte",
        "Sair", "Restaurar controles" };
    int i = (int)action;
    return i >= 0 && i < ACTION_COUNT ? labels[i] : "-";
}

std::string controlsToJson(const ControlConfig& config) {
    nlohmann::json bindings = nlohmann::json::object();
    for (int i = (int)Action::Confirm; i <= (int)Action::SectionNext; i++) {
        int b = (int)config.bindings[i];
        if (b >= 0 && b < BUTTON_COUNT) { bindings[ACTION_IDS[i]] = BUTTON_IDS[b]; }
    }
    nlohmann::json json = { { "profile", config.profile }, { "swapAB", config.swapAB },
        { "swapXY", config.swapXY }, { "bindings", bindings } };
    return json.dump();
}

ControlConfig controlsFromJson(const std::string& text) {
    ControlConfig config;
    nlohmann::json json = nlohmann::json::parse(text, nullptr, false);
    if (!json.is_object()) { return config; }
    auto profile = json.find("profile");
    if (profile != json.end() && profile->is_string() && knownProfile(profile->get<std::string>())) {
        config.profile = profile->get<std::string>();
    }
    auto flag = [&](const char* key, bool& out) {
        auto it = json.find(key);
        if (it != json.end() && it->is_boolean()) { out = it->get<bool>(); }
    };
    flag("swapAB", config.swapAB);
    flag("swapXY", config.swapXY);

    auto saved = json.find("bindings");
    if (saved == json.end() || !saved->is_object()) { return config; }
    auto bindings = config.bindings;
    for (int i = (int)Action::Confirm; i <= (int)Action::SectionNext; i++) {
        auto it = saved->find(ACTION_IDS[i]);
        if (it == saved->end()) { continue; }
        if (!it->is_string()) { return config; }
        std::string name = it->get<std::string>();
        int b = 0;
        while (b < BUTTON_COUNT && name != BUTTON_IDS[b]) { b++; }
        if (b == BUTTON_COUNT || isDpad((Button)b)) { return config; }
        bindings[i] = (Button)b;
    }
    // Duas funcoes no mesmo botao: mapeamento inteiro volta ao padrao.
    ButtonSet used;
    for (Button b : bindings) {
        if (b == Button::None) { continue; }
        if (used[(int)b]) { return config; }
        used.set((int)b);
    }
    config.bindings = bindings;
    return config;
}

void InputMapper::setConfig(const ControlConfig& value) {
    config = value;
    reset();
}

void InputMapper::reset() {
    blocked = previous;
    live.reset();
    modifierUsed = false;
}

void InputMapper::update(const ButtonSet& pressed, uint64_t nowMs, std::vector<ActionEvent>& out) {
    const ButtonSet before = previous;
    previous = pressed;
    blocked &= pressed;

    // L1 + R1 usa o estado fisico: funciona com qualquer mapeamento ou bloqueio.
    const int l1 = (int)Button::L1, r1 = (int)Button::R1;
    if (pressed[l1] && pressed[r1]) {
        if (!combo) {
            combo = true;
            comboFired = false;
            comboStart = nowMs;
            comboTick = nowMs + RESET_VISIBLE_MS;
        }
        for (int b : { l1, r1 }) {
            blocked.set(b);
            live.reset(b);
        }
        while (!comboFired && comboTick <= nowMs && comboTick < comboStart + RESET_MS) {
            comboTick = std::min(comboTick + RESET_TICK_MS, comboStart + RESET_MS);
        }
        if (!comboFired && nowMs - comboStart >= RESET_MS) {
            comboFired = true;
            out.push_back({ Action::ResetControls, Phase::Press, false, (uint32_t)(nowMs - comboStart) });
        }
    }
    else {
        combo = false;
    }

    const int alt = (int)buttonFor(config, Action::Alternate);
    auto held = [&](int b) { return (uint32_t)(nowMs - pressedAt[b]); };

    for (int b = 0; b < BUTTON_COUNT; b++) {
        if (!before[b] || pressed[b] || !live[b]) { continue; }
        live.reset(b);
        if (b == alt) {
            if (!modifierUsed) { out.push_back({ Action::Alternate, Phase::Press, false, held(b) }); }
        }
        else {
            out.push_back({ pressedAction[b], Phase::Release, modifiedPress[b], held(b) });
        }
    }

    // Alternate primeiro: apertado junto com outro, conta como modificador.
    if (alt >= 0 && pressed[alt] && !before[alt] && !blocked[alt]) {
        live.set(alt);
        pressedAt[alt] = nowMs;
        nextRepeat[alt] = 0;
        modifierUsed = (before & pressed).any();
    }
    const bool modifying = alt >= 0 && live[alt];
    for (int b = 0; b < BUTTON_COUNT; b++) {
        if (b == alt || !pressed[b]) { continue; }
        if (before[b]) {
            if (live[b] && nextRepeat[b] && nowMs >= nextRepeat[b]) {
                out.push_back({ pressedAction[b], Phase::Repeat, modifiedPress[b], held(b) });
                uint64_t interval = held(b) >= FAST_AFTER_MS ? FAST_MS : REPEAT_MS;
                // Sem rajada quando o laco atrasa.
                nextRepeat[b] = std::max(nextRepeat[b] + interval, nowMs + 1);
                if (nextRepeat[b] < nowMs + interval / 2) { nextRepeat[b] = nowMs + interval; }
            }
            continue;
        }
        // Um aperto de qualquer outro botao consome o Alternate.
        if (modifying) { modifierUsed = true; }
        if (blocked[b]) { continue; }
        Action action = actionFor(config, (Button)b);
        if (action == Action::Count) { continue; }
        if (action == Action::Menu && modifying) { action = Action::Exit; }
        live.set(b);
        modifiedPress.set(b, modifying);
        pressedAction[b] = action;
        pressedAt[b] = nowMs;
        nextRepeat[b] = action == Action::Exit ? 0 : nowMs + REPEAT_DELAY_MS;
        out.push_back({ action, Phase::Press, modifying, 0 });
    }
}

Opt<uint64_t> InputMapper::nextDeadlineMs() const {
    Opt<uint64_t> next;
    auto take = [&](uint64_t t) {
        if (!next || t < *next) { next = t; }
    };
    for (int b = 0; b < BUTTON_COUNT; b++) {
        if (live[b] && nextRepeat[b]) { take(nextRepeat[b]); }
    }
    if (combo && !comboFired) { take(comboTick); }
    return next;
}

float InputMapper::resetProgress(uint64_t nowMs) const {
    if (!combo || comboFired || nowMs < comboStart + RESET_VISIBLE_MS) { return 0.0f; }
    return std::min(1.0f, (float)(nowMs - comboStart) / (float)RESET_MS);
}

}
