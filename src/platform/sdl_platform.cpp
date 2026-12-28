#include "platform/platform.h"
#include "platform/input.h"
#include "platform/input_script.h"
#include "platform/sdl_sink.h"

#include <SDL.h>
#include <GLES3/gl3.h>

#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl2.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include <linux/input.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <fcntl.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>

// O laco dorme em poll() e nao em SDL_WaitEventTimeout: com um gamepad aberto
// o SDL2 espera em passos de 1 ms. Acordam o poll: wake(), sinais e os evdev
// do gamepad. Eventos do compositor sao vistos a cada fatia.

namespace radiolog {

namespace {

constexpr int IDLE_SLICE_MS = 100;  // com evdev do gamepad
constexpr int BLIND_SLICE_MS = 20;  // sem evdev (PC, offscreen)
constexpr int STICK_TICK_MS = 33;

volatile sig_atomic_t signalled = 0;
int signalFd = -1;

void onSignal(int) {
    int saved = errno;
    signalled = 1;
    uint64_t one = 1;
    if (signalFd >= 0) {
        ssize_t ignored = write(signalFd, &one, sizeof(one));
        (void)ignored;
    }
    errno = saved;
}

uint64_t clockMs(clockid_t id) {
    timespec t{};
    clock_gettime(id, &t);
    return (uint64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
uint64_t monotonicMs() { return clockMs(CLOCK_MONOTONIC); }
int64_t suspendedMs() { return (int64_t)clockMs(CLOCK_BOOTTIME) - (int64_t)monotonicMs(); }

std::string readSmall(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    std::string text;
    char c;
    while (text.size() < 4096 && file.get(c)) { text += c ? c : ' '; }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\n')) { text.pop_back(); }
    return text;
}

bool isGamepadNode(int fd) {
    unsigned char bits[(KEY_MAX + 8) / 8] = {};
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(bits)), bits) < 0) { return false; }
    auto has = [&](int code) { return (bits[code / 8] >> (code % 8)) & 1; };
    for (int code = BTN_JOYSTICK; code < BTN_DIGI; code++) {
        if (has(code)) { return true; }
    }
    return has(BTN_DPAD_UP);
}

Button controllerButton(int id, bool swapFaces) {
    if (swapFaces) {
        switch (id) {
            case SDL_CONTROLLER_BUTTON_A: return Button::B;
            case SDL_CONTROLLER_BUTTON_B: return Button::A;
            case SDL_CONTROLLER_BUTTON_X: return Button::Y;
            case SDL_CONTROLLER_BUTTON_Y: return Button::X;
            default: break;
        }
    }
    switch (id) {
        case SDL_CONTROLLER_BUTTON_A: return Button::A;
        case SDL_CONTROLLER_BUTTON_B: return Button::B;
        case SDL_CONTROLLER_BUTTON_X: return Button::X;
        case SDL_CONTROLLER_BUTTON_Y: return Button::Y;
        case SDL_CONTROLLER_BUTTON_BACK: return Button::Select;
        case SDL_CONTROLLER_BUTTON_START: return Button::Start;
        case SDL_CONTROLLER_BUTTON_LEFTSTICK: return Button::L3;
        case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return Button::R3;
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return Button::L1;
        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return Button::R1;
        case SDL_CONTROLLER_BUTTON_DPAD_UP: return Button::Up;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return Button::Down;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return Button::Left;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return Button::Right;
        default: return Button::None;
    }
}

// Joystick sem mapeamento de GameController: ordem dos gamepads embutidos do
// ROCKNIX (a do H700).
Button joystickButton(int index) {
    static const Button table[] = { Button::B, Button::A, Button::Y, Button::X, Button::L1,
        Button::R1, Button::L2, Button::R2, Button::Select, Button::Start, Button::None,
        Button::L3, Button::R3, Button::Up, Button::Down, Button::Left, Button::Right };
    return index >= 0 && index < (int)(sizeof(table) / sizeof(table[0])) ? table[index] : Button::None;
}

// Teclado: desenvolvimento no PC e gptokeyb.
Button keyButton(SDL_Keycode key) {
    switch (key) {
        case SDLK_UP: return Button::Up;
        case SDLK_DOWN: return Button::Down;
        case SDLK_LEFT: return Button::Left;
        case SDLK_RIGHT: return Button::Right;
        case SDLK_RETURN: return Button::A;
        case SDLK_BACKSPACE:
        case SDLK_ESCAPE: return Button::B;
        case SDLK_x: return Button::X;
        case SDLK_y: return Button::Y;
        case SDLK_TAB: return Button::Select;
        case SDLK_SPACE: return Button::Start;
        case SDLK_q: return Button::L1;
        case SDLK_e: return Button::R1;
        case SDLK_1: return Button::L2;
        case SDLK_3: return Button::R2;
        default: return Button::None;
    }
}

void setButton(ButtonSet& set, Button b, bool down) {
    if (b != Button::None) { set.set((size_t)b, down); }
}

struct Pad {
    SDL_GameController* controller = nullptr;
    SDL_Joystick* joystick = nullptr;
    bool swapFaces = false;     // ver facesByPosition (platform/input.h)
    ButtonSet buttons, hat;
    float axes[4] = {};
};

class SdlPlatform : public IPlatform {
public:
    SdlPlatform() : wakeFd(eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC)) {}

    ~SdlPlatform() override {
        closeNodes();
        for (auto& entry : pads) { closePad(entry.second); }
        if (imgui) {
            ImGui_ImplOpenGL3_Shutdown();
            ImGui_ImplSDL2_Shutdown();
            ImGui::DestroyContext();
        }
        if (context) { SDL_GL_DeleteContext(context); }
        if (window) { SDL_DestroyWindow(window); }
        SDL_Quit();
        if (signalFd == wakeFd) { signalFd = -1; }
        if (wakeFd >= 0) { ::close(wakeFd); }
    }

    Status open(const WindowOptions& options) override {
        SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
        SDL_SetHint("SDL_APP_NAME", "RadioLog");
        SDL_SetHint("SDL_AUDIO_DEVICE_APP_NAME", "RadioLog");
        SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1"); // nao impedir o repouso
        SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
        // Sem isto o gamepad emudece se o compositor nao der foco de teclado.
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
        setenv("SDL_VIDEO_WAYLAND_WMCLASS", "radiolog", 0);
        if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
            return failure("Não foi possível iniciar o vídeo");
        }
        if (const char* db = std::getenv("SDL_GAMECONTROLLERCONFIG_FILE")) {
            SDL_GameControllerAddMappingsFromFile(db);
        }

        signalFd = wakeFd;
        struct sigaction action{};
        action.sa_handler = onSignal;
        sigemptyset(&action.sa_mask);
        for (int number : { SIGINT, SIGTERM, SIGHUP, SIGQUIT }) { sigaction(number, &action, nullptr); }

        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
        bool windowed = options.width > 0 && options.height > 0;
        window = SDL_CreateWindow("RadioLog", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
            windowed ? options.width : 640, windowed ? options.height : 480,
            SDL_WINDOW_OPENGL | (windowed ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP));
        if (!window) { return failure("Não foi possível abrir a janela"); }
        context = SDL_GL_CreateContext(window);
        if (!context) { return failure("OpenGL ES 3 indisponível"); }
        SDL_GL_SetSwapInterval(1);
        SDL_ShowCursor(SDL_DISABLE);
        // No Wayland a janela so e mapeada (e ganha tamanho) com um quadro.
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        SDL_GL_SwapWindow(window);

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        ImGui_ImplSDL2_InitForOpenGL(window, context);
        ImGui_ImplSDL2_SetGamepadMode(ImGui_ImplSDL2_GamepadMode_Manual, nullptr, 0);
        ImGui_ImplOpenGL3_Init("#version 300 es");
        imgui = true;

        std::string text = options.script;
        if (text.empty()) {
            if (const char* env = std::getenv("RADIOLOG_SCRIPT")) { text = env; }
        }
        std::vector<std::string> errors;
        script = parseScript(text, &errors);
        for (const std::string& e : errors) { std::fprintf(stderr, "roteiro: entrada ignorada: %s\n", e.c_str()); }

        openedMs = monotonicMs();
        suspended = suspendedMs();
        openNodes();
        std::fprintf(stderr, "video: %s, GL: %s, evdev de gamepad: %d\n", SDL_GetCurrentVideoDriver(),
            (const char*)glGetString(GL_RENDERER), (int)nodes.size());
        return Status::success();
    }

    PumpResult pump(int timeoutMs) override {
        PumpResult result;
        const uint64_t entry = monotonicMs();
        uint64_t deadline = timeoutMs < 0 ? UINT64_MAX : entry + (uint64_t)timeoutMs;
        if (axesActive()) { deadline = std::min(deadline, entry + STICK_TICK_MS); }
        const bool wasVisible = visible(), wasActive = axesActive();
        const ButtonSet buttonsBefore = current;
        actions.clear();
        resized = false;

        for (;;) {
            SDL_Event event;
            while (SDL_PollEvent(&event)) { handle(event); }
            if (rescan) {
                rescan = false;
                closeNodes();
                openNodes();
            }
            uint64_t now = monotonicMs();
            int64_t offset = suspendedMs();
            if (offset - suspended > 1000) {
                resync();
                result.resumed = true;
            }
            suspended = offset;
            mapper.update(current, now, actions);
            bool stepped = runScript(now, result);

            uint64_t count = 0;
            if (read(wakeFd, &count, sizeof(count)) == sizeof(count)) { result.woken = true; }
            if (signalled) { quit = true; }
            updateSize();

            if (stepped || quit || resized || result.resumed || result.woken || !actions.empty()
                || current != buttonsBefore || visible() != wasVisible || axesActive() != wasActive
                || now >= deadline) {
                break;
            }
            sleep(now, deadline);
        }

        result.quit = quit;
        result.resized = resized;
        result.visible = visible();
        result.actions = actions;
        result.leftX = axis(0);
        result.leftY = axis(1);
        result.rightX = axis(2);
        result.rightY = axis(3);
        return result;
    }

    void wake() override {
        uint64_t one = 1;
        ssize_t ignored = write(wakeFd, &one, sizeof(one));
        (void)ignored;
    }

    DisplaySize display() const override { return size; }

    void beginFrame() override {
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();
        inFrame = true;
    }

    void endFrame() override {
        ImGui::Render();
        inFrame = false;
        render();
        for (const std::string& path : pendingShots) { report(path, capture(path)); }
        pendingShots.clear();
        SDL_GL_SwapWindow(window);
        frames++;
        // Medicao (docs/benchmarks.md): instante em que o quadro foi entregue.
        static const bool timing = std::getenv("RADIOLOG_TIMING") != nullptr;
        if (timing) {
            timespec t{};
            clock_gettime(CLOCK_MONOTONIC, &t);
            std::fprintf(stderr, "t frame %.4f\n", t.tv_sec + t.tv_nsec / 1e9);
        }
    }

    Status screenshot(const std::string& pngPath) override {
        if (!imgui) { return Status::failure("Janela não aberta."); }
        // No meio do quadro: captura em endFrame(), antes do swap.
        if (inFrame) {
            pendingShots.push_back(pngPath);
            return Status::success();
        }
        ImDrawData* data = ImGui::GetDrawData();
        if (!frames || !data || !data->Valid) { return Status::failure("Nenhum quadro para capturar."); }
        render();                   // redesenha o ultimo quadro, sem swap
        return capture(pngPath);
    }

    void setControls(const ControlConfig& value) override {
        controls = value;
        mapper.setConfig(value);
    }

    ButtonSet physicalButtons() const override { return current; }

    std::string deviceTree() const override {
        std::string model = readSmall("/proc/device-tree/model");
        std::string compatible = readSmall("/proc/device-tree/compatible");
        return model.empty() ? compatible : model + " " + compatible;
    }

    Opt<int> batteryPercent() const override {
        uint64_t now = monotonicMs();
        if (batteryReadMs && now - batteryReadMs < 30000) { return battery; }
        batteryReadMs = now;
        battery.reset();
        std::error_code error;
        std::filesystem::directory_iterator it("/sys/class/power_supply", error), end;
        for (; !error && it != end; it.increment(error)) {
            std::string dir = it->path().string();
            // Escopo "Device" e bateria de periferico.
            if (readSmall(dir + "/type") != "Battery" || readSmall(dir + "/scope") == "Device") { continue; }
            std::string text = readSmall(dir + "/capacity");
            char* parsed = nullptr;
            long percent = std::strtol(text.c_str(), &parsed, 10);
            if (parsed == text.c_str()) { continue; }
            battery = (int)std::clamp(percent, 0L, 100L);
            break;
        }
        return battery;
    }

    std::unique_ptr<IAudioSink> createSink() override {
        // Iniciado aqui, na thread principal; open() pode vir de outra.
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) { std::fprintf(stderr, "audio: %s\n", SDL_GetError()); }
        return std::make_unique<SdlSink>();
    }

private:
    static Status failure(const char* what) {
        return Status::failure(std::string(what) + ": " + SDL_GetError());
    }

    bool visible() const { return !hidden && !unfocused; }

    float axis(int i) const {
        float value = 0.0f;
        if (unfocused) { return value; }
        for (const auto& entry : pads) {
            if (std::fabs(entry.second.axes[i]) > std::fabs(value)) { value = entry.second.axes[i]; }
        }
        return filterAxis(value);
    }

    bool axesActive() const {
        for (int i = 0; i < 4; i++) {
            if (axis(i) != 0.0f) { return true; }
        }
        return false;
    }

    void apply() {
        ButtonSet next = scripted;
        if (!unfocused) {
            next |= keyboard;
            for (const auto& entry : pads) { next |= entry.second.buttons | entry.second.hat; }
        }
        if (next == current) { return; }
        current = next;
        // Uma atualizacao por mudanca: um toque curto nao se perde no lote.
        mapper.update(current, monotonicMs(), actions);
    }

    // Depois de suspensao ou perda de foco: rele o estado e deixa inerte o
    // que estiver preso.
    void resync() {
        SDL_GameControllerUpdate();
        keyboard.reset();
        for (auto& entry : pads) {
            Pad& pad = entry.second;
            if (!pad.controller) {
                pad.buttons.reset();
                pad.hat.reset();
                continue;
            }
            for (int i = 0; i < SDL_CONTROLLER_BUTTON_MAX; i++) {
                setButton(pad.buttons, controllerButton(i, pad.swapFaces),
                    SDL_GameControllerGetButton(pad.controller, (SDL_GameControllerButton)i));
            }
        }
        std::vector<ActionEvent> ignored;
        current = scripted;
        if (!unfocused) {
            for (const auto& entry : pads) { current |= entry.second.buttons | entry.second.hat; }
        }
        mapper.update(current, monotonicMs(), ignored);
        mapper.reset();
    }

    void addPad(int index) {
        SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(index);
        if (id < 0 || pads.count(id)) { return; }
        Pad pad;
        if (SDL_IsGameController(index)) {
            pad.controller = SDL_GameControllerOpen(index);
            if (!pad.controller) { return; }
            pad.swapFaces = facesByPosition(detectProfile(deviceTree()), SDL_JoystickGetDeviceVendor(index));
        }
        else {
            pad.joystick = SDL_JoystickOpen(index);
            if (!pad.joystick) { return; }
        }
        std::fprintf(stderr, "controle: %s (%s%s)\n", SDL_JoystickNameForIndex(index),
            pad.controller ? "GameController" : "joystick", pad.swapFaces ? ", letras pela posicao" : "");
        pads[id] = pad;
    }

    static void closePad(Pad& pad) {
        if (pad.controller) { SDL_GameControllerClose(pad.controller); }
        if (pad.joystick) { SDL_JoystickClose(pad.joystick); }
    }

    Pad* findPad(SDL_JoystickID id, bool controller) {
        auto it = pads.find(id);
        if (it == pads.end() || (it->second.controller != nullptr) != controller) { return nullptr; }
        return &it->second;
    }

    void handle(const SDL_Event& event) {
        switch (event.type) {
            case SDL_QUIT:
                quit = true;
                break;
            case SDL_WINDOWEVENT:
                switch (event.window.event) {
                    case SDL_WINDOWEVENT_MINIMIZED:
                    case SDL_WINDOWEVENT_HIDDEN:
                        hidden = true;
                        break;
                    case SDL_WINDOWEVENT_SHOWN:
                    case SDL_WINDOWEVENT_RESTORED:
                    case SDL_WINDOWEVENT_EXPOSED:
                        hidden = false;
                        resized = true; // pede redesenho
                        break;
                    case SDL_WINDOWEVENT_SIZE_CHANGED:
                        resized = true;
                        break;
                    case SDL_WINDOWEVENT_FOCUS_LOST:
                        unfocused = true;
                        resync();
                        break;
                    case SDL_WINDOWEVENT_FOCUS_GAINED:
                        if (unfocused) {
                            unfocused = false;
                            resync();
                            resized = true;
                        }
                        break;
                }
                break;
            case SDL_JOYDEVICEADDED:
                addPad(event.jdevice.which);
                rescan = true;
                break;
            case SDL_JOYDEVICEREMOVED: {
                auto it = pads.find(event.jdevice.which);
                if (it != pads.end()) {
                    closePad(it->second);
                    pads.erase(it);
                    apply();
                }
                rescan = true;
                break;
            }
            case SDL_CONTROLLERBUTTONDOWN:
            case SDL_CONTROLLERBUTTONUP:
                if (Pad* pad = findPad(event.cbutton.which, true)) {
                    setButton(pad->buttons, controllerButton(event.cbutton.button, pad->swapFaces),
                        event.type == SDL_CONTROLLERBUTTONDOWN);
                    apply();
                }
                break;
            case SDL_CONTROLLERAXISMOTION:
                if (Pad* pad = findPad(event.caxis.which, true)) {
                    float value = event.caxis.value / 32767.0f;
                    int a = event.caxis.axis;
                    if (a == SDL_CONTROLLER_AXIS_TRIGGERLEFT || a == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) {
                        Button b = a == SDL_CONTROLLER_AXIS_TRIGGERLEFT ? Button::L2 : Button::R2;
                        setButton(pad->buttons, b, triggerDown(value, pad->buttons[(size_t)b]));
                        apply();
                    }
                    else if (a >= 0 && a < 4) {
                        pad->axes[a] = value; // LEFTX, LEFTY, RIGHTX, RIGHTY
                    }
                }
                break;
            case SDL_JOYBUTTONDOWN:
            case SDL_JOYBUTTONUP:
                if (Pad* pad = findPad(event.jbutton.which, false)) {
                    setButton(pad->buttons, joystickButton(event.jbutton.button),
                        event.type == SDL_JOYBUTTONDOWN);
                    apply();
                }
                break;
            case SDL_JOYHATMOTION:
                if (Pad* pad = findPad(event.jhat.which, false)) {
                    setButton(pad->hat, Button::Up, event.jhat.value & SDL_HAT_UP);
                    setButton(pad->hat, Button::Down, event.jhat.value & SDL_HAT_DOWN);
                    setButton(pad->hat, Button::Left, event.jhat.value & SDL_HAT_LEFT);
                    setButton(pad->hat, Button::Right, event.jhat.value & SDL_HAT_RIGHT);
                    apply();
                }
                break;
            case SDL_JOYAXISMOTION:
                if (Pad* pad = findPad(event.jaxis.which, false)) {
                    if (event.jaxis.axis < 4) { pad->axes[event.jaxis.axis] = event.jaxis.value / 32767.0f; }
                }
                break;
            case SDL_KEYDOWN:
            case SDL_KEYUP:
                if (!event.key.repeat) {
                    setButton(keyboard, keyButton(event.key.keysym.sym), event.type == SDL_KEYDOWN);
                    apply();
                }
                break;
        }
    }

    // Um passo por chamada de pump, para a UI reagir e desenhar entre eles.
    bool runScript(uint64_t now, PumpResult& result) {
        if (nextStep >= script.size()) { return false; }
        const ScriptStep& step = script[nextStep];
        if (now - openedMs < step.atMs) { return false; }
        if (step.kind == ScriptStep::Kind::Shot && !frames) { return false; }
        nextStep++;
        switch (step.kind) {
            case ScriptStep::Kind::Down: {
                Button b = step.button != Button::None ? step.button : buttonFor(controls, step.action);
                pressed[step.press] = b;
                setButton(scripted, b, true);
                apply();
                break;
            }
            case ScriptStep::Kind::Up:
                setButton(scripted, pressed[step.press], false);
                apply();
                break;
            case ScriptStep::Kind::Shot:
                report(step.path, screenshot(step.path));
                break;
            case ScriptStep::Kind::Resume:
                resync();
                result.resumed = true;
                break;
            case ScriptStep::Kind::Quit:
                quit = true;
                break;
        }
        return true;
    }

    void sleep(uint64_t now, uint64_t deadline) {
        uint64_t wait = nodes.empty() ? BLIND_SLICE_MS : IDLE_SLICE_MS;
        auto until = [&](uint64_t when) { wait = std::min(wait, when > now ? when - now : 1); };
        until(deadline);
        if (auto next = mapper.nextDeadlineMs()) { until(*next); }
        if (nextStep < script.size() && (script[nextStep].kind != ScriptStep::Kind::Shot || frames)) {
            until(openedMs + script[nextStep].atMs);
        }
        std::vector<pollfd> fds = { { wakeFd, POLLIN, 0 } };
        for (int fd : nodes) { fds.push_back({ fd, POLLIN, 0 }); }
        if (poll(fds.data(), fds.size(), (int)wait) <= 0) { return; }
        // Os evdev so acordam; quem interpreta e o SDL, com o proprio descritor.
        for (size_t i = 1; i < fds.size(); i++) {
            if (fds[i].revents & (POLLERR | POLLHUP | POLLNVAL)) { rescan = true; }
            if (fds[i].revents & POLLIN) {
                input_event buffer[64];
                while (read(fds[i].fd, buffer, sizeof(buffer)) > 0) {}
            }
        }
    }

    void openNodes() {
        for (int i = 0; i < 32; i++) {
            std::string path = "/dev/input/event" + std::to_string(i);
            int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
            if (fd < 0) { continue; }
            if (isGamepadNode(fd)) { nodes.push_back(fd); }
            else { ::close(fd); }
        }
    }

    void closeNodes() {
        for (int fd : nodes) { ::close(fd); }
        nodes.clear();
    }

    void updateSize() {
        int width = 0, height = 0;
        SDL_GL_GetDrawableSize(window, &width, &height);
        if (width <= 1 || height <= 1) { width = height = 0; }
        if (width != size.width || height != size.height) {
            size = { width, height };
            resized = true;
        }
    }

    void render() {
        glViewport(0, 0, std::max(size.width, 1), std::max(size.height, 1));
        glDisable(GL_SCISSOR_TEST);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    }

    Status capture(const std::string& path) {
        const int width = size.width, height = size.height;
        if (!width) { return Status::failure("Tamanho da tela ainda desconhecido."); }
        std::vector<unsigned char> rgba((size_t)width * height * 4), rgb((size_t)width * height * 3);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
        for (size_t i = 0, n = (size_t)width * height; i < n; i++) {
            std::memcpy(&rgb[i * 3], &rgba[i * 4], 3);
        }
        stbi_flip_vertically_on_write(1);
        bool bmp = path.size() > 4 && SDL_strcasecmp(path.c_str() + path.size() - 4, ".bmp") == 0;
        int ok = bmp ? stbi_write_bmp(path.c_str(), width, height, 3, rgb.data())
                     : stbi_write_png(path.c_str(), width, height, 3, rgb.data(), width * 3);
        return ok ? Status::success() : Status::failure("Não foi possível gravar a captura: " + path);
    }

    static void report(const std::string& path, const Status& status) {
        std::fprintf(stderr, "captura %s: %s\n", path.c_str(), status ? "ok" : status.message.c_str());
    }

    const int wakeFd;
    SDL_Window* window = nullptr;
    SDL_GLContext context = nullptr;
    bool imgui = false, inFrame = false, quit = false, resized = false, rescan = false;
    bool hidden = false, unfocused = false;
    uint64_t frames = 0, openedMs = 0;
    int64_t suspended = 0;
    DisplaySize size;
    std::vector<std::string> pendingShots;

    std::map<SDL_JoystickID, Pad> pads;
    std::vector<int> nodes;
    ButtonSet current, keyboard, scripted;
    ControlConfig controls;
    InputMapper mapper;
    std::vector<ActionEvent> actions;

    std::vector<ScriptStep> script;
    size_t nextStep = 0;
    std::map<int, Button> pressed;

    mutable Opt<int> battery;
    mutable uint64_t batteryReadMs = 0;
};

}

std::unique_ptr<IPlatform> createSdlPlatform() { return std::make_unique<SdlPlatform>(); }

}
