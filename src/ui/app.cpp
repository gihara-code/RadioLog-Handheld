#include "ui/screens/shared.h"
#include "ui/app.h"

#include "core/folder_watch.h"
#include "core/sdrpp_folder.h"
#include "core/format.h"
#include "core/seek_limit.h"
#include "ui/fonts_imgui.h"
#include "ui/kit.h"
#include "ui/screens/settings_parts.h"
#include "ui/widgets_frame.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <map>
#include <sys/stat.h>

namespace radiolog {

// Padrao declarado em screen.h.
bool IScreen::wantsRepeat(Action action) const {
    return action == Action::Up || action == Action::Down || action == Action::Left || action == Action::Right
        || action == Action::Previous || action == Action::Next;
}

namespace {

constexpr int64_t FRAME_MS = 66;        // teto de 15 quadros/s fora de entrada
constexpr int64_t ALTERNATE_HINT_MS = 300, RESET_SHOW_MS = 1000, RESET_MS = 3000;

int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct FooterKey {
    enum class Kind { Single, Horizontal, Vertical };
    Kind kind = Kind::Single;
    Button button = Button::None;
};
struct FooterHint {
    std::vector<FooterKey> keys;
    std::string text;
    bool keep = false;                  // nunca omitida (Voltar)
    bool optional = false;              // sai antes das demais
};

class App {
public:
    int run(const AppOptions& options);

    // Usados pelas funcoes de kit.
    ControlConfig controls;
    const DeviceProfile* profile = &deviceProfiles().front();
    kit::Sticks sticks;
    std::string annotationErrorText;
    bool quit = false;

    ScreenId currentScreen() const { return stack.empty() ? ScreenId::Library : stack.back().screen; }
    void requestScan();
    void saveAnnotations();
    void postUrgent(const std::string& key, bool essential, JobQueue::Work work, JobQueue::Done done);
    void forgetItem(const std::string& metadataFile);

private:
    IScreen& screen(ScreenId id);
    IScreen& top() { return overlays.empty() ? screen(currentScreen()) : *overlays.back(); }
    void navigate(const Route& route);
    void back();
    void openOverlay(std::unique_ptr<IScreen> overlay);
    void closeOverlay();
    void closeOverlays();
    void toast(const std::string& text, Tone tone);
    bool handleInput(const ActionEvent& event);
    void queryChanged();
    void saveSettings();
    void dispatch(const ActionEvent& event);
    bool globalCombo(const ActionEvent& event);
    void comboSeek(const ActionEvent& event);
    std::string playingFile() const;
    bool watching() const;
    bool filtersAsSheet() const;
    std::string statusSignature() const;
    std::string clockText() const;
    std::string audioText() const;
    void readStickEvents(int64_t now);
    void draw();
    void drawTopBar(const Rect& bar);
    void drawFooter(const Rect& bar);
    void drawToast(const Rect& bar);
    bool toastHidden();
    void drawResetProgress(float fraction);

    std::unique_ptr<IPlatform> platform;
    AppPaths paths;
    Settings settings;
    std::unique_ptr<SettingsStore> settingsStore;
    std::unique_ptr<Catalog> catalog;
    std::unique_ptr<AnnotationStore> annotations;
    std::unique_ptr<DeletionService> deletion;
    std::unique_ptr<Player> player;
    std::unique_ptr<WaveformCache> waveforms;
    std::unique_ptr<JobQueue> worker, waveJobs;
    std::unique_ptr<AppContext> context;
    FolderWatch folderWatch;

    std::map<ScreenId, std::unique_ptr<IScreen>> screens;
    std::vector<Route> stack;
    std::vector<std::unique_ptr<IScreen>> overlays, graveyard;

    std::string folderOverride, storedFolder, activeFolder;
    std::string openedFolder;           // so na thread principal (partida) e na do worker
    std::atomic<bool> scanActive{ false };
    std::string lastPending;        // ultima exclusao pendente avisada
    std::string detected;
    uint64_t seenCatalog = 0, seenAnnotations = 0, savedAnnotations = 0;

    std::string toastText;
    Tone toastTone = Tone::Ok;
    int64_t toastUntil = 0;
    uint64_t toastSerial = 0;

    bool dirty = true, urgent = true;
    int64_t lastDraw = 0, screenDeadline = 0; // 0 = nenhum
    int64_t alternateSince = 0, comboSince = 0, stickNext = 0;
    bool combosShown = false;
    double comboTarget = 0;
    int64_t comboSeekMs = 0;
    std::string signature;
};

App* instance = nullptr;

IScreen& App::screen(ScreenId id) {
    std::unique_ptr<IScreen>& slot = screens[id];
    if (!slot) {
        AppContext& app = *context;
        switch (id) {
            case ScreenId::Library: slot = createLibraryScreen(app); break;
            case ScreenId::Sessions: slot = createSessionsScreen(app); break;
            case ScreenId::Player: slot = createPlayerScreen(app); break;
            case ScreenId::Details: slot = createDetailsScreen(app); break;
            case ScreenId::Annotations: slot = createAnnotationsScreen(app); break;
            case ScreenId::Filters: slot = createFiltersScreen(app); break;
            case ScreenId::Settings: slot = createSettingsScreen(app); break;
        }
    }
    return *slot;
}

void App::navigate(const Route& wanted) {
    const Route route = wanted;         // pode apontar para dentro da pilha
    closeOverlays();
    toastUntil = 0;                     // o aviso e da tela que ficou para tras
    const bool root = route.screen == ScreenId::Library || route.screen == ScreenId::Sessions;
    const ScreenId previous = currentScreen();
    if (!stack.empty()) { screen(previous).leave(); }
    if (root) {
        stack = { route };
        const bool sessions = route.screen == ScreenId::Sessions;
        if (settings.groupBySession != sessions) {
            settings.groupBySession = sessions;
            saveSettings();
        }
        if (previous != ScreenId::Library && previous != ScreenId::Sessions) { requestScan(); }
    }
    else {
        auto it = std::find_if(stack.begin(), stack.end(), [&](const Route& r) { return r.screen == route.screen; });
        stack.erase(it, stack.end());
        stack.push_back(route);
    }
    screen(route.screen).enter(route);
    dirty = urgent = true;
}

void App::back() {
    if (stack.size() < 2) { return; }
    toastUntil = 0;
    screen(currentScreen()).leave();
    stack.pop_back();
    const Route route = stack.back();
    screen(route.screen).enter(route);
    if (route.screen == ScreenId::Library || route.screen == ScreenId::Sessions) { requestScan(); }
    dirty = urgent = true;
}

void App::openOverlay(std::unique_ptr<IScreen> overlay) {
    if (!overlay) { return; }
    IScreen* opened = overlay.get();
    overlays.push_back(std::move(overlay));
    opened->enter(stack.back());
    dirty = urgent = true;
}

// O overlay pode estar fechando a si mesmo: a destruicao fica para o laco.
void App::closeOverlay() {
    if (overlays.empty()) { return; }
    std::unique_ptr<IScreen> closed = std::move(overlays.back());
    overlays.pop_back();
    closed->leave();
    graveyard.push_back(std::move(closed));
    dirty = urgent = true;
}

void App::closeOverlays() {
    while (!overlays.empty()) { closeOverlay(); }
}

void App::toast(const std::string& text, Tone tone) {
    toastText = text;
    toastTone = tone;
    toastUntil = nowMs() + (tone == Tone::Ok ? 2500 : 5000);
    toastSerial++;
    dirty = true;
}

void App::queryChanged() {
    AppContext& app = *context;
    const int64_t started = nowMs();
    app.view = catalog->snapshot();
    seenCatalog = app.view->generation;
    seenAnnotations = annotations->generation();
    app.results = runQuery(*app.view, *annotations, app.query);
    if (app.query.sort != settings.sort || app.query.descending != settings.sortDescending) {
        settings.sort = app.query.sort;
        settings.sortDescending = app.query.descending;
        saveSettings();
    }
    if (std::getenv("RADIOLOG_TIMING")) {
        std::fprintf(stderr, "t query %lld ms %zu\n", (long long)(nowMs() - started), app.results.size());
    }
    dirty = true;
}

void App::saveSettings() {
    controls = controlsFromJson(settings.controlsJson);
    profile = &effectiveProfile(controls, detected);
    platform->setControls(controls);
    if (settings.recordingsFolder != activeFolder) {
        activeFolder = settings.recordingsFolder;
        folderWatch.watch(activeFolder);
        requestScan();
    }
    Settings copy = settings;
    // A pasta imposta por variavel de ambiente nao vai para o arquivo.
    if (!folderOverride.empty() && copy.recordingsFolder == folderOverride) { copy.recordingsFolder = storedFolder; }
    else { storedFolder = copy.recordingsFolder; }
    auto result = std::make_shared<Status>();
    worker->post("settings", true,
        [this, copy, result](const std::atomic<bool>&) { *result = settingsStore->save(copy); },
        [this, result] {
            if (!*result) { toast("Ajustes não salvos: " + result->message, Tone::Error); }
        });
    dirty = true;
}

void App::requestScan() {
    const std::string folder = settings.recordingsFolder;
    auto recovered = std::make_shared<Status>();
    worker->post("scan", false,
        [this, folder, recovered](const std::atomic<bool>& cancel) {
            scanActive = true;
            platform->wake();
            if (folder != openedFolder) {
                catalog->open(folder);
                openedFolder = folder;
                platform->wake();
            }
            const CatalogPtr before = catalog->snapshot();
            // Sem varredura completa nao se sabe se ha gravacao ativa.
            *recovered = deletion->recover(folder, !before->complete || before->activeRecordingPresent);
            catalog->scan(cancel, [this] { platform->wake(); });
            const CatalogPtr after = catalog->snapshot();
            if (!cancel && after->complete && after->folderAvailable) {
                // Na 1a varredura ainda nao se sabia se havia gravacao ativa:
                // agora as linhas pendentes do indice podem sair.
                if (!before->complete && !after->activeRecordingPresent) { *recovered = deletion->recover(folder, false); }
                std::vector<std::string> ids;
                ids.reserve(after->items.size());
                for (const RecordingSummary& item : after->items) {
                    if (!item.recordingId.empty()) { ids.push_back(item.recordingId); }
                }
                annotations->reattach(ids);
                if (annotations->dirty()) { (void)annotations->flush(); }
            }
            scanActive = false;
        },
        [this, recovered] {
            // Pendencia antiga nao repete o aviso a cada varredura.
            if (!*recovered && recovered->message != lastPending) { toast(recovered->message, Tone::Error); }
            lastPending = recovered->message;
            const CatalogPtr now = catalog->snapshot();
            if (std::getenv("RADIOLOG_TIMING")) {
                std::fprintf(stderr, "t scan %.4f %zu\n", nowMs() / 1000.0, now->items.size());
            }
        });
}

void App::postUrgent(const std::string& key, bool essential, JobQueue::Work work, JobQueue::Done done) {
    const bool busy = worker->busy();
    if (busy) { worker->cancel("scan"); }
    worker->post(key, essential, std::move(work), std::move(done));
    if (busy) { requestScan(); }
}

void App::saveAnnotations() {
    savedAnnotations = annotations->generation();
    auto result = std::make_shared<Status>();
    postUrgent("annotations", true,
        [this, result](const std::atomic<bool>&) { *result = annotations->flush(); },
        [this, result] {
            annotationErrorText = *result ? std::string() : result->message;
            if (!*result) { toast("Anotação não salva: " + result->message, Tone::Error); }
            dirty = true;
        });
}

void App::forgetItem(const std::string& metadataFile) {
    bool changed = false;
    while (stack.size() > 1 && stack.back().metadataFile == metadataFile) {
        screen(currentScreen()).leave();
        stack.pop_back();
        changed = true;
    }
    if (changed) {
        const Route route = stack.back();
        screen(route.screen).enter(route);
        dirty = urgent = true;
    }
}

std::string App::playingFile() const {
    const PlayerStatus status = player->status();
    if (status.state == PlayState::Stopped) { return {}; }
    return status.key;
}

bool App::globalCombo(const ActionEvent& event) {
    if (!event.modified) { return false; }
    if (ShellScreen* shell = dynamic_cast<ShellScreen*>(&top())) {
        if (!shell->allowsGlobalCombos()) { return false; }
    }
    const bool press = event.phase == Phase::Press;
    switch (event.action) {
        case Action::Confirm:
            if (press) { player->toggle(); }
            return true;
        case Action::Left:
        case Action::Right:
            if (event.phase != Phase::Release) { comboSeek(event); }
            return true;
        case Action::Filter:
            if (press && player->status().state != PlayState::Stopped) {
                Route route;
                route.screen = ScreenId::Player;
                route.metadataFile = playingFile();
                if (const RecordingSummary* item = kit::findItem(context->view, route.metadataFile)) {
                    route.sessionId = item->sessionId;
                }
                navigate(route);
            }
            return true;
        default:
            return false;
    }
}

// SELECT + esquerda/direita segurado tem o mesmo limite do Player.
void App::comboSeek(const ActionEvent& event) {
    const double step = event.action == Action::Left ? -settings.seekStepS : settings.seekStepS;
    const PlayerStatus status = player->status();
    const int64_t now = nowMs();
    if (event.phase == Phase::Press) {
        player->seekBy(step);
        comboTarget = std::max(0.0, status.positionS + step);
        if (status.durationS) { comboTarget = std::min(comboTarget, *status.durationS); }
    }
    else {
        comboTarget = heldSeekTarget(comboTarget, step, status.durationS.value_or(0), (now - comboSeekMs) / 1000.0);
        player->seekTo(comboTarget);
    }
    comboSeekMs = now;
}

// Um aperto com efeito encerra o aviso anterior.
void App::dispatch(const ActionEvent& event) {
    const uint64_t before = toastSerial;
    if (handleInput(event) && event.phase == Phase::Press && before == toastSerial) { toastUntil = 0; }
}

bool App::handleInput(const ActionEvent& event) {
    const bool press = event.phase == Phase::Press;
    if (event.action == Action::Exit) {
        if (press) { quit = true; }
        return true;
    }
    if (event.action == Action::ResetControls) {
        settings.controlsJson = controlsToJson(ControlConfig());
        saveSettings();
        toast("Controles restaurados", Tone::Ok);
        return true;
    }
    if (globalCombo(event)) { return true; }
    IScreen& target = top();
    if (event.phase == Phase::Repeat && !target.wantsRepeat(event.action)) { return false; }
    if (target.handle(event)) { return true; }
    if (!press || event.modified) { return false; }
    const ScreenId id = currentScreen();
    switch (event.action) {
        case Action::Back:
            if (!overlays.empty()) { closeOverlay(); }
            else { back(); }
            break;
        case Action::Menu:
            if (!overlays.empty()) { closeOverlay(); }
            else if (id == ScreenId::Filters) { back(); }
            else {
                std::string file = stack.back().metadataFile;
                if (ShellScreen* shell = dynamic_cast<ShellScreen*>(&target)) {
                    if (!shell->menuTarget().empty()) { file = shell->menuTarget(); }
                }
                openOverlay(createMainMenu(*context, file));
            }
            break;
        case Action::Alternate:
            if (overlays.empty() && (id == ScreenId::Library || id == ScreenId::Sessions)) {
                Route route;
                route.screen = id == ScreenId::Library ? ScreenId::Sessions : ScreenId::Library;
                navigate(route);
            }
            break;
        default:
            return false;
    }
    return true;
}

bool App::watching() const {
    const ScreenId id = currentScreen();
    return id == ScreenId::Library || id == ScreenId::Sessions || id == ScreenId::Filters;
}

bool App::filtersAsSheet() const {
    return currentScreen() == ScreenId::Filters && context->layout.profile != UiProfile::Compact && stack.size() > 1;
}

std::string App::clockText() const {
    const std::time_t t = std::time(nullptr);
    std::tm parts{};
    localtime_r(&t, &parts);
    char buffer[8];
    std::snprintf(buffer, sizeof(buffer), "%02d:%02d", parts.tm_hour, parts.tm_min);
    return buffer;
}

std::string App::audioText() const {
    const PlayerStatus status = player->status();
    if (status.state != PlayState::Playing && status.state != PlayState::Paused) { return {}; }
    return formatDuration(std::floor(status.positionS));
}

// O que muda na tela sem entrada do usuario e sem trabalho de fundo.
std::string App::statusSignature() const {
    const PlayerStatus status = player->status();
    const Opt<int> battery = platform->batteryPercent();
    return audioText() + "|" + std::to_string((int)status.state) + "|" + std::to_string(status.index) + "|"
        + std::to_string(status.speed) + "|" + status.error + "|" + clockText() + "|"
        + (battery ? std::to_string(*battery) : "") + "|" + (scanActive ? "s" : "");
}

void App::readStickEvents(int64_t now) {
    const float x = currentScreen() == ScreenId::Player && overlays.empty() ? sticks.leftX : 0.0f;
    const float y = sticks.leftY;
    const float value = std::fabs(y) >= std::fabs(x) ? y : x;
    if (value == 0.0f) {
        stickNext = 0;
        return;
    }
    if (now < stickNext) { return; }
    ActionEvent event{ std::fabs(y) >= std::fabs(x) ? (y < 0 ? Action::Up : Action::Down)
                                                    : (x < 0 ? Action::Left : Action::Right) };
    // O primeiro passo e um aperto; os seguintes param no fim da lista.
    event.phase = stickNext ? Phase::Repeat : Phase::Press;
    stickNext = now + (stickNext ? (int64_t)(220 - 170 * std::min(1.0f, std::fabs(value))) : 250);
    dispatch(event);
    dirty = urgent = true;
}

void App::drawTopBar(const Rect& bar) {
    const theme::Metrics& m = kit::metrics();
    widgets::fill(bar, theme::BG_BAR);
    widgets::fill({ bar.x, bar.y + bar.h - 1, bar.w, 1 }, theme::LINE);

    // Direita, por prioridade: indexacao, audio, bateria, relogio.
    struct Item {
        int kind;
        std::string text;
        float width;
    };
    const float iconSize = std::floor(m.font[(int)theme::Font::Meta] * 0.7f);
    std::vector<Item> items;
    const ScreenId id = currentScreen();
    float room = bar.w * (id == ScreenId::Library || id == ScreenId::Sessions ? 0.45f : 0.4f);
    auto add = [&](int kind, const std::string& value, bool icon) {
        const float width = (value.empty() ? 0 : widgets::textWidth(theme::Font::Meta, value))
            + (icon ? iconSize + (value.empty() ? 0 : m.space[1]) : 0);
        if (width + m.gap > room) { return; }
        room -= width + m.gap;
        items.push_back({ kind, value, width });
    };
    if (scanActive) {
        const CatalogPtr view = context->view;
        add(0, view && !view->complete ? "Indexando \xC2\xB7 " + screens::countText(view->items.size()) : "",
            !view || view->complete);
    }
    // No Player a posicao ja esta na tela.
    const std::string audio = id == ScreenId::Player ? std::string() : audioText();
    if (!audio.empty()) { add(1, audio, true); }
    if (const Opt<int> battery = platform->batteryPercent()) { add(2, std::to_string(*battery) + "%", false); }
    add(3, clockText(), false);

    float x = bar.x + bar.w - m.margin;
    for (size_t i = items.size(); i-- > 0;) {
        const Item& item = items[i];
        x -= item.width;
        float textX = x;
        const Rect icon{ x, bar.y + (bar.h - iconSize) / 2, iconSize, iconSize };
        if (item.kind == 0 && item.text.empty()) {
            kit::stroke(icon, theme::WAVE_IDLE, iconSize / 2, 2.0f);
            widgets::fill({ icon.x + icon.w / 2, icon.y, icon.w / 2, icon.h / 2 }, theme::BG_BAR);
            kit::triangle({ icon.x + icon.w * 0.55f, icon.y - 1, icon.w * 0.45f, icon.h * 0.4f }, kit::Dir::Right,
                theme::WAVE_IDLE);
        }
        else if (item.kind == 1) {
            if (player->status().state == PlayState::Playing) { kit::playIcon(icon, theme::ACCENT); }
            else { kit::pauseIcon(icon, theme::ACCENT); }
            textX += iconSize + m.space[1];
        }
        if (!item.text.empty()) {
            widgets::text({ textX, bar.y, item.width + 2, bar.h }, theme::Font::Meta, theme::TEXT_MUTED, item.text);
        }
        x -= m.gap;
    }

    Rect left{ bar.x + m.margin, bar.y, std::max(0.0f, x - bar.x - m.margin), bar.h };
    const bool tabs = id == ScreenId::Library || id == ScreenId::Sessions || filtersAsSheet();
    if (tabs) {
        const ScreenId base = stack.front().screen;
        const char* names[2] = { "Gravações", "Sessões" };
        float tx = left.x;
        for (int i = 0; i < 2; i++) {
            const bool active = (i == 1) == (base == ScreenId::Sessions);
            const float w = widgets::textWidth(theme::Font::Title, names[i]);
            widgets::text({ tx, bar.y, w + 2, bar.h }, theme::Font::Title, active ? theme::TEXT : theme::TEXT_MUTED,
                names[i]);
            if (active) { widgets::fill({ tx, bar.y + bar.h - 3, w, 3 }, theme::ACCENT); }
            tx += w + m.space[3];
        }
        const Button alternate = buttonFor(controls, Action::Alternate);
        if (tx + kit::keyWidth(alternate) <= left.x + left.w) {
            widgets::keyGlyph({ tx, bar.y, kit::keyWidth(alternate), bar.h }, alternate, *profile);
        }
        return;
    }

    std::string title, extra;
    if (ShellScreen* shell = dynamic_cast<ShellScreen*>(&screen(id))) {
        title = shell->title();
        extra = shell->titleExtra();
    }
    if (title.empty()) {
        const RecordingSummary* item = kit::findItem(context->view, stack.back().metadataFile);
        switch (id) {
            case ScreenId::Player: title = "Player"; break;
            case ScreenId::Details: title = item ? kit::itemTitle(*item) : "Detalhes"; break;
            case ScreenId::Annotations:
                title = item ? "Anotações \xC2\xB7 " + kit::itemTitle(*item) : "Anotações";
                break;
            case ScreenId::Filters:
                title = "Filtros";
                if (context->view && extra.empty()) {
                    extra = screens::countText(context->results.size()) + " de " + screens::countText(context->view->items.size());
                }
                break;
            case ScreenId::Settings: title = "Configurações"; break;
            default: break;
        }
    }
    const float extraWidth = extra.empty() ? 0 : widgets::textWidth(theme::Font::Meta, extra) + m.gap;
    const float used = widgets::text({ left.x, left.y, left.w - extraWidth, left.h }, theme::Font::Title, theme::TEXT, title);
    if (!extra.empty()) {
        widgets::text({ left.x + used + m.gap, left.y, extraWidth, left.h }, theme::Font::Meta, theme::TEXT_MUTED, extra);
    }
}

void App::drawFooter(const Rect& bar) {
    const theme::Metrics& m = kit::metrics();
    widgets::fill(bar, theme::BG_BAR);
    widgets::fill({ bar.x, bar.y, bar.w, 1 }, theme::LINE);

    std::vector<FooterHint> hints;
    auto key = [&](Action action) {
        std::vector<FooterKey> keys;
        switch (action) {
            case Action::Left: keys.push_back({ FooterKey::Kind::Horizontal }); break;
            case Action::Up: keys.push_back({ FooterKey::Kind::Vertical }); break;
            case Action::SectionPrevious:
                keys.push_back({ FooterKey::Kind::Single, buttonFor(controls, Action::SectionPrevious) });
                keys.push_back({ FooterKey::Kind::Single, buttonFor(controls, Action::SectionNext) });
                break;
            case Action::Previous:
                keys.push_back({ FooterKey::Kind::Single, buttonFor(controls, Action::Previous) });
                keys.push_back({ FooterKey::Kind::Single, buttonFor(controls, Action::Next) });
                break;
            case Action::Exit:
                keys.push_back({ FooterKey::Kind::Single, buttonFor(controls, Action::Menu) });
                break;
            default: keys.push_back({ FooterKey::Kind::Single, buttonFor(controls, action) }); break;
        }
        return keys;
    };
    auto add = [&](Action action, const std::string& text) {
        hints.push_back({ key(action), text, action == Action::Back });
    };
    if (combosShown) {
        add(Action::Confirm, "Tocar/pausar");
        add(Action::Left, "Buscar");
        add(Action::Filter, "Player");
        if (currentScreen() == ScreenId::Player) { add(Action::Up, "Zoom"); }
        add(Action::Exit, "Sair");
    }
    else {
        for (const Hint& hint : top().hints()) {
            add(hint.action, hint.text);
            hints.back().optional = hint.optional;
        }
    }

    const float gap = kit::profile() == UiProfile::FullHd ? 26 : kit::profile() == UiProfile::Wide ? 18 : 14;
    auto keyWidthOf = [&](const FooterKey& k) {
        return k.kind == FooterKey::Kind::Single ? kit::keyWidth(k.button) : kit::arrowsWidth();
    };
    auto widthOf = [&](const FooterHint& hint) {
        float width = widgets::textWidth(theme::Font::Meta, hint.text);
        for (const FooterKey& k : hint.keys) { width += keyWidthOf(k) + m.space[0]; }
        return width;
    };
    auto total = [&] {
        float width = 0;
        for (const FooterHint& hint : hints) { width += widthOf(hint) + gap; }
        return width - gap;
    };
    const float limit = bar.w - 2 * m.margin;
    while (!hints.empty() && total() > limit) {
        auto extra = std::find_if(hints.begin(), hints.end(), [](const FooterHint& h) { return h.optional; });
        if (extra != hints.end()) {
            hints.erase(extra);
            continue;
        }
        auto it = hints.end();
        while (it != hints.begin() && (it - 1)->keep) { --it; }
        if (it == hints.begin()) { break; }
        hints.erase(it - 1);
    }
    if (hints.empty()) { return; }

    float x = std::floor(bar.x + std::max(m.margin, (bar.w - total()) / 2));
    for (const FooterHint& hint : hints) {
        for (const FooterKey& k : hint.keys) {
            const float w = keyWidthOf(k);
            if (k.kind == FooterKey::Kind::Single) {
                widgets::keyGlyph({ x, bar.y, w, bar.h }, k.button, *profile);
            }
            else { kit::arrowsGlyph({ x, bar.y, w, bar.h }, k.kind == FooterKey::Kind::Horizontal); }
            x += w + m.space[0];
        }
        const float w = widgets::textWidth(theme::Font::Meta, hint.text);
        widgets::text({ x, bar.y, w + 2, bar.h }, theme::Font::Meta, theme::TEXT, hint.text);
        x += w + gap;
    }
}

bool App::toastHidden() {
    const ShellScreen* shell = dynamic_cast<ShellScreen*>(&top());
    return !toastUntil || (shell && shell->hidesToast());
}

// No lugar do rodape: nenhum dado fica coberto.
void App::drawToast(const Rect& bar) {
    const theme::Metrics& m = kit::metrics();
    widgets::fill(bar, theme::BG_RAISED);
    const uint32_t tone = toastTone == Tone::Ok ? theme::ACCENT : toastTone == Tone::Warn ? theme::WARN : theme::BAD;
    widgets::fill({ bar.x, bar.y, 4, bar.h }, tone);
    widgets::fill({ bar.x, bar.y, bar.w, 1 }, tone);
    const Rect inner = kit::inset(bar, m.margin, 0);
    if (widgets::textWidth(theme::Font::Body, toastText) <= inner.w) {
        widgets::text(inner, theme::Font::Body, theme::TEXT, toastText, widgets::Align::Center);
        return;
    }
    // Mensagem longa: corpo menor, em ate duas linhas.
    const std::vector<std::string> lines = kit::wrap(toastText, theme::Font::Meta, inner.w);
    const float height = m.font[(int)theme::Font::Meta];
    const size_t count = std::min<size_t>(2, lines.size());
    float y = inner.y + std::floor((inner.h - count * height) / 2);
    for (size_t i = 0; i < count; i++) {
        std::string line = lines[i];
        if (i + 1 == count && lines.size() > count) { line += " " + lines[i + 1]; }
        widgets::text({ inner.x, y, inner.w, height }, theme::Font::Meta, theme::TEXT, line, widgets::Align::Center);
        y += height;
    }
}

void App::drawResetProgress(float fraction) {
    const theme::Metrics& m = kit::metrics();
    const float line = widgets::lineHeight(theme::Font::Body);
    Rect inner = kit::modal(line * 2 + m.space[2]);
    widgets::text(kit::takeTop(inner, line), theme::Font::Body, theme::TEXT, "Restaurando os controles…",
        widgets::Align::Center);
    kit::takeTop(inner, m.space[2]);
    widgets::progress(kit::takeTop(inner, line), fraction);
}

void App::draw() {
    const DisplaySize size = platform->display();
    AppContext& app = *context;
    app.layout = computeLayout(size, settings);
    const Rect full{ 0, 0, (float)size.width, (float)size.height };
    kit::setFrame(app.layout, full);
    const theme::Metrics& m = *app.layout.metrics;
    const Rect content = app.layout.content;

    platform->beginFrame();
    widgets::fill(full, theme::BG_CANVAS);
    drawTopBar({ 0, 0, full.w, m.topBar });

    // Ao lado de uma folha a tela de baixo se reduz, sem nada escondido.
    Rect base = content;
    const bool sheet = app.layout.profile != UiProfile::Compact
        && (filtersAsSheet() || std::any_of(overlays.begin(), overlays.end(), [](const auto& overlay) {
               const ShellScreen* shell = dynamic_cast<const ShellScreen*>(overlay.get());
               return shell && shell->usesSheet();
           }));
    if (sheet) { base.w -= kit::sheetWidth(content); }
    kit::pushClip(content);
    if (filtersAsSheet()) {
        screen(stack[stack.size() - 2].screen).draw(base, false);
        screen(ScreenId::Filters).draw(kit::sheet(content, ""), overlays.empty());
    }
    else {
        screen(currentScreen()).draw(base, overlays.empty());
    }
    kit::popClip();
    // Modais escurecem a tela toda; o rodape vem depois e continua legivel.
    for (size_t i = 0; i < overlays.size(); i++) { overlays[i]->draw(content, i + 1 == overlays.size()); }
    const Rect footer{ 0, full.h - m.footer, full.w, m.footer };
    if (toastHidden()) { drawFooter(footer); }
    else { drawToast(footer); }
    if (comboSince && nowMs() - comboSince >= RESET_SHOW_MS && nowMs() - comboSince < RESET_MS) {
        drawResetProgress((float)(nowMs() - comboSince) / RESET_MS);
    }
    platform->endFrame();

    int next = -1;
    auto take = [&](int ms) {
        if (ms >= 0 && (next < 0 || ms < next)) { next = ms; }
    };
    take(screen(currentScreen()).redrawAfterMs());
    for (const auto& overlay : overlays) { take(overlay->redrawAfterMs()); }
    const int64_t now = nowMs();
    screenDeadline = next < 0 ? 0 : now + std::max(next, 16);
    lastDraw = now;
}

int App::run(const AppOptions& options) {
    paths = resolveAppPaths(options.executableDir);
    for (const std::string& dir : { paths.dataDir, paths.cacheDir }) {
        const Status made = makeDirectories(dir);
        if (!made) { std::fprintf(stderr, "%s\n", made.message.c_str()); }
    }
    settingsStore = std::make_unique<SettingsStore>(paths.dataDir);
    const Status loaded = settingsStore->load(settings);
    if (!loaded) { std::fprintf(stderr, "ajustes: %s\n", loaded.message.c_str()); }
    folderOverride = options.recordingsFolder;
    if (settings.folderAuto && folderOverride.empty()) {
        settings.recordingsFolder = detectSdrppFolder(sdrppPortsDir(), Settings().recordingsFolder);
    }
    storedFolder = settings.recordingsFolder;
    if (!folderOverride.empty()) { settings.recordingsFolder = folderOverride; }

    platform = createSdlPlatform();
    WindowOptions window;
    window.width = options.width;
    window.height = options.height;
    const Status opened = platform->open(window);
    if (!opened) {
        std::fprintf(stderr, "%s\n", opened.message.c_str());
        return 1;
    }
    // Em desenvolvimento res/ fica na raiz do repositorio, um nivel acima.
    struct stat info{};
    if (stat((paths.resourceDir + "/fonts").c_str(), &info) != 0) {
        paths.resourceDir = joinPath(options.executableDir, "../res");
    }
    const Status font = fonts::load(paths.resourceDir);
    if (!font) { std::fprintf(stderr, "%s\n", font.message.c_str()); }

    detected = detectProfile(platform->deviceTree());
    controls = controlsFromJson(settings.controlsJson);
    profile = &effectiveProfile(controls, detected);
    platform->setControls(controls);

    catalog = std::make_unique<Catalog>(paths.cacheDir);
    annotations = std::make_unique<AnnotationStore>(paths.dataDir);
    int invalidLines = 0;
    const Status notes = annotations->load(&invalidLines);
    deletion = std::make_unique<DeletionService>(paths.dataDir, *annotations, catalog.get());
    activeFolder = openedFolder = settings.recordingsFolder;
    catalog->open(activeFolder);        // cache em disco: so na partida
    folderWatch.watch(activeFolder);

    auto wake = [this] { platform->wake(); };
    player = std::make_unique<Player>(platform->createSink(), wake);
    waveforms = std::make_unique<WaveformCache>(paths.cacheDir, (uint64_t)std::max(0, settings.waveformCacheMb) << 20);
    worker = std::make_unique<JobQueue>(ThreadRole::Worker, wake);
    waveJobs = std::make_unique<JobQueue>(ThreadRole::Waveform, wake);

    context.reset(new AppContext{ *platform, settings, *catalog, *annotations, *deletion, *player, *waveforms,
        *worker, *waveJobs,
        {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {} });
    AppContext& app = *context;
    app.query.sort = settings.sort;
    app.query.descending = settings.sortDescending;
    app.queryChanged = [this] { queryChanged(); };
    app.navigate = [this](const Route& route) { navigate(route); };
    app.back = [this] { back(); };
    app.requestRedraw = [this] { dirty = true; };
    app.toast = [this](const std::string& text, Tone tone) { toast(text, tone); };
    app.requestScan = [this] { requestScan(); };
    app.saveSettings = [this] { saveSettings(); };
    app.editText = [this](const std::string& title, const std::string& initial,
                       std::function<void(Opt<std::string>)> done) {
        openOverlay(createKeyboard(*context, title, initial, std::move(done)));
    };
    app.openOverlay = [this](std::unique_ptr<IScreen> overlay) { openOverlay(std::move(overlay)); };
    app.closeOverlay = [this] { closeOverlay(); };
    app.layout = computeLayout(platform->display(), settings);
    kit::setFrame(app.layout, { 0, 0, (float)platform->display().width, (float)platform->display().height });

    queryChanged();
    savedAnnotations = seenAnnotations;
    stack = { Route{} };
    if (settings.groupBySession) { stack[0].screen = ScreenId::Sessions; }
    screen(stack[0].screen).enter(stack[0]);
    if (!notes) { toast(notes.message, Tone::Error); }
    else if (invalidLines) { toast("Anotações: " + std::to_string(invalidLines) + " linhas ignoradas", Tone::Error); }
    requestScan();
    // Aparelho desconhecido e nada escolhido ainda: descobrir A/B e X/Y.
    if (detected.empty() && settings.controlsJson.empty()) { openOverlay(createButtonWizard(*context)); }

    bool visible = true;
    while (!quit) {
        graveyard.clear();
        const int64_t before = nowMs();
        int timeout = -1;
        auto within = [&](int64_t ms) {
            const int value = (int)std::max<int64_t>(0, ms);
            if (timeout < 0 || value < timeout) { timeout = value; }
        };
        if (platform->display().width == 0) { within(50); }
        else if (visible) {
            if (dirty) { within(urgent ? 0 : lastDraw + FRAME_MS - before); }
            if (screenDeadline) { within(screenDeadline - before); }
            if (comboSince) { within(50); }
            if (alternateSince && !combosShown) { within(alternateSince + ALTERNATE_HINT_MS - before); }
        }
        if (toastUntil) { within(toastUntil - before); }
        const PlayState playing = player->status().state;
        if (playing == PlayState::Playing || playing == PlayState::Loading) { within(200); }
        if (watching()) { within(2000); }
        within(20000);                  // relogio e bateria

        const PumpResult pumped = platform->pump(timeout);
        const int64_t now = nowMs();
        // Medicao (docs/benchmarks.md): voltas lentas da thread principal.
        struct Slow {
            int64_t from;
            ~Slow() {
                const int64_t spent = nowMs() - from;
                if (spent > 40 && std::getenv("RADIOLOG_TIMING")) {
                    std::fprintf(stderr, "t lento %lld ms\n", (long long)spent);
                }
            }
        } slow{ now };
        if (pumped.quit) { break; }
        visible = pumped.visible;
        if (pumped.resized) { dirty = urgent = true; }
        if (pumped.woken) { dirty = true; }
        if (pumped.resumed) {
            player->onResume();
            alternateSince = comboSince = 0;
            requestScan();
            dirty = urgent = true;
        }
        worker->drainCompleted();
        waveJobs->drainCompleted();

        // Antes da entrada: handle() ve a consulta em dia.
        if (catalog->snapshot()->generation != seenCatalog || annotations->generation() != seenAnnotations) {
            queryChanged();
        }
        sticks = { pumped.leftX, pumped.leftY, pumped.rightX, pumped.rightY };
        if (sticks.rightX != 0 || sticks.rightY != 0) { dirty = true; }
        for (const ActionEvent& event : pumped.actions) {
            dispatch(event);
            dirty = urgent = true;
            if (quit) { break; }
        }
        readStickEvents(now);
        if (annotations->generation() != savedAnnotations) {
            if (annotations->dirty()) { saveAnnotations(); }
            else { savedAnnotations = annotations->generation(); }
        }

        const ButtonSet held = platform->physicalButtons();
        const Button alternate = buttonFor(controls, Action::Alternate);
        const bool alternateHeld = alternate != Button::None && held[(size_t)alternate];
        if (!alternateHeld) { alternateSince = 0; }
        else if (!alternateSince) { alternateSince = now; }
        // Telas que recusam os combos (teclado, exclusao, teste) nao os anunciam.
        ShellScreen* shell = dynamic_cast<ShellScreen*>(&top());
        const bool showCombos = alternateSince && now - alternateSince >= ALTERNATE_HINT_MS
            && (!shell || shell->allowsGlobalCombos());
        if (showCombos != combosShown) {
            combosShown = showCombos;
            dirty = urgent = true;
        }
        const bool resetHeld = held[(size_t)Button::L1] && held[(size_t)Button::R1];
        if (!resetHeld) {
            if (comboSince) { dirty = true; }
            comboSince = 0;
        }
        else if (!comboSince) { comboSince = now; }
        else if (now - comboSince >= RESET_SHOW_MS && now - comboSince <= RESET_MS) { dirty = true; }

        if (watching() && folderWatch.changed()) { requestScan(); }
        if (toastUntil && now >= toastUntil) {
            toastUntil = 0;
            dirty = true;
        }
        if (screenDeadline && now >= screenDeadline) {
            screenDeadline = 0;
            dirty = urgent = true;
        }
        std::string current = statusSignature();
        if (current != signature) {
            signature = std::move(current);
            dirty = true;
        }
        if (dirty && visible && !quit && platform->display().width > 0 && (urgent || now - lastDraw >= FRAME_MS)) {
            dirty = urgent = false;
            draw();
        }
    }

    // Salva tudo antes de sair; os trabalhos essenciais terminam na destruicao.
    closeOverlays();
    if (!stack.empty()) { screen(currentScreen()).leave(); }
    player->stop();
    if (annotations->dirty()) {
        worker->post("annotations", true, [this](const std::atomic<bool>&) {
            const Status saved = annotations->flush();
            if (!saved) { std::fprintf(stderr, "anotacoes: %s\n", saved.message.c_str()); }
        });
    }
    overlays.clear();
    graveyard.clear();
    screens.clear();
    waveJobs.reset();
    worker.reset();
    player.reset();
    return 0;
}

}

int runApp(const AppOptions& options) {
    App app;
    instance = &app;
    const int result = app.run(options);
    instance = nullptr;
    return result;
}

namespace kit {

const ControlConfig& controls() { return instance->controls; }
const DeviceProfile& deviceProfile() { return *instance->profile; }
ScreenId currentScreen() { return instance->currentScreen(); }
const Sticks& sticks() { return instance->sticks; }
const std::string& annotationError() { return instance->annotationErrorText; }
void requestQuit() { instance->quit = true; }
void forgetItem(const std::string& metadataFile) { instance->forgetItem(metadataFile); }
void saveAnnotations(AppContext&) { instance->saveAnnotations(); }
void postUrgent(AppContext&, const std::string& key, bool essential, JobQueue::Work work, JobQueue::Done done) {
    instance->postUrgent(key, essential, std::move(work), std::move(done));
}

}
}
