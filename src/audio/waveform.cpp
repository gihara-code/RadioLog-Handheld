#include "audio/waveform.h"

#include "audio/decoder.h"
#include "core/fs_util.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <dirent.h>
#include <sys/time.h>
#include <thread>
#include <unistd.h>

namespace radiolog {
namespace {

constexpr char MAGIC[4] = { 'R', 'L', 'W', 'F' };
constexpr uint32_t FORMAT_VERSION = 1;
constexpr size_t HEADER_BYTES = 4 + 4 + 8 + 8 + 4 + 4;
constexpr const char* SUFFIX = ".rlwf";
constexpr size_t BLOCK = 4096;

// Acumulado de um bin, por canal.
struct Accumulator {
    int low[2] = { 0, 0 }, high[2] = { 0, 0 };
    double squares[2] = { 0.0, 0.0 };
    uint64_t frames = 0;

    void add(const int16_t* p, size_t count, int channels)
    {
        for (int c = 0; c < channels; ++c) {
            int lo = frames ? low[c] : 32767, hi = frames ? high[c] : -32768;
            int64_t sum = 0;
            for (size_t i = 0; i < count; ++i) {
                const int v = p[i * channels + c];
                lo = std::min(lo, v);
                hi = std::max(hi, v);
                sum += int64_t(v) * v;
            }
            if (count) {
                low[c] = lo;
                high[c] = hi;
                squares[c] += double(sum);
            }
        }
        frames += count;
    }

    void merge(const Accumulator& other)
    {
        if (!other.frames)
            return;
        for (int c = 0; c < 2; ++c) {
            low[c] = frames ? std::min(low[c], other.low[c]) : other.low[c];
            high[c] = frames ? std::max(high[c], other.high[c]) : other.high[c];
            squares[c] += other.squares[c];
        }
        frames += other.frames;
    }

    WaveBin bin() const
    {
        WaveBin out;
        if (!frames)
            return out;
        const int lo = std::min(low[0], low[1]), hi = std::max(high[0], high[1]);
        out.min = static_cast<int8_t>(std::floor(lo / 256.0));
        out.max = static_cast<int8_t>(hi >> 8);
        const double rms = std::sqrt(std::max(squares[0], squares[1]) / double(frames));
        out.rms = static_cast<uint8_t>(std::min(127.0, rms * 127.0 / 32767.0 + 0.5));
        return out;
    }
};

class Builder {
public:
    Builder(IDecoder& d, const std::atomic<bool>& c, const std::function<bool()>& m)
        : decoder(d), cancel(c), mayRun(m), channels(d.info().channels), buffer(BLOCK * d.info().channels) { }

    bool cancelled() const { return cancel.load(); }

    // Espera a vez; falso se cancelada.
    bool wait() const
    {
        while (!cancelled() && mayRun && !mayRun())
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        return !cancelled();
    }

    // Le ate count quadros no acumulador; devolve quantos vieram.
    uint64_t consume(Accumulator& into, uint64_t count)
    {
        uint64_t done = 0;
        while (done < count && wait()) {
            const size_t want = static_cast<size_t>(std::min<uint64_t>(BLOCK, count - done));
            const size_t got = decoder.read(buffer.data(), want);
            into.add(buffer.data(), got, channels);
            done += got;
            if (got < want)
                break;
        }
        return done;
    }

private:
    IDecoder& decoder;
    const std::atomic<bool>& cancel;
    const std::function<bool()>& mayRun;
    int channels;
    std::vector<int16_t> buffer;
};

class Publisher {
public:
    explicit Publisher(const std::function<void(WaveformPtr)>& f) : publish(f) { }
    void maybe(const Waveform& waveform)
    {
        const auto now = std::chrono::steady_clock::now();
        if (!publish || now - last < std::chrono::milliseconds(250))
            return;
        last = now;
        publish(std::make_shared<const Waveform>(waveform));
    }

private:
    const std::function<void(WaveformPtr)>& publish;
    std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now();
};

// Total desconhecido: bins de tamanho crescente, juntando aos pares quando
// enchem; no fim estica para BINS.
bool buildUnknownLength(Builder& builder, uint64_t expected, Waveform& out)
{
    uint64_t perBin = std::max<uint64_t>(1, expected / Waveform::BINS);
    std::vector<Accumulator> bins;
    for (;;) {
        Accumulator next;
        const uint64_t got = builder.consume(next, perBin);
        if (builder.cancelled())
            return false;
        if (got)
            bins.push_back(next);
        if (got < perBin)
            break;
        if (bins.size() >= size_t(Waveform::BINS) * 2) {
            for (size_t i = 0; i < bins.size() / 2; ++i) {
                bins[i] = bins[i * 2];
                bins[i].merge(bins[i * 2 + 1]);
            }
            bins.resize(bins.size() / 2);
            perBin *= 2;
        }
    }
    if (bins.empty())
        return false;
    const uint64_t count = bins.size();
    for (uint64_t i = 0; i < Waveform::BINS; ++i) {
        const uint64_t from = i * count / Waveform::BINS;
        const uint64_t to = std::max(from + 1, (i + 1) * count / Waveform::BINS);
        Accumulator merged;
        for (uint64_t j = from; j < to; ++j)
            merged.merge(bins[j]);
        out.bins[i] = merged.bin();
    }
    return true;
}

}

WaveformPtr buildWaveform(const std::string& path, Opt<double> durationHintS, const std::atomic<bool>& cancel,
    const std::function<bool()>& mayRun, const std::function<void(WaveformPtr)>& publish)
{
    Status status;
    const auto decoder = openDecoder(path, durationHintS, status);
    if (!decoder || cancel.load())
        return nullptr;
    const StreamInfo info = decoder->info();
    const uint64_t total = info.totalFrames;

    auto result = std::make_shared<Waveform>();
    result->bins.resize(Waveform::BINS);
    Builder builder(*decoder, cancel, mayRun);
    Publisher publisher(publish);

    if (!total) {
        const double hint = durationHintS ? std::max(0.0, std::min(*durationHintS, 1e7)) : 0.0;
        if (!buildUnknownLength(builder, static_cast<uint64_t>(hint * info.sampleRate), *result))
            return nullptr;
    } else {
        result->sparse = info.cheapSeek && total / Waveform::BINS > uint64_t(info.sampleRate);
        uint64_t position = 0, anyFrames = 0;
        for (int i = 0; i < Waveform::BINS; ++i) {
            const uint64_t from = uint64_t(i) * total / Waveform::BINS;
            const uint64_t to = std::max(from + 1, uint64_t(i + 1) * total / Waveform::BINS);
            if (!builder.wait())
                return nullptr;
            if (i > 0 && to <= position) {
                // Arquivo curtissimo: varios bins no mesmo quadro.
                result->bins[i] = result->bins[i - 1];
            } else {
                Accumulator bin;
                uint64_t count = to - from;
                if (result->sparse) {
                    count = std::min<uint64_t>(count, info.sampleRate);
                    if (!decoder->seek(from))
                        count = 0;
                    position = from;
                }
                const uint64_t got = builder.consume(bin, count);
                if (builder.cancelled())
                    return nullptr;
                position += got;
                anyFrames += got;
                result->bins[i] = bin.bin();
            }
            result->ready = i + 1;
            publisher.maybe(*result);
        }
        if (!anyFrames)
            return nullptr;
    }
    result->ready = Waveform::BINS;
    result->complete = true;
    if (publish)
        publish(result);
    return result;
}

// ---------------------------------------------------------------- cache

namespace {

std::string entryPath(const std::string& directory, const std::string& recordingId)
{
    const std::string name = recordingId + SUFFIX;
    if (recordingId.empty() || !isPlainFileName(name))
        return {};
    return joinPath(directory, name);
}

struct Entry {
    std::string path;
    uint64_t size = 0;
    int64_t mtimeNs = 0;
};

std::vector<Entry> listEntries(const std::string& directory)
{
    std::vector<Entry> out;
    DIR* dir = opendir(directory.c_str());
    if (!dir)
        return out;
    const size_t suffix = std::strlen(SUFFIX);
    while (const dirent* item = readdir(dir)) {
        const std::string name = item->d_name;
        if (name.size() <= suffix || name.compare(name.size() - suffix, suffix, SUFFIX) != 0)
            continue;
        const std::string path = joinPath(directory, name);
        const auto stat = statFile(path);
        if (stat && stat->regular)
            out.push_back({ path, stat->size, stat->mtimeNs });
    }
    closedir(dir);
    return out;
}

template <typename T>
void put(std::string& out, T value)
{
    char bytes[sizeof(T)];
    std::memcpy(bytes, &value, sizeof(T));
    out.append(bytes, sizeof(T));
}

template <typename T>
T get(const char*& in)
{
    T value;
    std::memcpy(&value, in, sizeof(T));
    in += sizeof(T);
    return value;
}

}

WaveformCache::WaveformCache(std::string cacheDir, uint64_t limit)
    : directory(joinPath(cacheDir, "waveforms")), maxBytes(limit) { }

WaveformPtr WaveformCache::load(const WaveformKey& key) const
{
    const std::string path = entryPath(directory, key.recordingId);
    if (path.empty())
        return nullptr;
    const size_t expected = HEADER_BYTES + size_t(Waveform::BINS) * 3;
    const auto data = readFile(path, expected);
    if (!data || data->size() != expected || std::memcmp(data->data(), MAGIC, 4) != 0)
        return nullptr;
    const char* in = data->data() + 4;
    const auto version = get<uint32_t>(in);
    const auto size = get<uint64_t>(in);
    const auto mtime = get<int64_t>(in);
    const auto flags = get<uint32_t>(in);
    const auto bins = get<uint32_t>(in);
    if (version != FORMAT_VERSION || size != key.size || mtime != key.mtimeNs || bins != Waveform::BINS)
        return nullptr;
    auto waveform = std::make_shared<Waveform>();
    waveform->bins.resize(Waveform::BINS);
    for (WaveBin& bin : waveform->bins) {
        bin.min = get<int8_t>(in);
        bin.max = get<int8_t>(in);
        bin.rms = get<uint8_t>(in);
    }
    waveform->ready = Waveform::BINS;
    waveform->complete = true;
    waveform->sparse = (flags & 1) != 0;
    utimes(path.c_str(), nullptr);  // marca o uso, para o descarte
    return waveform;
}

void WaveformCache::store(const WaveformKey& key, const Waveform& waveform)
{
    const std::string path = entryPath(directory, key.recordingId);
    if (path.empty() || !waveform.complete || waveform.bins.size() != size_t(Waveform::BINS))
        return;
    std::string out(MAGIC, 4);
    put<uint32_t>(out, FORMAT_VERSION);
    put<uint64_t>(out, key.size);
    put<int64_t>(out, key.mtimeNs);
    put<uint32_t>(out, waveform.sparse ? 1 : 0);
    put<uint32_t>(out, Waveform::BINS);
    for (const WaveBin& bin : waveform.bins) {
        put(out, bin.min);
        put(out, bin.max);
        put(out, bin.rms);
    }
    // E so cache: falha ao gravar apenas faz refazer depois.
    if (!makeDirectories(directory) || !writeFileAtomic(path, out))
        return;

    std::vector<Entry> entries = listEntries(directory);
    uint64_t total = 0;
    for (const Entry& entry : entries)
        total += entry.size;
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.mtimeNs < b.mtimeNs; });
    for (const Entry& entry : entries) {
        if (total <= maxBytes)
            break;
        if (entry.path != path && unlink(entry.path.c_str()) == 0)
            total -= entry.size;
    }
}

void WaveformCache::remove(const std::string& recordingId)
{
    const std::string path = entryPath(directory, recordingId);
    if (!path.empty())
        unlink(path.c_str());
}

static std::atomic<uint64_t> cacheGeneration{0};

uint64_t WaveformCache::generation() { return cacheGeneration; }

void WaveformCache::clear()
{
    cacheGeneration++;
    for (const Entry& entry : listEntries(directory))
        unlink(entry.path.c_str());
}

uint64_t WaveformCache::bytes() const
{
    uint64_t total = 0;
    for (const Entry& entry : listEntries(directory))
        total += entry.size;
    return total;
}

}
