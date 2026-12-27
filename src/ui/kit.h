#pragma once

#include "ui/screen.h"
#include "ui/widgets.h"

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// Complemento aditivo de screen.h e widgets.h para as telas (WP6/WP7): ganchos
// opcionais do shell, servicos e pecas que os dois headers nao trazem.
// Uso descrito em docs/interfaces.md, secao "Telas".

namespace radiolog {

// Opcional: a tela herda daqui para informar o shell. Todas as respostas tem
// padrao, entao so sobrescreva o que precisar.
class ShellScreen : public IScreen {
public:
    virtual std::string title() const { return {}; }      // barra superior; "" = padrao do shell
    virtual std::string titleExtra() const { return {}; } // ex.: "Parte 2/3"
    virtual std::string menuTarget() const { return {}; } // metadataFile do item focado (START)
    // false: SELECT+A/setas/X nao sao interceptados (teclado, exclusao).
    virtual bool allowsGlobalCombos() const { return true; }
    virtual bool hidesToast() const { return false; } // nada por cima do assistente
    virtual bool usesSheet() const { return false; }  // folha lateral: a tela de baixo encolhe
};

// Implementado pelo WP7 em keyboard.cpp; o shell usa em AppContext::editText.
// done e chamado uma vez; o teclado chama app.closeOverlay() ANTES de done.
std::unique_ptr<IScreen> createKeyboard(AppContext& app, const std::string& title, const std::string& initial,
    std::function<void(Opt<std::string>)> done);

// Chave unica dos trabalhos de forma de onda em AppContext::waveformJobs: a
// exclusao cancela por ela e espera o arquivo ser solto.
constexpr const char* WAVE_JOB = "wave";

namespace kit {

// --- Estado do quadro (valido em handle e draw) ---
const theme::Metrics& metrics();
UiProfile profile();                  // nunca Auto
Rect screenRect();                    // tela inteira
const ControlConfig& controls();
const DeviceProfile& deviceProfile();
ScreenId currentScreen();             // rota no topo, sem contar overlays
struct Sticks { float leftX = 0, leftY = 0, rightX = 0, rightY = 0; };
const Sticks& sticks();               // o esquerdo ja vira Up/Down (e Left/Right no Player)

// --- Servicos ---
// Poe o trabalho na frente de uma varredura em andamento (cancela e reposta).
// Use para ler detalhes, gravar e tudo que o usuario esta esperando.
void postUrgent(AppContext& app, const std::string& key, bool essential, JobQueue::Work work, JobQueue::Done done = {});
// O shell ja grava sozinho depois de cada put()/setFavorite; chame so para
// "Tentar de novo".
void saveAnnotations(AppContext& app);
const std::string& annotationError(); // "" se a ultima gravacao deu certo
void requestQuit();
void forgetItem(const std::string& metadataFile); // sai das rotas do item excluido

// --- Itens ---
const RecordingSummary* findItem(const CatalogPtr& view, const std::string& metadataFile);
std::string itemTitle(const RecordingSummary& item); // "7.355 MHz · 26/12/26 12:44"

// --- Retangulos ---
Rect inset(const Rect& rect, float dx, float dy);
Rect takeTop(Rect& rect, float height);     // corta de rect e devolve a fatia
Rect takeBottom(Rect& rect, float height);

// --- Desenho ---
void pushClip(const Rect& rect);
void popClip();
void stroke(const Rect& rect, uint32_t color, float radius, float thickness);
void line(float x0, float y0, float x1, float y1, uint32_t color, float thickness = 1.0f);
void dot(float cx, float cy, float radius, uint32_t color);
enum class Dir { Up, Down, Left, Right };
void triangle(const Rect& box, Dir dir, uint32_t color);
void playIcon(const Rect& box, uint32_t color);
void pauseIcon(const Rect& box, uint32_t color);
void userDot(float x, float centerY);       // marca de dado anotado pelo usuario
// Linhas que cabem em width; palavra longa e cortada em caracteres inteiros.
std::vector<std::string> wrap(const std::string& value, theme::Font font, float width);
// Quebra em linhas; a ultima ganha reticencias. Devolve a altura usada.
float paragraph(const Rect& rect, theme::Font font, uint32_t color, const std::string& value, int maxLines,
    widgets::Align align = widgets::Align::Left);
void frequency(const Rect& rect, Opt<double> hz, bool hero, widgets::Align align);
float frequencyWidth(Opt<double> hz, bool hero);
float chipWidth(const std::string& value, widgets::Chip kind);
float keyWidth(Button button);
// Par de setas do direcional (esquerda/direita ou cima/baixo) como uma tecla.
float arrowsWidth();
void arrowsGlyph(const Rect& rect, bool horizontal);
void button(const Rect& rect, const std::string& label, bool focused, bool danger = false);
// Folha lateral (tela cheia no Compact). area = Rect recebido pelo overlay.
// Desenha fundo e titulo ("" = sem) e devolve o miolo.
Rect sheet(const Rect& area, const std::string& title);
float sheetWidth(const Rect& area);
// Centrado, reduzindo o corpo ate caber na largura.
void textFit(const Rect& rect, theme::Font font, uint32_t color, const std::string& value);
// A tela esta desenhando ao lado de uma folha: usa uma coluna so.
bool narrowed(const Rect& area);
// Veu sobre a tela toda + caixa centrada; devolve o miolo.
Rect modal(float contentHeight);
Rect panelContent(const Rect& rect, const std::string& title); // miolo de widgets::panel

}
}
