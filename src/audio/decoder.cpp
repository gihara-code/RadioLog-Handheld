#include "audio/decoder.h"

#include "audio/file_io.h"

#include <algorithm>
#include <cstring>
#include <vector>

#define DR_WAV_IMPLEMENTATION
#define DR_WAV_NO_STDIO
#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#define DR_FLAC_NO_OGG
#include "dr_flac.h"
#include "dr_mp3.h"
#include "dr_wav.h"

namespace radiolog {
namespace {

size_t readCallback(void* user, void* out, size_t count) { return static_cast<AudioFile*>(user)->read(out, count); }

// ---------------------------------------------------------------- WAV

class WavDecoder final : public IDecoder {
public:
    ~WavDecoder() override
    {
        if (ready)
            drwav_uninit(&wav);
    }

    Status open()
    {
        if (!drwav_init(&wav, readCallback, onSeek, onTell, &file, nullptr))
            return Status::failure("Arquivo WAV danificado ou em formato não suportado.");
        ready = true;
        if (wav.channels < 1 || wav.channels > 2)
            return Status::failure("Áudio com mais de 2 canais não é suportado.");
        if (wav.sampleRate < 1000 || wav.sampleRate > 384000)
            return Status::failure("Taxa de amostragem inválida no arquivo WAV.");

        // Gravacao interrompida: tamanho zero no cabecalho. Vale o do arquivo.
        // (Tamanho maior que o arquivo o proprio dr_wav ja limita.)
        const uint32_t frameBytes = wav.channels * ((wav.bitsPerSample + 7u) / 8u);
        if (wav.dataChunkDataSize == 0 && frameBytes > 0 && file.size() > wav.dataChunkDataPos
            && (wav.translatedFormatTag == DR_WAVE_FORMAT_PCM || wav.translatedFormatTag == DR_WAVE_FORMAT_IEEE_FLOAT)) {
            const uint64_t data = (file.size() - wav.dataChunkDataPos) / frameBytes * frameBytes;
            wav.dataChunkDataSize = data;
            wav.bytesRemaining = data;
            wav.totalPCMFrameCount = data / frameBytes;
            if (!file.seek(static_cast<int64_t>(wav.dataChunkDataPos), 0))
                return Status::failure("Falha ao ler o arquivo WAV.");
        }
        stream.format = AudioFormat::Wav;
        stream.sampleRate = static_cast<int>(wav.sampleRate);
        stream.channels = wav.channels;
        stream.totalFrames = wav.totalPCMFrameCount;
        stream.cheapSeek = true;
        return Status::success();
    }

    const StreamInfo& info() const override { return stream; }

    size_t read(int16_t* out, size_t frames) override
    {
        size_t done = 0;
        while (done < frames) {
            const drwav_uint64 n = drwav_read_pcm_frames_s16(&wav, frames - done, out + done * stream.channels);
            if (n == 0)
                break;
            done += static_cast<size_t>(n);
        }
        cursor += done;
        return done;
    }

    bool seek(uint64_t frame) override
    {
        frame = std::min(frame, stream.totalFrames);
        if (!drwav_seek_to_pcm_frame(&wav, frame))
            return false;
        cursor = frame;
        return true;
    }

    uint64_t position() const override { return cursor; }

    AudioFile file;

private:
    static drwav_bool32 onSeek(void* user, int offset, drwav_seek_origin origin)
    {
        const int from = origin == DRWAV_SEEK_SET ? 0 : origin == DRWAV_SEEK_CUR ? 1 : 2;
        return static_cast<AudioFile*>(user)->seek(offset, from);
    }
    static drwav_bool32 onTell(void* user, drwav_int64* out)
    {
        *out = static_cast<AudioFile*>(user)->tell();
        return *out >= 0;
    }

    drwav wav {};
    StreamInfo stream;
    uint64_t cursor = 0;
    bool ready = false;
};

// ---------------------------------------------------------------- MP3

struct Mp3Header {
    int version = 0;                // bits: 3 = MPEG1, 2 = MPEG2, 0 = MPEG2.5
    int sampleRate = 0;
    int kbps = 0;
    int samples = 0;                // por quadro
    uint32_t length = 0;            // bytes, com padding
};

bool parseMp3Header(const uint8_t* p, Mp3Header& h)
{
    if (p[0] != 0xFF || (p[1] & 0xE0) != 0xE0)
        return false;
    const int version = (p[1] >> 3) & 3;
    const int layer = (p[1] >> 1) & 3;
    const int bitrate = p[2] >> 4;
    const int rate = (p[2] >> 2) & 3;
    if (version == 1 || layer != 1 || bitrate == 0 || bitrate == 15 || rate == 3)
        return false;
    static const int KBPS1[] = { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320 };
    static const int KBPS2[] = { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160 };
    static const int RATES[] = { 44100, 48000, 32000 };
    const bool mpeg1 = version == 3;
    h.version = version;
    h.kbps = mpeg1 ? KBPS1[bitrate] : KBPS2[bitrate];
    h.sampleRate = RATES[rate] >> (mpeg1 ? 0 : version == 2 ? 1 : 2);
    h.samples = mpeg1 ? 1152 : 576;
    h.length = static_cast<uint32_t>((mpeg1 ? 144 : 72) * h.kbps * 1000 / h.sampleRate + ((p[2] >> 1) & 1));
    return true;
}

bool sameStream(const Mp3Header& a, const Mp3Header& b) { return a.version == b.version && a.sampleRate == b.sampleRate; }

// Leitura de cabecalhos com janela, para nao fazer um fread por quadro.
class HeaderReader {
public:
    explicit HeaderReader(AudioFile& f) : file(f) { }
    const uint8_t* at(uint64_t offset)
    {
        if (offset < start || offset + 4 > start + length) {
            length = file.readAt(offset, buffer, sizeof buffer);
            start = offset;
            if (length < 4)
                return nullptr;
        }
        return buffer + (offset - start);
    }
    void invalidate() { length = 0; }

private:
    AudioFile& file;
    uint8_t buffer[16384];
    uint64_t start = 0;
    size_t length = 0;
};

class Mp3Decoder final : public IDecoder {
public:
    Mp3Decoder() : reader(file) { }
    ~Mp3Decoder() override
    {
        if (ready)
            drmp3_uninit(&mp3);
    }

    Status open()
    {
        const Status damaged = Status::failure("Arquivo MP3 danificado ou não reconhecido.");
        if (!drmp3_init(&mp3, readCallback, onSeek, onTell, nullptr, &file, nullptr))
            return damaged;
        ready = true;
        base = mp3.streamStartOffset;
        end = mp3.streamLength != DRMP3_UINT64_MAX && mp3.streamLength > 0 ? mp3.streamLength : file.size();
        delay = mp3.delayInPCMFrames;
        if (mp3.channels < 1 || mp3.channels > 2 || !findFrame(base, 8192, nullptr, base, first))
            return damaged;

        stream.format = AudioFormat::Mp3;
        stream.sampleRate = static_cast<int>(mp3.sampleRate);
        stream.channels = static_cast<int>(mp3.channels);

        const bool tagged = mp3.totalPCMFrameCount != DRMP3_UINT64_MAX;
        const uint64_t tagAudible = tagged && mp3.totalPCMFrameCount > uint64_t(delay) + mp3.paddingInPCMFrames
            ? mp3.totalPCMFrameCount - delay - mp3.paddingInPCMFrames
            : 0;
        cbr = !mp3.isVBR && checkConstantBitrate();
        if (cbr) {
            const uint64_t decoded = frameCount * first.samples;
            stream.totalFrames = decoded > delay ? decoded - delay : 0;
            if (tagAudible)
                stream.totalFrames = std::min(stream.totalFrames, tagAudible);
        } else if (tagAudible) {
            stream.totalFrames = tagAudible;
        } else {
            // Sem quadro Info e sem bitrate constante: so varrendo para saber.
            scanUpTo(UINT64_MAX);
            const uint64_t decoded = scanned * first.samples;
            stream.totalFrames = decoded > delay ? decoded - delay : 0;
        }
        stream.cheapSeek = cbr;
        // A conferencia moveu o arquivo; volta o decodificador ao inicio.
        return drmp3_seek_to_pcm_frame(&mp3, 0) ? Status::success() : damaged;
    }

    const StreamInfo& info() const override { return stream; }

    size_t read(int16_t* out, size_t frames) override
    {
        if (atEnd)
            return 0;
        size_t done = 0;
        while (done < frames) {
            const drmp3_uint64 n = drmp3_read_pcm_frames_s16(&mp3, frames - done, out + done * stream.channels);
            if (n == 0)
                break;
            done += static_cast<size_t>(n);
        }
        cursor += done;
        return done;
    }

    bool seek(uint64_t frame) override
    {
        if (stream.totalFrames)
            frame = std::min(frame, stream.totalFrames);
        cursor = frame;
        atEnd = stream.totalFrames && frame >= stream.totalFrames;
        if (atEnd)
            return true;
        if (frame == 0)
            return drmp3_seek_to_pcm_frame(&mp3, 0) != 0;

        // Um unico ponto de salto, calculado agora: alguns quadros antes do
        // alvo para o reservatorio de bits do layer III.
        const uint64_t internal = frame + delay;
        const uint64_t target = internal / first.samples;
        uint64_t lead = std::min<uint64_t>(target, LEAD_FRAMES);
        uint64_t offset = base;
        if (target > lead && !offsetOfFrame(target - lead, offset)) {
            atEnd = true;
            return true;
        }
        reader.invalidate();
        point.seekPosInBytes = offset;
        point.pcmFrameIndex = internal;
        point.mp3FramesToDiscard = static_cast<drmp3_uint16>(lead);
        point.pcmFramesToDiscard = static_cast<drmp3_uint16>(internal - target * first.samples);
        drmp3_bind_seek_table(&mp3, 1, &point);
        if (!drmp3_seek_to_pcm_frame(&mp3, frame))
            atEnd = true;           // alem do fim real
        return true;
    }

    uint64_t position() const override { return cursor; }

    AudioFile file;

private:
    static constexpr uint64_t LEAD_FRAMES = 10;
    static constexpr uint64_t CHECKPOINT = 32;

    static drmp3_bool32 onSeek(void* user, int offset, drmp3_seek_origin origin)
    {
        const int from = origin == DRMP3_SEEK_SET ? 0 : origin == DRMP3_SEEK_CUR ? 1 : 2;
        return static_cast<AudioFile*>(user)->seek(offset, from);
    }
    static drmp3_bool32 onTell(void* user, drmp3_int64* out)
    {
        *out = static_cast<AudioFile*>(user)->tell();
        return *out >= 0;
    }

    // Primeiro quadro em [from, from + window) seguido de outro quadro valido
    // (ou do fim do fluxo).
    bool findFrame(uint64_t from, uint32_t window, const Mp3Header* like, uint64_t& offset, Mp3Header& header)
    {
        for (uint64_t at = from; at < from + window && at + 4 <= end; ++at) {
            const uint8_t* p = reader.at(at);
            if (!p)
                return false;
            Mp3Header h;
            if (!parseMp3Header(p, h) || (like && !sameStream(h, *like)))
                continue;
            const uint64_t next = at + h.length;
            if (next + 4 <= end) {
                const uint8_t* q = reader.at(next);
                Mp3Header after;
                if (!q || !parseMp3Header(q, after) || !sameStream(after, h))
                    continue;
            }
            offset = at;
            header = h;
            return true;
        }
        return false;
    }

    // Posicao teorica do quadro k em CBR (o padding do LAME oscila 1 byte).
    uint64_t cbrEstimate(uint64_t k) const
    {
        const uint64_t perKilo = uint64_t(first.samples / 8) * first.kbps * 1000;
        return base + k * perKilo / first.sampleRate;
    }

    bool cbrFrame(uint64_t k, uint64_t& offset)
    {
        const uint64_t estimate = cbrEstimate(k);
        const uint64_t from = estimate >= base + 4 ? estimate - 4 : base;
        Mp3Header h;
        return findFrame(from, 9, &first, offset, h) && h.kbps == first.kbps;
    }

    // Confere tres posicoes e conta os quadros inteiros.
    bool checkConstantBitrate()
    {
        const uint64_t perFrame = uint64_t(first.samples / 8) * first.kbps * 1000;
        const uint64_t estimate = (end - base + 2) * first.sampleRate / perFrame;
        if (estimate < 16)
            return false;
        uint64_t offset = 0;
        for (uint64_t k : { estimate / 4, estimate / 2, estimate - 3 })
            if (!cbrFrame(k, offset))
                return false;
        frameCount = estimate - 3;
        Mp3Header h;
        while (offset + 4 <= end) {
            const uint8_t* p = reader.at(offset);
            if (!p || !parseMp3Header(p, h) || !sameStream(h, first) || offset + h.length > end)
                break;
            offset += h.length;
            ++frameCount;
        }
        return true;
    }

    // VBR: percorre cabecalhos so ate onde for pedido, guardando marcos.
    void scanUpTo(uint64_t frame)
    {
        if (scanned == 0)
            scanPosition = base;
        while (!scanDone && scanned <= frame) {
            const uint8_t* p = scanPosition + 4 <= end ? reader.at(scanPosition) : nullptr;
            if (!p) {
                scanDone = true;
                break;
            }
            Mp3Header h;
            if (!parseMp3Header(p, h) || !sameStream(h, first)) {
                ++scanPosition;     // lixo entre quadros
                continue;
            }
            if (scanPosition + h.length > end) {
                scanDone = true;
                break;
            }
            if (scanned % CHECKPOINT == 0)
                checkpoints.push_back(scanPosition);
            scanPosition += h.length;
            ++scanned;
        }
    }

    bool offsetOfFrame(uint64_t k, uint64_t& offset)
    {
        reader.invalidate();
        if (cbr)
            return k < frameCount && cbrFrame(k, offset);
        scanUpTo(k);
        if (k >= scanned)
            return false;
        offset = checkpoints[k / CHECKPOINT];
        for (uint64_t i = 0; i < k % CHECKPOINT;) {
            const uint8_t* p = reader.at(offset);
            Mp3Header h;
            if (!p)
                return false;
            if (!parseMp3Header(p, h) || !sameStream(h, first)) {
                ++offset;
                continue;
            }
            offset += h.length;
            ++i;
        }
        return true;
    }

    drmp3 mp3 {};
    drmp3_seek_point point {};
    HeaderReader reader;
    Mp3Header first;
    StreamInfo stream;
    uint64_t base = 0, end = 0, cursor = 0, frameCount = 0;
    uint64_t scanPosition = 0, scanned = 0;
    std::vector<uint64_t> checkpoints;
    uint32_t delay = 0;
    bool ready = false, cbr = false, atEnd = false, scanDone = false;
};

// ---------------------------------------------------------------- FLAC

uint8_t crc8(const uint8_t* p, size_t n)
{
    uint8_t crc = 0;
    while (n--) {
        crc ^= *p++;
        for (int i = 0; i < 8; ++i)
            crc = static_cast<uint8_t>(crc & 0x80 ? (crc << 1) ^ 0x07 : crc << 1);
    }
    return crc;
}

// Cabecalho de quadro FLAC valido (CRC-8): devolve a amostra onde ele termina.
bool flacFrameEnd(const uint8_t* p, size_t available, uint32_t fixedBlock, uint64_t& endSample)
{
    if (available < 6 || p[0] != 0xFF || (p[1] & 0xFE) != 0xF8)
        return false;
    const int blockCode = p[2] >> 4, rateCode = p[2] & 15;
    if (blockCode == 0 || rateCode == 15 || (p[3] & 1) || (p[3] >> 4) > 10)
        return false;
    size_t n = 4;
    uint64_t number = p[n++];
    if (number & 0x80) {
        int extra = 0;
        while (extra < 7 && (number & (0x40u >> extra)))
            ++extra;
        if (extra < 1 || extra > 6 || n + extra >= available)
            return false;
        number &= 0x3Fu >> extra;
        for (int i = 0; i < extra; ++i, ++n) {
            if ((p[n] & 0xC0) != 0x80)
                return false;
            number = (number << 6) | (p[n] & 0x3F);
        }
    }
    // 6 e 7: o tamanho vem depois do numero do quadro.
    uint32_t block = blockCode == 1 ? 192u : blockCode <= 5 ? 576u << (blockCode - 2)
        : blockCode >= 8 ? 256u << (blockCode - 8) : 0u;
    const size_t blockBytes = blockCode == 6 ? 1 : blockCode == 7 ? 2 : 0;
    const size_t rateBytes = rateCode == 12 ? 1 : rateCode > 12 ? 2 : 0;
    if (n + blockBytes + rateBytes >= available)
        return false;
    if (blockBytes) {
        block = p[n++];
        if (blockBytes == 2)
            block = (block << 8) | p[n++];
        ++block;
    }
    n += rateBytes;
    if (crc8(p, n) != p[n])
        return false;
    endSample = ((p[1] & 1) ? number : number * fixedBlock) + block;
    return true;
}

class FlacDecoder final : public IDecoder {
public:
    ~FlacDecoder() override
    {
        if (flac)
            drflac_close(flac);
    }

    Status open()
    {
        flac = drflac_open(readCallback, onSeek, onTell, &file, nullptr);
        if (!flac)
            return Status::failure("Arquivo FLAC danificado ou não reconhecido.");
        if (flac->channels < 1 || flac->channels > 2)
            return Status::failure("Áudio com mais de 2 canais não é suportado.");
        stream.format = AudioFormat::Flac;
        stream.sampleRate = static_cast<int>(flac->sampleRate);
        stream.channels = flac->channels;
        stream.totalFrames = flac->totalPCMFrameCount;
        return Status::success();
    }

    const StreamInfo& info() const override { return stream; }

    size_t read(int16_t* out, size_t frames) override
    {
        if (atEnd)
            return 0;
        size_t done = 0;
        while (done < frames) {
            const drflac_uint64 n = drflac_read_pcm_frames_s16(flac, frames - done, out + done * stream.channels);
            if (n == 0)
                break;
            done += static_cast<size_t>(n);
        }
        cursor += done;
        return done;
    }

    bool seek(uint64_t frame) override
    {
        if (stream.totalFrames == 0 && !tailSearched)
            estimateTotal();
        const uint64_t total = flac->totalPCMFrameCount;
        if (total)
            frame = std::min<uint64_t>(frame, total);
        atEnd = total && frame >= total;
        cursor = frame;
        if (atEnd)
            return true;
        if (!drflac_seek_to_pcm_frame(flac, frame))
            atEnd = true;
        return true;
    }

    uint64_t position() const override { return cursor; }

    AudioFile file;

private:
    static drflac_bool32 onSeek(void* user, int offset, drflac_seek_origin origin)
    {
        const int from = origin == DRFLAC_SEEK_SET ? 0 : origin == DRFLAC_SEEK_CUR ? 1 : 2;
        return static_cast<AudioFile*>(user)->seek(offset, from);
    }
    static drflac_bool32 onTell(void* user, drflac_int64* out)
    {
        *out = static_cast<AudioFile*>(user)->tell();
        return *out >= 0;
    }

    // Sem total (gravacao interrompida) o dr_flac so salta varrendo tudo. O
    // ultimo cabecalho do arquivo da o total para a busca binaria.
    void estimateTotal()
    {
        tailSearched = true;
        const int64_t resume = file.tell();
        std::vector<uint8_t> tail(static_cast<size_t>(std::min<uint64_t>(file.size(), 256u << 10)));
        const size_t got = file.readAt(file.size() - tail.size(), tail.data(), tail.size());
        for (size_t i = got; i-- > 0;) {
            uint64_t endSample = 0;
            if (flacFrameEnd(tail.data() + i, got - i, flac->maxBlockSizeInPCMFrames, endSample)) {
                flac->totalPCMFrameCount = endSample;   // so interno: info() segue 0
                break;
            }
        }
        file.seek(resume, 0);
    }

    drflac* flac = nullptr;
    StreamInfo stream;
    uint64_t cursor = 0;
    bool atEnd = false, tailSearched = false;
};

template <typename T>
std::unique_ptr<IDecoder> openAs(const std::string& path, Status& status)
{
    auto decoder = std::make_unique<T>();
    if (!decoder->file.open(path)) {
        status = Status::failure("Não foi possível abrir o arquivo de áudio.");
        return nullptr;
    }
    status = decoder->open();
    if (!status)
        return nullptr;
    return decoder;
}

} // namespace

std::unique_ptr<IDecoder> openDecoder(const std::string& path, Opt<double>, Status& status)
{
    // durationHintS: StreamInfo so traz o que o arquivo garante; quem exibe ou
    // desenha usa a dica por conta propria.
    uint8_t head[4096];
    size_t got = 0;
    uint64_t skip = 0;
    {
        AudioFile file;
        if (!file.open(path)) {
            status = Status::failure("Arquivo de áudio não encontrado ou sem permissão de leitura.");
            return nullptr;
        }
        if (file.size() == 0) {
            status = Status::failure("Arquivo de áudio vazio.");
            return nullptr;
        }
        got = file.readAt(0, head, sizeof head);
        if (got >= 10 && std::memcmp(head, "ID3", 3) == 0) {
            skip = 10 + ((uint64_t(head[6] & 0x7F) << 21) | ((head[7] & 0x7F) << 14) | ((head[8] & 0x7F) << 7)
                            | (head[9] & 0x7F));
            got = file.readAt(skip, head, sizeof head);
        }
    }

    const auto is = [&](size_t at, const char* magic) { return got >= at + 4 && std::memcmp(head + at, magic, 4) == 0; };
    if ((is(0, "RIFF") || is(0, "RF64")) && is(8, "WAVE"))
        return openAs<WavDecoder>(path, status);
    if (is(0, "fLaC"))
        return openAs<FlacDecoder>(path, status);
    for (size_t i = 0; i + 4 <= got; ++i) {
        Mp3Header h, next;
        if (!parseMp3Header(head + i, h))
            continue;
        const size_t after = i + h.length;
        if (after + 4 > got || (parseMp3Header(head + after, next) && sameStream(h, next)))
            return openAs<Mp3Decoder>(path, status);
    }
    status = Status::failure("Formato de áudio não reconhecido.");
    return nullptr;
}

}
