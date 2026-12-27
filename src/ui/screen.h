#pragma once

#include "audio/player.h"
#include "audio/waveform.h"
#include "core/annotations.h"
#include "core/catalog.h"
#include "core/deletion.h"
#include "core/jobs.h"
#include "core/query.h"
#include "core/settings.h"
#include "platform/platform.h"
#include "ui/theme.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

// Contrato entre o shell da UI (WP5) e as telas (WP6 e WP7).

namespace radiolog {

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
};

struct Layout {
    UiProfile profile = UiProfile::Compact; // nunca Auto
    const theme::Metrics* metrics = &theme::COMPACT; // tamanhos fixos por perfil
    Rect content;                   // entre a barra superior e o rodape
};
// Perfil manual que nao cabe na largura volta ao automatico.
Layout computeLayout(DisplaySize display, const Settings& settings);

struct Hint {
    Action action;
    std::string text;               // "Tocar"
    bool optional = false;          // a primeira a sair se o rodape nao couber
};

enum class ScreenId { Library, Sessions, Player, Details, Annotations, Filters, Settings };

// Barra lateral do aviso: sucesso/informacao, recusa ou erro.
enum class Tone { Ok, Warn, Error };

class IScreen;

struct Route {
    ScreenId screen = ScreenId::Library;
    std::string metadataFile;       // Player, Details, Annotations: chave do item
    std::string sessionId;          // Player em sequencia
};

struct AppContext {
    IPlatform& platform;
    Settings& settings;
    Catalog& catalog;
    AnnotationStore& annotations;
    DeletionService& deletion;
    Player& player;
    WaveformCache& waveforms;
    JobQueue& worker;               // varredura, gravacao, CSV, exclusao
    JobQueue& waveformJobs;
    Layout layout;                  // atualizado antes de cada quadro

    // Consulta em vigor e resultado, compartilhados por lista, filtros, CSV e
    // "gravacao anterior/proxima". Quem muda query chama queryChanged.
    Query query;
    std::vector<size_t> results;    // indices em catalog.snapshot()->items
    CatalogPtr view;                // snapshot a que results se refere
    std::function<void()> queryChanged;

    std::function<void(const Route&)> navigate;
    std::function<void()> back;
    std::function<void()> requestRedraw;
    // Ocupa o lugar do rodape ate trocar de tela ou o proximo botao com efeito.
    std::function<void(const std::string&, Tone)> toast;
    std::function<void()> requestScan;
    std::function<void()> saveSettings;
    // Teclado virtual modal; done(nullopt) = cancelado.
    std::function<void(const std::string& title, const std::string& initial,
        std::function<void(Opt<std::string>)> done)> editText;
    // Seletores, folhas (Sheet) e modais: pilha acima da tela, recebe toda a
    // entrada ate closeOverlay().
    std::function<void(std::unique_ptr<IScreen>)> openOverlay;
    std::function<void()> closeOverlay;
};

// Vive enquanto o app vive; troca de tela chama enter/leave. draw nao le disco
// nem espera locks demorados. O mesmo objeto desenha tela cheia (Compact) ou
// um painel (Wide/FullHd): so usa o Rect recebido.
class IScreen {
public:
    virtual ~IScreen() = default;
    virtual void enter(const Route& route) = 0;
    virtual void leave() {}
    virtual bool handle(const ActionEvent& event) = 0; // false: o shell trata (Back, Menu)
    // Repeat que a tela aceita. Padrao: direcional, Previous e Next.
    virtual bool wantsRepeat(Action action) const;
    virtual void draw(const Rect& area, bool focused) = 0;
    virtual std::vector<Hint> hints() const = 0;
    // Prazo para o proximo quadro sem evento; -1 = nenhum.
    virtual int redrawAfterMs() const { return -1; }
};

// Uma fabrica por arquivo de tela.
std::unique_ptr<IScreen> createLibraryScreen(AppContext& app);
std::unique_ptr<IScreen> createSessionsScreen(AppContext& app);
std::unique_ptr<IScreen> createFiltersScreen(AppContext& app);
std::unique_ptr<IScreen> createPlayerScreen(AppContext& app);
std::unique_ptr<IScreen> createDetailsScreen(AppContext& app);
std::unique_ptr<IScreen> createAnnotationsScreen(AppContext& app);
std::unique_ptr<IScreen> createSettingsScreen(AppContext& app);

// Overlays usados por mais de um pacote.
std::unique_ptr<IScreen> createMainMenu(AppContext& app, const std::string& metadataFile);
// Duas confirmacoes; para o Player e a onda do item, posta a exclusao, avisa e
// pede nova varredura.
std::unique_ptr<IScreen> createDeleteDialog(AppContext& app, const std::string& metadataFile);

}
