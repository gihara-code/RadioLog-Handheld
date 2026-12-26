#include "core/jobs.h"

#include <condition_variable>
#include <deque>
#include <mutex>
#include <pthread.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

namespace radiolog {

void configureCurrentThread(ThreadRole role) {
    const char* name = "rl-worker";
    int niceness = 5, ioClass = 2, ioLevel = 7;     // best-effort 7
    if (role == ThreadRole::Decode) {
        name = "rl-decode";
        niceness = -5;
        ioLevel = 2;
    }
    else if (role == ThreadRole::Waveform) {
        name = "rl-wave";
        niceness = 15;
        ioClass = 3;                                // idle
        ioLevel = 0;
    }
    (void)pthread_setname_np(pthread_self(), name);
    long tid = ::syscall(SYS_gettid);
    (void)::setpriority(PRIO_PROCESS, (id_t)tid, niceness);
#ifdef SYS_ioprio_set
    (void)::syscall(SYS_ioprio_set, 1 /* IOPRIO_WHO_PROCESS */, 0, (ioClass << 13) | ioLevel);
#endif
}

struct JobQueue::Impl {
    struct Job {
        std::string key;
        bool essential = false;
        Work work;
        Done done;
    };

    mutable std::mutex mutex;
    std::condition_variable available;
    std::deque<Job> pending;
    std::vector<Done> completed;
    std::function<void()> wake;
    std::atomic<bool> cancel { false };     // do trabalho em execucao
    std::string runningKey;
    bool running = false;
    bool runningEssential = false;
    bool stopping = false;
    std::thread thread;

    void run(ThreadRole role) {
        configureCurrentThread(role);
        std::unique_lock<std::mutex> lock(mutex);
        for (;;) {
            available.wait(lock, [this] { return stopping || !pending.empty(); });
            if (pending.empty()) { return; }
            Job job = std::move(pending.front());
            pending.pop_front();
            running = true;
            runningKey = job.key;
            runningEssential = job.essential;
            cancel = false;
            lock.unlock();

            // Excecoes nao cruzam modulos; um trabalho que falha nao derruba a fila.
            try {
                if (job.work) { job.work(cancel); }
            }
            catch (...) {
            }
            job.work = nullptr;

            lock.lock();
            running = false;
            runningKey.clear();
            if (job.done && !stopping) {
                completed.push_back(std::move(job.done));
                lock.unlock();
                if (wake) { wake(); }
                lock.lock();
            }
        }
    }
};

JobQueue::JobQueue(ThreadRole role, std::function<void()> wake) : impl(new Impl) {
    impl->wake = std::move(wake);
    impl->thread = std::thread([this, role] { impl->run(role); });
}

JobQueue::~JobQueue() {
    {
        std::lock_guard<std::mutex> lock(impl->mutex);
        impl->stopping = true;
        std::deque<Impl::Job> keep;
        for (auto& job : impl->pending) {
            if (job.essential) { keep.push_back(std::move(job)); }
        }
        impl->pending.swap(keep);
        if (impl->running && !impl->runningEssential) { impl->cancel = true; }
    }
    impl->available.notify_all();
    impl->thread.join();
}

void JobQueue::post(std::string key, bool essential, Work work, Done done) {
    {
        std::lock_guard<std::mutex> lock(impl->mutex);
        bool replaced = false;
        if (!key.empty()) {
            for (auto& job : impl->pending) {
                if (job.key != key) { continue; }
                job.essential = job.essential || essential;
                job.work = std::move(work);
                job.done = std::move(done);
                replaced = true;
                break;
            }
        }
        if (!replaced) { impl->pending.push_back({ std::move(key), essential, std::move(work), std::move(done) }); }
    }
    impl->available.notify_one();
}

void JobQueue::cancel(const std::string& key) {
    if (key.empty()) { return; }
    std::lock_guard<std::mutex> lock(impl->mutex);
    for (auto it = impl->pending.begin(); it != impl->pending.end();) {
        it = it->key == key ? impl->pending.erase(it) : it + 1;
    }
    if (impl->running && impl->runningKey == key) { impl->cancel = true; }
}

bool JobQueue::busy() const {
    std::lock_guard<std::mutex> lock(impl->mutex);
    return impl->running || !impl->pending.empty();
}

void JobQueue::drainCompleted() {
    std::vector<Done> ready;
    {
        std::lock_guard<std::mutex> lock(impl->mutex);
        ready.swap(impl->completed);
    }
    for (auto& done : ready) { done(); }
}

}
