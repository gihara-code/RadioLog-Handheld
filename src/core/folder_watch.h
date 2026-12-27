#pragma once

#include <memory>
#include <string>

namespace radiolog {

// inotify nao bloqueante (rename, remocao, fechamento de escrita). Pasta que
// ainda nao existe, sumiu ou foi trocada e observada de novo por changed().
// Sem
// suporte no sistema de arquivos: changed() nunca avisa e valem as varreduras
// ao abrir, voltar para a Biblioteca e pedir atualizacao.
class FolderWatch {
public:
    FolderWatch();
    ~FolderWatch();
    bool watch(const std::string& folder);
    // Chamado pela UI a cada volta do laco; verdadeiro no maximo 1 vez a cada
    // 2 s, para juntar rajadas. Contam .json, .wav, .mp3 e .flac.
    bool changed();
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

}
