#pragma once

// Interno ao modulo de audio: leitura com offsets de 64 bits e callbacks no
// formato dos dr_libs (origem: 0 = inicio, 1 = atual, 2 = fim).

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <sys/types.h>

namespace radiolog {

class AudioFile {
public:
    AudioFile() = default;
    AudioFile(const AudioFile&) = delete;
    AudioFile& operator=(const AudioFile&) = delete;
    ~AudioFile()
    {
        if (handle)
            std::fclose(handle);
    }

    bool open(const std::string& path)
    {
        handle = std::fopen(path.c_str(), "rbe");
        if (!handle)
            return false;
        if (fseeko(handle, 0, SEEK_END) != 0)
            return false;
        const off_t end = ftello(handle);
        if (end < 0)
            return false;
        bytes = static_cast<uint64_t>(end);
        return fseeko(handle, 0, SEEK_SET) == 0;
    }

    uint64_t size() const { return bytes; }
    size_t read(void* out, size_t count) { return std::fread(out, 1, count, handle); }
    bool seek(int64_t offset, int origin)
    {
        const int whence = origin == 0 ? SEEK_SET : origin == 1 ? SEEK_CUR : SEEK_END;
        return fseeko(handle, static_cast<off_t>(offset), whence) == 0;
    }
    int64_t tell() { return static_cast<int64_t>(ftello(handle)); }
    size_t readAt(uint64_t offset, void* out, size_t count)
    {
        return seek(static_cast<int64_t>(offset), 0) ? read(out, count) : 0;
    }

private:
    std::FILE* handle = nullptr;
    uint64_t bytes = 0;
};

}
