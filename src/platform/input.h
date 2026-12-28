#pragma once

#include "core/types.h"

#include <array>
#include <bitset>
#include <cstdint>
#include <string>
#include <vector>

// Logica pura de controles (sem SDL): perfis, trocas A/B e X/Y, remapeamento,
// repeticao. Segue core/src/gui/handheld/input_mapping.h do SDR++ Handheld.

namespace radiolog {

// Nomes do mapeamento SDL do aparelho; a posicao fisica vem do perfil.
enum class Button {
    A, B, X, Y, L1, R1, L2, R2, Select, Start, L3, R3, Up, Down, Left, Right,
    Count, None = -1
};
constexpr int BUTTON_COUNT = (int)Button::Count;
using ButtonSet = std::bitset<BUTTON_COUNT>;

// Funcoes do design-system, secao 6.1; cada tela da o sentido. O direcional nao
// e remapeavel, para um mapeamento ruim nunca travar os menus.
enum class Action {
    Up, Down, Left, Right,
    Confirm,                        // A
    Back,                           // B
    Filter,                         // X: filtro / velocidade / limpar
    Annotate,                       // Y
    Menu,                           // Start
    Alternate,                      // Select sozinho, ao soltar; tambem modificador
    Previous,                       // L1
    Next,                           // L2
    SectionPrevious,                // R1
    SectionNext,                    // R2
    // Fixas, geradas pelo InputMapper:
    Exit,                           // Alternate + Menu
    ResetControls,                  // L1 + R1 fisicos por 3 s
    Count
};

struct ControlConfig {
    std::string profile = "auto";   // auto, rg35xxh, r36s, x55, airx, custom
    bool swapAB = false;
    bool swapXY = false;
    std::array<Button, (int)Action::Count> bindings; // None nas fixas
    ControlConfig();                // padroes acima
};

struct DeviceProfile {
    const char* id;
    const char* name;
    bool xboxLayout;                // A embaixo; senao A a direita
};
const std::vector<DeviceProfile>& deviceProfiles();
// Texto de /proc/device-tree/model + compatible; "" se desconhecido.
std::string detectProfile(const std::string& deviceTree);
// No X55 o InputPlumber mostra os botoes do aparelho como um DualSense (vendor
// Sony), que informa a posicao: o A do SDL e o botao impresso B. Falso nos demais.
bool facesByPosition(const std::string& detected, int vendor);
const DeviceProfile& effectiveProfile(const ControlConfig& config, const std::string& detected);

// button e o botao apertado no aparelho (mesmo espaco de buttonFor, antes das
// trocas). Quem estava no botao recebe o antigo: nenhuma acao fica sem botao.
// Falha para direcional e acoes fixas.
Status bindAction(ControlConfig& config, Action action, Button button);
Button buttonFor(const ControlConfig& config, Action action); // com trocas, para a ajuda
const char* buttonLabel(Button button);
const char* actionLabel(Action action); // pt-BR

std::string controlsToJson(const ControlConfig& config);
ControlConfig controlsFromJson(const std::string& json); // partes invalidas = padrao

enum class Phase { Press, Repeat, Release };

struct ActionEvent {
    Action action;
    Phase phase = Phase::Press;
    bool modified = false;          // com Alternate pressionado (SELECT + ...)
    uint32_t heldMs = 0;            // em Repeat e Release
};

// Estado fisico -> eventos. Repeat sai para qualquer botao preso: 320 ms, 95 ms,
// 48 ms apos 1,5 s; o shell descarta o que a tela nao quer (wantsRepeat).
// Alternate usado como modificador nao gera evento ao soltar. L1 e R1 juntos
// nao geram evento nenhum alem de ResetControls.
class InputMapper {
public:
    void setConfig(const ControlConfig& config); // botoes presos so voltam ao soltar
    void update(const ButtonSet& pressed, uint64_t nowMs, std::vector<ActionEvent>& out);
    // Quando chamar update de novo sem mudanca fisica; nullopt = so em evento.
    Opt<uint64_t> nextDeadlineMs() const;
    // Troca de tela, perda de foco, retomada: botoes presos ficam inertes.
    void reset();
    // 0..1 da contagem de ResetControls, visivel a partir de 1 s.
    float resetProgress(uint64_t nowMs) const;
private:
    ControlConfig config;
    ButtonSet previous, blocked;
    ButtonSet live, modifiedPress;  // apertos que geraram Press / feitos com Alternate
    std::array<uint64_t, BUTTON_COUNT> pressedAt{}, nextRepeat{};
    std::array<Action, BUTTON_COUNT> pressedAction{};
    bool modifierUsed = false;
    bool combo = false, comboFired = false; // L1 + R1
    uint64_t comboStart = 0, comboTick = 0;
};

}
