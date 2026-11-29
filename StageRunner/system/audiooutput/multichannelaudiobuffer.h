// StageRunner - Copyright (C) 2026 Peter Steinmeyer
// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef MULTICHANNELAUDIOBUFFER_H
#define MULTICHANNELAUDIOBUFFER_H

#include <QAudioFormat>
#include <QString>
#include <limits>

namespace MultiChannelAudio {
/**
 * @brief Align an output buffer request to complete frames or Qt 5 PulseAudio periods.
 * @param requested Requested buffer size in bytes.
 * @param format Output PCM format.
 * @param realm Qt audio plugin identifier.
 * @return Aligned size within the integer limit, or zero to retain the platform default.
 *
 * Qt 5 PulseAudio pulls complete 20 ms periods only. A fractional final
 * period can stall prebuffering because the remaining space is too small
 * for another period. PulseAudio requests use at least two complete periods.
 * @note See Qt 5.15 qaudiooutput_pulse.cpp, open() and userFeed().
 */
inline int outputBufferSize(int requested, const QAudioFormat &format, const QString &realm)
{
    if (requested <= 0 || !format.isValid())
        return 0; // Keep the platform default.
    const qint64 frameBytes = format.bytesPerFrame();
    qint64 quantum = frameBytes;
    qint64 minimum = frameBytes;
    bool usesPulsePeriods = realm.contains(QLatin1String("pulse"), Qt::CaseInsensitive);
#ifdef Q_OS_LINUX
    // Qt also exposes its PulseAudio plugin under the generic "default" key.
    usesPulsePeriods = usesPulsePeriods || realm == QLatin1String("default");
#endif
    if (usesPulsePeriods) {
        quantum = qMax(frameBytes, qint64(format.bytesForDuration(20000)));
        minimum = 2 * quantum;
    }
    const qint64 aligned = ((qMax(qint64(requested), minimum) + quantum - 1) / quantum) * quantum;
    const qint64 maximum = (std::numeric_limits<int>::max() / quantum) * quantum;
    return int(qMin(aligned, maximum));
}
}
#endif
