#include "platform/input_script.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>

namespace radiolog {

namespace {

constexpr uint64_t DEFAULT_HOLD_MS = 100, COMBO_GAP_MS = 30;

bool parseSeconds(const std::string& text, uint64_t& ms) {
    // Sem strtod: nao depender do locale.
    uint64_t whole = 0, fraction = 0, scale = 100;
    size_t i = 0;
    bool digits = false;
    for (; i < text.size() && std::isdigit((unsigned char)text[i]) && whole < 1000000; i++) {
        whole = whole * 10 + (text[i] - '0');
        digits = true;
    }
    if (i < text.size() && text[i] == '.') {
        for (i++; i < text.size() && std::isdigit((unsigned char)text[i]); i++) {
            fraction += (text[i] - '0') * scale;
            scale /= 10;
            digits = true;
        }
    }
    ms = whole * 1000 + fraction;
    return digits && i == text.size();
}

bool parseKey(const std::string& name, Button& button, Action& action) {
    static const std::pair<const char*, Button> buttons[] = {
        { "a", Button::A }, { "b", Button::B }, { "x", Button::X }, { "y", Button::Y },
        { "l1", Button::L1 }, { "r1", Button::R1 }, { "l2", Button::L2 }, { "r2", Button::R2 },
        { "select", Button::Select }, { "start", Button::Start }, { "l3", Button::L3 },
        { "r3", Button::R3 }, { "up", Button::Up }, { "down", Button::Down },
        { "left", Button::Left }, { "right", Button::Right } };
    static const std::pair<const char*, Action> actions[] = {
        { "confirm", Action::Confirm }, { "back", Action::Back }, { "filter", Action::Filter },
        { "annotate", Action::Annotate }, { "menu", Action::Menu },
        { "alternate", Action::Alternate }, { "previous", Action::Previous },
        { "next", Action::Next }, { "sectionPrevious", Action::SectionPrevious },
        { "sectionNext", Action::SectionNext } };
    for (const auto& entry : buttons) {
        if (name == entry.first) {
            button = entry.second;
            return true;
        }
    }
    for (const auto& entry : actions) {
        if (name == entry.first) {
            action = entry.second;
            return true;
        }
    }
    return false;
}

std::string trim(const std::string& text) {
    size_t a = text.find_first_not_of(" \t\r\n");
    size_t b = text.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : text.substr(a, b - a + 1);
}

std::vector<std::string> split(const std::string& text, char separator) {
    std::vector<std::string> parts;
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find(separator, start);
        if (end == std::string::npos) { end = text.size(); }
        parts.push_back(trim(text.substr(start, end - start)));
        start = end + 1;
    }
    return parts;
}

}

std::vector<ScriptStep> parseScript(const std::string& text, std::vector<std::string>* errors) {
    std::vector<ScriptStep> steps;
    int presses = 0;
    for (const std::string& entry : split(text, ';')) {
        if (entry.empty()) { continue; }
        auto fail = [&]() {
            if (errors) { errors->push_back(entry); }
        };
        size_t colon = entry.find(':');
        ScriptStep step;
        if (colon == std::string::npos || !parseSeconds(trim(entry.substr(0, colon)), step.atMs)) {
            fail();
            continue;
        }
        std::string command = trim(entry.substr(colon + 1));
        if (command == "quit" || command == "resume") {
            step.kind = command == "quit" ? ScriptStep::Kind::Quit : ScriptStep::Kind::Resume;
            steps.push_back(step);
            continue;
        }
        if (command.rfind("shot=", 0) == 0 && command.size() > 5) {
            step.kind = ScriptStep::Kind::Shot;
            step.path = command.substr(5);
            steps.push_back(step);
            continue;
        }
        uint64_t hold = DEFAULT_HOLD_MS;
        size_t sign = command.find('@');
        if (sign != std::string::npos) {
            if (!parseSeconds(command.substr(sign + 1), hold)) {
                fail();
                continue;
            }
            command.erase(sign);
        }
        std::vector<ScriptStep> keys;
        for (const std::string& name : split(command, '+')) {
            ScriptStep key;
            key.kind = ScriptStep::Kind::Down;
            if (!parseKey(name, key.button, key.action)) {
                keys.clear();
                break;
            }
            keys.push_back(key);
        }
        if (keys.empty()) {
            fail();
            continue;
        }
        // Aperta em ordem (o modificador primeiro) e solta na ordem inversa.
        for (size_t i = 0; i < keys.size(); i++) {
            keys[i].press = ++presses;
            keys[i].atMs = step.atMs + i * COMBO_GAP_MS;
            steps.push_back(keys[i]);
        }
        uint64_t release = step.atMs + (keys.size() - 1) * COMBO_GAP_MS + hold;
        for (size_t i = keys.size(); i-- > 0;) {
            ScriptStep up = keys[i];
            up.kind = ScriptStep::Kind::Up;
            up.atMs = release + (keys.size() - 1 - i) * COMBO_GAP_MS;
            steps.push_back(up);
        }
    }
    std::stable_sort(steps.begin(), steps.end(),
        [](const ScriptStep& a, const ScriptStep& b) { return a.atMs < b.atMs; });
    return steps;
}

float filterAxis(float value, float deadzone) {
    float magnitude = std::fabs(value);
    if (!(magnitude > deadzone)) { return 0.0f; }
    float scaled = (magnitude - deadzone) / (1.0f - deadzone);
    return std::copysign(std::min(scaled, 1.0f), value);
}

bool triggerDown(float value, bool wasDown) {
    return wasDown ? value > 0.2f : value > 0.5f;
}

}
