#pragma once

#include "audio/sink.h"
#include "core/types.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace radiolog {

struct PlayItem {
    std::string key;                // unica na lista; a UI usa o metadataFile
    std::string path;
    Opt<double> durationHintS;
};

enum class PlayState { Stopped, Loading, Playing, Paused, Ended, Error };

struct PlayerStatus {
    PlayState state = PlayState::Stopped;
    int index = -1;                 // item da lista em execucao
    std::string key;                // do item em execucao
    double positionS = 0.0;         // no arquivo, descontada a latencia
    Opt<double> durationS;          // do decodificador, nao do JSON
    double speed = 1.0;
    uint32_t underruns = 0;
    std::string error;              // pt-BR
};

constexpr double SPEEDS[] = { 0.5, 0.75, 1.0, 1.25, 1.5, 2.0 };

// Comandos nao bloqueiam e valem na ordem; a thread de decodificacao executa.
class Player {
public:
    Player(std::unique_ptr<IAudioSink> sink, std::function<void()> wake);
    ~Player();

    // Uma gravacao ou as partes de uma sessao, tocadas em sequencia sem lacuna.
    void load(std::vector<PlayItem> items, int first, double positionS, bool play);
    void play();
    void pause();
    void toggle();
    void stop();                    // fecha o arquivo; retorna depois de fechar
    void seekTo(double positionS);  // saltos seguidos: so o ultimo e executado
    void seekBy(double deltaS);
    void next();
    void previous();
    void setSpeed(double speed);    // um de SPEEDS, tom preservado
    // Suspensao detectada: pausa, reabre a saida e mantem a posicao.
    void onResume();

    PlayerStatus status() const;    // qualquer thread, sem bloquear
    // Verdadeiro se o buffer tem folga: a forma de onda so avanca assim.
    bool bufferHealthy() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

}
