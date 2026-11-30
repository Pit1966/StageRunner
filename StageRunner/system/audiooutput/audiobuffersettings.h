// StageRunner - Copyright (C) 2026 Peter Steinmeyer
// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef AUDIOBUFFERSETTINGS_H
#define AUDIOBUFFERSETTINGS_H

#include <QAudioFormat>
#include <QtGlobal>

/** @brief Shared duration limits and format-aware conversion for the audio output buffer. */
namespace AudioBufferSettings {
constexpr int DefaultMs = 100;
constexpr int MinimumMs = 1;
constexpr int MaximumMs = 1000;
constexpr int WarningBelowMs = 40;

/**
 * @brief Convert a requested duration to complete PCM frames in the actual output format.
 * @param milliseconds Requested duration, clamped to the supported user range.
 * @param format Actual output PCM format.
 * @return Buffer size in bytes, or zero when the format is not yet known.
 */
inline int bytesForDuration(int milliseconds, const QAudioFormat &format)
{
    if (!format.isValid())
        return 0;
    const int duration = qBound(MinimumMs, milliseconds, MaximumMs);
    const qint64 frames = (qint64(format.sampleRate()) * duration + 999) / 1000;
    return int(frames * format.bytesPerFrame());
}

/**
 * @brief Migrate the former byte setting using the IO-Device's 48 kHz stereo Int16 format.
 * @param bytes Legacy requested size; values below 16384 were ignored in normal operation.
 * @return Rounded-up duration in milliseconds, or the default for formerly ignored values.
 * @note Legacy multichannel files had variable rates; their exact former duration cannot
 * be recovered from a global byte setting without an output format.
 */
inline int legacyDurationMs(int bytes)
{
    if (bytes < 16384)
        return DefaultMs;
    return qBound(MinimumMs, int((qint64(bytes) + 191) / 192), MaximumMs);
}
}
#endif
