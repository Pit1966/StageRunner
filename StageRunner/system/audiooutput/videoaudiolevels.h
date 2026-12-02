// StageRunner - Copyright (C) 2026 Peter Steinmeyer
// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VIDEOAUDIOLEVELS_H
#define VIDEOAUDIOLEVELS_H

#include <QAudioBuffer>
#include <array>
#include <cmath>

namespace VideoAudioLevels {
struct Levels {
    std::array<qreal, 4> values {};
    int channels = 2;
};

// Read the player's PCM without changing its playback format or channel layout.
inline Levels measure(const QAudioBuffer &buffer)
{
    Levels result;
    if (!buffer.isValid() || buffer.frameCount() <= 0)
        return result;
    const auto format = buffer.format();
    const int channels = format.channelCount();
    if (channels <= 0 || format.bytesPerSample() <= 0)
        return result;
    int offsets[4] = {0, channels == 1 ? 0 : 1, -1, -1};
    if (format.channelConfig() != QAudioFormat::ChannelConfigUnknown) {
        offsets[0] = format.channelOffset(QAudioFormat::FrontLeft);
        offsets[1] = format.channelOffset(QAudioFormat::FrontRight);
        if (channels == 1) offsets[0] = offsets[1] = 0;
        offsets[2] = format.channelOffset(QAudioFormat::BackLeft);
        offsets[3] = format.channelOffset(QAudioFormat::BackRight);
        if (offsets[2] < 0) offsets[2] = format.channelOffset(QAudioFormat::SideLeft);
        if (offsets[3] < 0) offsets[3] = format.channelOffset(QAudioFormat::SideRight);
    } else if (channels == 4) {
        offsets[2] = 2;
        offsets[3] = 3;
    }
    result.channels = offsets[2] >= 0 || offsets[3] >= 0 ? 4 : 2;
    const auto *data = buffer.constData<char>();
    for (int frame = 0; frame < buffer.frameCount(); ++frame) {
        for (int meter = 0; meter < 4; ++meter) {
            if (offsets[meter] < 0 || offsets[meter] >= channels) continue;
            const qreal value = format.normalizedSampleValue(data +
                frame * format.bytesPerFrame() + offsets[meter] * format.bytesPerSample());
            if (std::isfinite(value)) result.values[meter] += value * value;
        }
    }
    for (auto &value : result.values)
        value = 1.8 * std::sqrt(value / buffer.frameCount());
    return result;
}
}
#endif
