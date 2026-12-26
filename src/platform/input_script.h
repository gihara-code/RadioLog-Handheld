#pragma once

#include "platform/input.h"

#include <cstdint>
#include <string>
#include <vector>

// Logica pura auxiliar da plataforma: roteiro de botoes (RADIOLOG_SCRIPT) e
// filtros de eixos.

namespace radiolog {

// Roteiro "segundos:comando" separado por ';'. Comandos:
//   botao fisico (a b x y l1 r1 l2 r2 select start l3 r3 up down left right)
//   ou funcao (confirm back filter annotate menu alternate previous next
//   sectionPrevious sectionNext), combinados com '+' e com "@segundos" preso;
//   shot=arquivo.png|.bmp    captura o quadro atual
//   resume                   simula a volta da suspensao
//   quit
struct ScriptStep {
    enum class Kind { Down, Up, Shot, Resume, Quit };
    uint64_t atMs = 0;              // desde a abertura da janela
    Kind kind = Kind::Quit;
    Button button = Button::None;   // fisico
    Action action = Action::Count;  // ou funcao, resolvida ao apertar
    int press = 0;                  // liga o Up ao Down
    std::string path;               // Shot
};

// Em ordem de tempo (estavel). Entradas invalidas vao para errors.
std::vector<ScriptStep> parseScript(const std::string& text, std::vector<std::string>* errors = nullptr);

// Zona morta de 20 % com reescala; entrada e saida em -1..1.
float filterAxis(float value, float deadzone = 0.2f);
// Gatilho analogico com histerese: aperta acima de 0,5, solta abaixo de 0,2.
bool triggerDown(float value, bool wasDown);

}
