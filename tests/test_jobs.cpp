#include <doctest.h>

#include "core/jobs.h"

#include <chrono>
#include <future>
#include <thread>
#include <vector>

using namespace radiolog;

namespace {
void waitIdle(const JobQueue& queue) {
    while (queue.busy()) { std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
}
}

TEST_CASE("ordem de chegada, done na thread que drena e wake") {
    std::atomic<int> wakes { 0 };
    std::vector<int> order;
    std::vector<std::thread::id> doneThreads;
    JobQueue queue(ThreadRole::Worker, [&] { ++wakes; });
    for (int i = 0; i < 5; ++i) {
        queue.post("", false, [&, i](const std::atomic<bool>&) { order.push_back(i); },
            [&] { doneThreads.push_back(std::this_thread::get_id()); });
    }
    waitIdle(queue);
    while (wakes < 5) { std::this_thread::yield(); }
    CHECK(order == std::vector<int> { 0, 1, 2, 3, 4 });
    CHECK(doneThreads.empty());
    queue.drainCompleted();
    REQUIRE(doneThreads.size() == 5);
    CHECK(doneThreads[0] == std::this_thread::get_id());
}

TEST_CASE("mesma chave substitui o pendente; cancel alcanca pendente e em execucao") {
    std::vector<int> ran;
    std::promise<void> started;
    std::atomic<bool> sawCancel { false };
    JobQueue queue(ThreadRole::Worker, {});
    queue.post("longo", false, [&](const std::atomic<bool>& cancel) {
        started.set_value();
        while (!cancel) { std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
        sawCancel = true;
    });
    started.get_future().wait();
    queue.post("a", false, [&](const std::atomic<bool>&) { ran.push_back(1); });
    queue.post("b", false, [&](const std::atomic<bool>&) { ran.push_back(2); });
    queue.post("a", false, [&](const std::atomic<bool>&) { ran.push_back(3); });
    queue.cancel("b");
    queue.cancel("longo");
    waitIdle(queue);
    CHECK(sawCancel);
    CHECK(ran == std::vector<int> { 3 });
}

TEST_CASE("ao sair: essenciais terminam, os demais sao cancelados") {
    std::vector<int> ran;
    std::promise<void> started;
    bool essentialCancelled = true;
    {
        JobQueue queue(ThreadRole::Worker, {});
        queue.post("varredura", false, [&](const std::atomic<bool>& cancel) {
            started.set_value();
            while (!cancel) { std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
        });
        started.get_future().wait();
        queue.post("x", false, [&](const std::atomic<bool>&) { ran.push_back(1); });
        queue.post("anotacoes", true, [&](const std::atomic<bool>& cancel) {
            essentialCancelled = cancel;
            ran.push_back(2);
        });
    }
    CHECK(ran == std::vector<int> { 2 });
    CHECK_FALSE(essentialCancelled);
}

TEST_CASE("excecao num trabalho nao derruba a fila") {
    bool after = false;
    JobQueue queue(ThreadRole::Waveform, {});
    queue.post("", false, [](const std::atomic<bool>&) { throw 1; });
    queue.post("", false, [&](const std::atomic<bool>&) { after = true; });
    waitIdle(queue);
    CHECK(after);
}
