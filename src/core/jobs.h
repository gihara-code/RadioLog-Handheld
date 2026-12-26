#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <string>

namespace radiolog {

enum class ThreadRole { Decode, Worker, Waveform };
// Nome da thread, nice e ioprio conforme docs/architecture.md; falha ignorada.
void configureCurrentThread(ThreadRole role);

// Uma thread, em ordem de chegada. work roda no fundo; done, na thread que
// chama drainCompleted() (a UI).
class JobQueue {
public:
    using Work = std::function<void(const std::atomic<bool>& cancel)>;
    using Done = std::function<void()>;

    // wake e chamado de qualquer thread quando ha algo para drainCompleted().
    JobQueue(ThreadRole role, std::function<void()> wake);
    // Cancela os que aceitam, executa os essenciais ate o fim e espera.
    ~JobQueue();

    // key nao vazia substitui um trabalho pendente igual (nao o em execucao).
    // essential: nao e descartado ao sair (gravar anotacao, exclusao).
    void post(std::string key, bool essential, Work work, Done done = {});
    void cancel(const std::string& key); // pendente ou em execucao
    bool busy() const;
    void drainCompleted();

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

}
