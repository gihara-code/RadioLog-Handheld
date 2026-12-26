#include "audio/time_stretch.h"

extern "C" {
#include "sonic.h"
}

#include <algorithm>

namespace radiolog {

struct TimeStretch::Impl {
    sonicStream stream = nullptr;
    int sampleRate = 0, channels = 0;
    double speed = 1.0;

    void create()
    {
        stream = sonicCreateStream(sampleRate, channels);
        if (stream)
            sonicSetSpeed(stream, static_cast<float>(speed));
    }
};

TimeStretch::TimeStretch(int sampleRate, int channels) : impl(std::make_unique<Impl>())
{
    impl->sampleRate = sampleRate;
    impl->channels = channels;
    impl->create();
}

TimeStretch::~TimeStretch()
{
    if (impl->stream)
        sonicDestroyStream(impl->stream);
}

void TimeStretch::setSpeed(double speed)
{
    impl->speed = speed;
    if (impl->stream)
        sonicSetSpeed(impl->stream, static_cast<float>(speed));
}

void TimeStretch::write(const int16_t* interleaved, size_t frames)
{
    // A assinatura do sonic nao e const, mas ele so copia.
    if (impl->stream && frames)
        sonicWriteShortToStream(impl->stream, const_cast<int16_t*>(interleaved), static_cast<int>(frames));
}

size_t TimeStretch::read(int16_t* interleaved, size_t maxFrames)
{
    if (!impl->stream || !maxFrames)
        return 0;
    const int n = sonicReadShortFromStream(impl->stream, interleaved, static_cast<int>(std::min<size_t>(maxFrames, 1 << 20)));
    return n > 0 ? static_cast<size_t>(n) : 0;
}

void TimeStretch::flush()
{
    if (impl->stream)
        sonicFlushStream(impl->stream);
}

void TimeStretch::reset()
{
    if (impl->stream)
        sonicDestroyStream(impl->stream);
    impl->create();
}

}
