#include "audio/player.h"

#include "audio/decoder.h"
#include "audio/resampler.h"
#include "audio/time_stretch.h"
#include "core/jobs.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace radiolog {
namespace {

constexpr int RATE = IAudioSink::RATE;
constexpr uint64_t CAPACITY = RATE * 3 / 2;     // 1,5 s
constexpr uint64_t HEALTHY = RATE * 3 / 4;
constexpr uint64_t PREFILL = RATE / 5;
constexpr size_t CHUNK = 2048;                  // quadros de entrada por passo

// Um produtor (rl-decode), um consumidor (callback). Cada quadro estereo e um
// atomico, entao descartar e sobrescrever durante uma copia nao e corrida.
class Ring {
public:
    Ring() : data(new std::atomic<uint32_t>[CAPACITY]) { }

    uint64_t written() const { return write.load(std::memory_order_acquire); }
    uint64_t consumed() const
    {
        return std::max(read.load(std::memory_order_acquire), floor.load(std::memory_order_acquire));
    }
    uint64_t available() const
    {
        const uint64_t r = consumed(), w = written();
        return w > r ? w - r : 0;
    }
    uint64_t space() const { return CAPACITY - available(); }
    void discard() { floor.store(written(), std::memory_order_release); }

    void push(const int16_t* stereo, size_t frames)
    {
        const uint64_t w = write.load(std::memory_order_relaxed);
        for (size_t i = 0; i < frames; ++i) {
            const uint32_t packed = uint32_t(uint16_t(stereo[i * 2])) | (uint32_t(uint16_t(stereo[i * 2 + 1])) << 16);
            data[(w + i) % CAPACITY].store(packed, std::memory_order_relaxed);
        }
        write.store(w + frames, std::memory_order_release);
    }

    size_t pull(int16_t* stereo, size_t frames)
    {
        const uint64_t r = consumed(), w = written();
        const size_t n = static_cast<size_t>(std::min<uint64_t>(frames, w > r ? w - r : 0));
        for (size_t i = 0; i < n; ++i) {
            const uint32_t packed = data[(r + i) % CAPACITY].load(std::memory_order_relaxed);
            stereo[i * 2] = static_cast<int16_t>(packed & 0xFFFF);
            stereo[i * 2 + 1] = static_cast<int16_t>(packed >> 16);
        }
        std::fill(stereo + n * 2, stereo + frames * 2, int16_t(0));
        read.store(r + n, std::memory_order_release);
        return n;
    }

private:
    std::unique_ptr<std::atomic<uint32_t>[]> data;
    std::atomic<uint64_t> write { 0 }, read { 0 }, floor { 0 };
};

// Do quadro ringStart em diante o buffer contem o item a partir de fileS.
struct Marker {
    uint64_t ringStart = 0;
    int index = -1;
    std::string recordingId;
    double fileS = 0.0;
    double speed = 1.0;
    Opt<double> durationS;
};

struct Command {
    enum Type { Load, Play, Pause, Toggle, Stop, SeekTo, SeekBy, Next, Previous, Speed, Resume, Quit };
    Type type;
    Command(Type t = Quit, double v = 0.0) : type(t), value(v) { }
    double value;
    std::vector<PlayItem> items;
    int first = 0;
    bool play = false;
};

} // namespace

struct Player::Impl {
    std::unique_ptr<IAudioSink> sink;
    std::function<void()> wake;

    Ring ring;
    std::atomic<bool> expectData { false };     // falta de dados agora e underrun
    std::atomic<uint32_t> underruns { 0 };
    std::atomic<bool> producerDone { false };
    std::atomic<bool> quitting { false };
    std::atomic<int> stateNow { int(PlayState::Stopped) };

    std::mutex commandMutex;
    std::condition_variable commandReady, commandDone;
    std::deque<Command> commands;
    uint64_t posted = 0, handled = 0;

    mutable std::mutex statusMutex;             // nunca tomado pelo callback
    std::deque<Marker> markers;
    std::string error;
    double speed = 1.0;
    double latencyS = 0.0;

    // So a thread de decodificacao.
    std::vector<PlayItem> items;
    std::unique_ptr<IDecoder> decoder;
    std::unique_ptr<TimeStretch> stretch;
    std::unique_ptr<Resampler> resampler;
    std::vector<int16_t> input, stretched, pending;
    size_t pendingOffset = 0;                   // em amostras
    int decodeIndex = -1;
    bool sinkOpen = false, sinkPaused = true;
    // Saida parada ha este tempo e fechada: aberta ela segue puxando silencio
    // (~5 % de um Cortex-A53, medido em docs/benchmarks.md).
    static constexpr std::chrono::seconds IDLE_CLOSE{ 2 };
    std::chrono::steady_clock::time_point idleSince{};

    std::thread thread;

    PlayState state() const { return PlayState(stateNow.load()); }

    void setState(PlayState next)
    {
        if (state() == next)
            return;
        stateNow.store(int(next));
        notify();
    }

    void notify()
    {
        if (wake && !quitting)
            wake();
    }

    void setError(const std::string& text)
    {
        std::lock_guard<std::mutex> lock(statusMutex);
        error = text;
    }

    void post(Command command)
    {
        std::lock_guard<std::mutex> lock(commandMutex);
        // Saltos seguidos: so o ultimo (ou a soma) e executado.
        if (!commands.empty()) {
            Command& last = commands.back();
            const bool lastSeek = last.type == Command::SeekTo || last.type == Command::SeekBy;
            if (lastSeek && command.type == Command::SeekTo) {
                last = std::move(command);
                return;
            }
            if (lastSeek && command.type == Command::SeekBy) {
                last.value += command.value;
                return;
            }
        }
        commands.push_back(std::move(command));
        ++posted;
        commandReady.notify_one();
    }

    // ------------------------------------------------------------ saida

    bool openSink()
    {
        if (sinkOpen && !sink->lost())
            return true;
        closeSink();
        if (!sink)
            return false;
        const Status status = sink->open([this](int16_t* out, size_t frames) {
            if (ring.pull(out, frames) < frames && expectData.load(std::memory_order_relaxed)
                && !producerDone.load(std::memory_order_relaxed))
                underruns.fetch_add(1, std::memory_order_relaxed);
        });
        if (!status) {
            setError(status.message.empty() ? "Saída de áudio indisponível." : status.message);
            return false;
        }
        sinkOpen = true;
        sinkPaused = true;
        sink->setPaused(true);
        idleSince = std::chrono::steady_clock::now();
        const double latency = sink->latencyS();
        std::lock_guard<std::mutex> lock(statusMutex);
        latencyS = latency;
        return true;
    }

    void closeSink()
    {
        expectData = false;
        if (sinkOpen)
            sink->close();
        sinkOpen = false;
        sinkPaused = true;
    }

    void pauseSink(bool paused)
    {
        if (paused)
            expectData = false;
        if (sinkOpen && sinkPaused != paused) {
            sink->setPaused(paused);
            sinkPaused = paused;
            idleSince = std::chrono::steady_clock::now();
        }
    }

    // ------------------------------------------------------------ posicao

    // Marcador e posicao audiveis. Chamar com statusMutex.
    const Marker* audible(double& positionS) const
    {
        if (markers.empty())
            return nullptr;
        uint64_t played = ring.consumed();
        const PlayState now = state();
        if (now != PlayState::Ended) {
            const uint64_t latency = static_cast<uint64_t>(latencyS * RATE);
            played = played > latency ? played - latency : 0;
        }
        const Marker* current = &markers.front();
        for (const Marker& marker : markers)
            if (marker.ringStart <= played)
                current = &marker;
        const uint64_t offset = played > current->ringStart ? played - current->ringStart : 0;
        positionS = current->fileS + double(offset) / RATE * current->speed;
        if (current->durationS) {
            positionS = std::min(positionS, *current->durationS);
            if (now == PlayState::Ended)
                positionS = *current->durationS;
        }
        return current;
    }

    bool where(int& index, double& positionS)
    {
        std::lock_guard<std::mutex> lock(statusMutex);
        const Marker* marker = audible(positionS);
        if (!marker)
            return false;
        index = marker->index;
        return true;
    }

    // ------------------------------------------------------------ fonte

    bool openItem(int index)
    {
        decoder.reset();
        if (index < 0 || index >= int(items.size()))
            return false;
        Status status;
        decoder = openDecoder(items[index].path, items[index].durationHintS, status);
        if (!decoder) {
            setError(status.message);
            return false;
        }
        decodeIndex = index;
        return true;
    }

    // Conversores do formato do arquivo aberto. Se mudou, o resto do antigo
    // vai para tail (emenda entre partes).
    void prepareConverters(std::vector<int16_t>* tail)
    {
        const StreamInfo& info = decoder->info();
        if (resampler && info.sampleRate == sourceRate && info.channels == sourceChannels)
            return;
        if (resampler && tail)
            resampler->flush(*tail);
        sourceRate = info.sampleRate;
        sourceChannels = info.channels;
        resampler = std::make_unique<Resampler>(sourceRate, RATE, sourceChannels);
        stretch = std::make_unique<TimeStretch>(sourceRate, sourceChannels);
    }

    int sourceRate = 0, sourceChannels = 0;

    void addMarker(double fileS, uint64_t ringStart)
    {
        Marker marker;
        marker.ringStart = ringStart;
        marker.index = decodeIndex;
        marker.recordingId = items[decodeIndex].recordingId;
        marker.fileS = fileS;
        const StreamInfo& info = decoder->info();
        if (info.totalFrames)
            marker.durationS = double(info.totalFrames) / info.sampleRate;
        std::lock_guard<std::mutex> lock(statusMutex);
        marker.speed = speed;
        markers.push_back(std::move(marker));
    }

    // Descarta tudo e recomeca no item e posicao dados.
    bool restart(int index, double positionS)
    {
        pauseSink(true);
        ring.discard();
        pending.clear();
        pendingOffset = 0;
        producerDone = false;
        {
            std::lock_guard<std::mutex> lock(statusMutex);
            markers.clear();
        }
        if ((!decoder || decodeIndex != index) && !openItem(index)) {
            decodeIndex = index;    // next/previous partem daqui
            return false;
        }
        prepareConverters(nullptr);
        const StreamInfo& info = decoder->info();
        const double wanted = std::isfinite(positionS) && positionS > 0.0 ? positionS : 0.0;
        uint64_t frame = static_cast<uint64_t>(std::min(wanted, 1e9) * info.sampleRate + 0.5);
        if (info.totalFrames)
            frame = std::min(frame, info.totalFrames);
        if (!decoder->seek(frame)) {
            setError("Não foi possível saltar nesse arquivo.");
            frame = 0;
            decoder->seek(0);
        }
        resampler->reset();
        stretch->reset();
        {
            std::lock_guard<std::mutex> lock(statusMutex);
            stretch->setSpeed(speed);
        }
        addMarker(double(decoder->position()) / info.sampleRate, ring.written());
        return true;
    }

    // Um passo de decodificacao para pending.
    void decodeStep()
    {
        pending.clear();
        pendingOffset = 0;
        input.resize(CHUNK * sourceChannels);
        const size_t got = decoder->read(input.data(), CHUNK);
        double rate;
        {
            std::lock_guard<std::mutex> lock(statusMutex);
            rate = speed;
        }
        if (rate == 1.0) {
            resampler->process(input.data(), got, pending);
        } else {
            stretch->write(input.data(), got);
            if (got < CHUNK)
                stretch->flush();
            stretched.resize(CHUNK * sourceChannels);
            while (const size_t n = stretch->read(stretched.data(), CHUNK))
                resampler->process(stretched.data(), n, pending);
        }
        if (got == CHUNK)
            return;

        // Fim do arquivo: emenda na proxima parte legivel.
        for (int next = decodeIndex + 1; next < int(items.size()); ++next) {
            if (!openItem(next))
                continue;
            prepareConverters(&pending);
            stretch->reset();
            {
                std::lock_guard<std::mutex> lock(statusMutex);
                stretch->setSpeed(speed);
            }
            addMarker(0.0, ring.written() + pending.size() / 2);
            return;
        }
        resampler->flush(pending);
        producerDone = true;
    }

    // Enche o buffer ate pelo menos target quadros (ou acabar o espaco).
    void produce(uint64_t target)
    {
        while (ring.available() < target) {
            if (pendingOffset >= pending.size()) {
                if (producerDone || !decoder || !resampler)
                    return;
                decodeStep();
                if (pending.empty())
                    continue;
            }
            const size_t frames = static_cast<size_t>(
                std::min<uint64_t>((pending.size() - pendingOffset) / 2, ring.space()));
            if (frames == 0)
                return;
            ring.push(pending.data() + pendingOffset, frames);
            pendingOffset += frames * 2;
        }
    }

    bool drained() const { return producerDone && pendingOffset >= pending.size(); }

    // ------------------------------------------------------------ comandos

    void fail()
    {
        pauseSink(true);
        decoder.reset();
        setState(PlayState::Error);
        notify();
    }

    void startAt(int index, double positionS, bool playing)
    {
        if (!restart(index, positionS)) {
            fail();
            return;
        }
        if (!openSink()) {
            setState(PlayState::Error);
            return;
        }
        if (playing) {
            produce(PREFILL);
            setState(PlayState::Playing);
            pauseSink(false);
            expectData = true;
        } else {
            setState(PlayState::Paused);
        }
        notify();
    }

    void setPlaying(bool playing)
    {
        const PlayState now = state();
        if (!playing) {
            if (now == PlayState::Playing || now == PlayState::Loading) {
                pauseSink(true);
                setState(PlayState::Paused);
            }
            return;
        }
        if (items.empty() || now == PlayState::Stopped || now == PlayState::Playing)
            return;
        int index = 0;
        double position = 0.0;
        const bool known = where(index, position);
        if (now == PlayState::Ended) {
            startAt(0, 0.0, true);
        } else if (now == PlayState::Error || !known) {
            setError("");
            startAt(known ? index : std::max(decodeIndex, 0), position, true);
        } else if (openSink()) {
            produce(PREFILL);
            setState(PlayState::Playing);
            pauseSink(false);
            expectData = true;
        } else {
            setState(PlayState::Error);
        }
    }

    void execute(Command& command)
    {
        const PlayState now = state();
        const bool playing = now == PlayState::Playing;
        int index = decodeIndex;
        double position = 0.0;
        const bool known = where(index, position);

        switch (command.type) {
        case Command::Load: {
            items = std::move(command.items);
            decoder.reset();
            resampler.reset();
            stretch.reset();
            setError("");
            underruns = 0;
            if (items.empty()) {
                stopAll();
                break;
            }
            const int first = std::max(0, std::min(command.first, int(items.size()) - 1));
            decodeIndex = first;
            setState(PlayState::Loading);
            startAt(first, command.value, command.play);
            break;
        }
        case Command::Play:
            setPlaying(true);
            break;
        case Command::Pause:
            setPlaying(false);
            break;
        case Command::Toggle:
            setPlaying(!playing);
            break;
        case Command::Stop:
        case Command::Quit:
            stopAll();
            break;
        case Command::SeekTo:
        case Command::SeekBy:
            if (known && now != PlayState::Stopped) {
                const double target = command.type == Command::SeekTo ? command.value : position + command.value;
                startAt(index, target, playing);
            }
            break;
        case Command::Next:
            if (now != PlayState::Stopped && index + 1 < int(items.size()))
                startAt(index + 1, 0.0, playing || now == PlayState::Ended);
            break;
        case Command::Previous:
            // Depois de 3 s volta ao inicio do item; antes disso, ao anterior.
            if (now != PlayState::Stopped && index >= 0)
                startAt(position > 3.0 || index == 0 ? index : index - 1, 0.0, playing || now == PlayState::Ended);
            break;
        case Command::Speed: {
            {
                std::lock_guard<std::mutex> lock(statusMutex);
                if (speed == command.value)
                    break;
                speed = command.value;
            }
            if (known && (playing || now == PlayState::Paused))
                startAt(index, position, playing);
            break;
        }
        case Command::Resume:
            if (known && (playing || now == PlayState::Paused)) {
                closeSink();
                startAt(index, position, false);
            }
            break;
        }
        notify();
    }

    void stopAll()
    {
        closeSink();
        ring.discard();
        pending.clear();
        pendingOffset = 0;
        decoder.reset();
        items.clear();
        decodeIndex = -1;
        producerDone = false;
        {
            std::lock_guard<std::mutex> lock(statusMutex);
            markers.clear();
        }
        setState(PlayState::Stopped);
    }

    void pruneMarkers()
    {
        std::lock_guard<std::mutex> lock(statusMutex);
        const uint64_t latency = static_cast<uint64_t>(latencyS * RATE);
        const uint64_t played = ring.consumed();
        while (markers.size() > 1 && markers[1].ringStart + latency <= played)
            markers.pop_front();
    }

    void service()
    {
        const PlayState now = state();
        if (now == PlayState::Playing) {
            if (sink->lost()) {
                // Dispositivo sumiu: reabre mantendo a posicao.
                int index = 0;
                double position = 0.0;
                if (where(index, position)) {
                    closeSink();
                    startAt(index, position, true);
                }
                return;
            }
            const int before = currentIndex;
            double position = 0.0;
            if (where(currentIndex, position) && before != currentIndex)
                notify();
            pruneMarkers();
            produce(CAPACITY);
            if (drained() && ring.available() == 0) {
                pauseSink(true);
                setState(PlayState::Ended);
                notify();
            }
        } else if (now == PlayState::Paused) {
            produce(CAPACITY);
        }
        if (state() != PlayState::Playing && sinkOpen && std::chrono::steady_clock::now() - idleSince >= IDLE_CLOSE)
            closeSink();
    }

    int currentIndex = -1;

    void run()
    {
        configureCurrentThread(ThreadRole::Decode);
        for (;;) {
            Command command;
            bool have = false;
            {
                std::unique_lock<std::mutex> lock(commandMutex);
                const PlayState now = state();
                const bool full = ring.space() == 0 || drained();
                const auto ready = [this] { return !commands.empty(); };
                if (now == PlayState::Playing)
                    commandReady.wait_for(lock, std::chrono::milliseconds(40), ready);
                else if (now != PlayState::Paused || full) {
                    if (sinkOpen)
                        commandReady.wait_until(lock, idleSince + IDLE_CLOSE, ready);
                    else
                        commandReady.wait(lock, ready);
                }
                if (!commands.empty()) {
                    command = std::move(commands.front());
                    commands.pop_front();
                    have = true;
                }
            }
            if (have) {
                const bool quit = command.type == Command::Quit;
                execute(command);
                {
                    std::lock_guard<std::mutex> lock(commandMutex);
                    ++handled;
                }
                commandDone.notify_all();
                if (quit)
                    return;
                service();      // enche o buffer sem esperar o proximo ciclo
            } else {
                service();
            }
        }
    }
};

Player::Player(std::unique_ptr<IAudioSink> sink, std::function<void()> wake) : impl(std::make_unique<Impl>())
{
    impl->sink = std::move(sink);
    impl->wake = std::move(wake);
    impl->thread = std::thread([this] { impl->run(); });
}

Player::~Player()
{
    impl->quitting = true;
    impl->post({ Command::Quit });
    impl->thread.join();
}

void Player::load(std::vector<PlayItem> items, int first, double positionS, bool play)
{
    Command command(Command::Load, positionS);
    command.items = std::move(items);
    command.first = first;
    command.play = play;
    impl->post(std::move(command));
}
void Player::play() { impl->post({ Command::Play }); }
void Player::pause() { impl->post({ Command::Pause }); }
void Player::toggle() { impl->post({ Command::Toggle }); }

void Player::stop()
{
    impl->post({ Command::Stop });
    std::unique_lock<std::mutex> lock(impl->commandMutex);
    const uint64_t ticket = impl->posted;
    impl->commandDone.wait(lock, [this, ticket] { return impl->handled >= ticket; });
}

void Player::seekTo(double positionS) { impl->post({ Command::SeekTo, positionS }); }
void Player::seekBy(double deltaS) { impl->post({ Command::SeekBy, deltaS }); }
void Player::next() { impl->post({ Command::Next }); }
void Player::previous() { impl->post({ Command::Previous }); }

void Player::setSpeed(double speed)
{
    // Aproxima para um dos valores aceitos.
    double best = 1.0;
    for (double candidate : SPEEDS)
        if (std::fabs(candidate - speed) < std::fabs(best - speed))
            best = candidate;
    impl->post({ Command::Speed, best });
}

void Player::onResume() { impl->post({ Command::Resume }); }

PlayerStatus Player::status() const
{
    PlayerStatus out;
    std::lock_guard<std::mutex> lock(impl->statusMutex);
    out.state = impl->state();
    out.speed = impl->speed;
    out.underruns = impl->underruns.load();
    out.error = impl->error;
    double position = 0.0;
    if (const Marker* marker = impl->audible(position)) {
        out.index = marker->index;
        out.recordingId = marker->recordingId;
        out.positionS = position;
        out.durationS = marker->durationS;
    }
    return out;
}

bool Player::bufferHealthy() const
{
    return impl->state() != PlayState::Playing && impl->state() != PlayState::Loading ? true
        : impl->producerDone || impl->ring.available() >= HEALTHY;
}

}
