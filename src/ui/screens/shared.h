#pragma once

#include "core/session.h"
#include "ui/kit.h"

#include <memory>
#include <string>
#include <vector>

// Interno das telas do WP6 (biblioteca, sessoes, filtros, detalhes).

namespace radiolog::screens {

std::string countText(size_t value);                    // "2.340"
std::string countLine(const AppContext& app, const std::string& count); // + " · n com problema"
// Primeira posicao de results que toca; 0 se nenhuma.
size_t firstPlayable(const AppContext& app);
float starsWidth();                                     // das cinco estrelas
std::string whenText(const RecordingSummary& item);     // "26/12/26 12:44" ou ""
std::string listWhen(const RecordingSummary& item);     // sem o ano corrente
// X logo apos limpar os filtros os traz de volta; true se consumiu.
bool undoClear(AppContext& app, const ActionEvent& event);
std::string querySummary(const Query& query);           // "Data, recentes · WFM"
std::string filterSummary(const Query& query);          // so os filtros
const char* sortLabel(SortKey key, bool descending);
std::string bandLabel(const std::string& value);        // "" = Fora de faixa
std::string modeLabel(const std::string& value);
std::string stationLabel(const std::string& value);

bool playable(const RecordingSummary& item);
// Toca (abrindo o Player) ou explica em um toast por que nao pode.
bool openPlayer(AppContext& app, const RecordingSummary& item);
void openAnnotations(AppContext& app, const RecordingSummary& item);
void openFilters(AppContext& app);
void clearFilters(AppContext& app, const Query* undoTo = nullptr);

// Chip de estado; "" se a gravacao esta completa e sem problema.
std::string stateChip(const RecordingSummary& item, widgets::Chip& kind);

// Linha da biblioteca. part > 0: linha da vista de partes ("Parte n").
void recordingRow(AppContext& app, const Rect& rect, const RecordingSummary& item, bool selected, bool focused,
    int part = 0);

// Estados sem lista (indexando, pasta vazia/inacessivel, filtro sem resultado).
enum class Blank { None, Indexing, NoFolder, Empty, NoMatch };
Blank blankState(const AppContext& app);
void drawBlank(const AppContext& app, Blank state, const Rect& area);
bool handleBlank(AppContext& app, Blank state, const ActionEvent& event);
std::vector<Hint> blankHints(Blank state);

// Resumo acima da lista: contagem, ordenacao, filtros e indexacao.
void summaryLine(const AppContext& app, const Rect& rect, const std::string& text);

// Chave do grupo da lista para R1/R2 (dia ou valor da ordenacao).
std::string groupKey(const AppContext& app, const RecordingSummary& item);

// Secoes da tela de detalhes, na ordem.
enum class Section {
    Summary, Notes, RadioFrequency, Signal, Rds, SdrReceiver, Equipment, Antenna, Location, Events, Session, File, Count
};
const char* sectionName(Section section);

// Detalhes de um item: leitura sob demanda (fila) e desenho das secoes.
class DetailsView {
public:
    struct Cursor {
        widgets::ListState list;    // first = rolagem; selected = evento/parte
        size_t limit = 0;           // do ultimo desenho
        size_t page = 1;
    };

    DetailsView(AppContext& app, const std::string& jobKey);
    // delayMs: espera o foco parar antes de ler.
    void show(const std::string& metadataFile, int delayMs);
    const std::string& file() const { return target; }
    const RecordingSummary* item() const;
    int redrawAfterMs() const;
    void refresh();                 // chamado no draw: posta a leitura vencida

    // Cima/baixo e paginas na secao; false se nao era rolagem.
    bool handle(const ActionEvent& event, Section section, Cursor& cursor);
    // A sobre evento (toca dali) ou parte (devolve o arquivo em openPart).
    bool activate(Section section, const Cursor& cursor, std::string& openPart);
    bool selectable(Section section) const;
    bool empty(Section section) const;              // nada registrado
    Section step(Section section, int direction) const; // pula as vazias
    float contentHeight(float width, Section section) const;

    void drawBody(const Rect& rect, Section section, Cursor& cursor, bool focused);
    void drawSwitcher(const Rect& rect, Section section, bool focused); // "< Sinal 4/11 >"
    float bannerHeight(float width) const;
    void drawBanner(const Rect& rect) const;
    void drawWave(const Rect& rect) const;                              // reduzida, so do cache

private:
    struct Loaded;
    struct Block;
    std::vector<Block> build(Section section, float width) const;
    std::string banner(uint32_t& color) const;
    static theme::Font bannerFont();

    AppContext& app;
    std::string jobKey, target, wantedKey;
    std::shared_ptr<Loaded> loaded;
    std::shared_ptr<uint64_t> serial = std::make_shared<uint64_t>(0);
    int64_t dueMs = 0;
    int delay = 0;
};

}
