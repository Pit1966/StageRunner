// StageRunner - Copyright (C) 2026 Peter Steinmeyer
// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef AUDIOLEVELMETER_H
#define AUDIOLEVELMETER_H

#include <QMutex>
#include <QMutexLocker>
#include <QAtomicInteger>
#include <QVector>
#include <QtGlobal>
#include <cmath>

/**
 * @brief Store position-tagged 10 ms RMS windows for a playback-aligned meter.
 *
 * A fixed ring retains approximately five seconds of measurements. Display
 * queries select the last 20 ms at the requested output position, rather than
 * exposing samples that are still waiting in the audio buffers.
 * @note process() and take() never wait for the mutex. A busy meter drops only
 * measurements; a full ring replaces its oldest entry without delaying audio.
 */
class AudioLevelMeter
{
public:
    /**
     * @brief Allocate and initialize all ring entries once when constructing the meter.
     * @note The vector is never shared or resized, so playback needs no further allocation.
     */
    AudioLevelMeter() : m_windows(Capacity) {}

    /**
     * @brief Measure PCM frames and retain completed windows with their stream positions.
     * @tparam Sample PCM sample type.
     * @tparam Normalize Callable converting a sample to a normalized qreal amplitude.
     * @param samples Interleaved data containing at least frames * channels samples.
     * @param frames Number of complete frames supplied by readData().
     * @param channels Channels per frame; mono is duplicated to both meters.
     * @param sampleRate Sample rate in Hz.
     * @param normalize Sample conversion; must not block or allocate in the audio path.
     * @note Only the first two channels are measured. The stream counter advances
     * even when contention drops a measurement, preserving subsequent timestamps.
     */
    template<typename Sample, typename Normalize>
    void process(const Sample *samples, int frames, int channels, int sampleRate,
                 Normalize normalize)
    {
        if (frames <= 0 || channels <= 0 || sampleRate <= 0)
            return;
        const qint64 firstFrame = m_streamFrames.fetchAndAddRelaxed(frames);
        if (!m_mutex.tryLock())
            return;
        if (m_sampleRate != sampleRate) {
            clear();
            m_sampleRate = sampleRate;
        }
        if (firstFrame != m_nextFrame) {
            // Do not join a partial window across a skipped measurement block.
            m_frames = 0;
            m_energyLeft = 0;
            m_energyRight = 0;
        }
        const int windowFrames = qMax(1, sampleRate / 100);
        for (int frame = 0; frame < frames; ++frame) {
            const qreal left = normalize(samples[frame * channels]);
            const qreal right = channels > 1 ? normalize(samples[frame * channels + 1]) : left;
            m_energyLeft += left * left;
            m_energyRight += right * right;
            if (++m_frames == windowFrames) {
                m_windows[m_writeIndex] = {firstFrame + frame + 1,
                    std::sqrt(m_energyLeft / m_frames), std::sqrt(m_energyRight / m_frames)};
                m_writeIndex = (m_writeIndex + 1) % Capacity;
                m_count = qMin(m_count + 1, Capacity);
                m_frames = 0;
                m_energyLeft = 0;
                m_energyRight = 0;
            }
        }
        m_nextFrame = firstFrame + frames;
        m_mutex.unlock();
    }

    /**
     * @brief Retrieve the highest RMS windows in the 20 ms ending at the display position.
     * @param displayFrame Estimated played frame count, including the manual display offset.
     * @param[out] left Left RMS amplitude; unchanged if the mutex is busy.
     * @param[out] right Right RMS amplitude; unchanged if the mutex is busy.
     * @return True if levels were copied; false if the mutex is busy.
     * @note Future windows are never exposed. Missing or overwritten windows yield
     * zero. History is retained so a stationary playback position keeps its levels.
     */
    bool take(qint64 displayFrame, qreal &left, qreal &right)
    {
        if (!m_mutex.tryLock())
            return false;
        left = 0;
        right = 0;
        const qint64 oldestFrame = displayFrame - qMax(1, m_sampleRate / 50);
        for (int i = 0; i < m_count; ++i) {
            const Window &window = m_windows[(m_writeIndex + Capacity - 1 - i) % Capacity];
            if (window.endFrame <= oldestFrame)
                break;
            if (window.endFrame <= displayFrame) {
                left = qMax(left, window.left);
                right = qMax(right, window.right);
            }
        }
        m_mutex.unlock();
        return true;
    }

    /**
     * @brief Estimate the display position from bytes delivered to Qt and output buffer occupancy.
     * @param deliveredBytes QIODevice::pos(), excluding its unread prefetched bytes.
     * @param bufferBytes Actual Qt output buffer capacity after starting playback.
     * @param freeBytes Currently writable bytes in that buffer.
     * @param frameBytes Bytes per complete audio frame.
     * @param sampleRate Output sample rate in Hz.
     * @param offsetMs Additional delay in milliseconds; negative values advance the display.
     * @return Display frame position; negative positions represent startup delay.
     * @note This estimates Qt buffering, not additional sound-server or hardware latency.
     */
    static qint64 displayFrame(qint64 deliveredBytes, qint64 bufferBytes, qint64 freeBytes,
                              int frameBytes, int sampleRate, int offsetMs)
    {
        if (frameBytes <= 0 || sampleRate <= 0)
            return -1;
        const qint64 capacity = qMax(qint64(0), bufferBytes);
        const qint64 queued = capacity - qBound(qint64(0), freeBytes, capacity);
        const qint64 played = qMax(qint64(0), deliveredBytes - queued) / frameBytes;
        return played - qint64(offsetMs) * sampleRate / 1000;
    }

    /**
     * @brief Discard measurements after a lifecycle change.
     * @param restartStream True only when QIODevice::open() restarts its byte position at zero.
     * @note Waits for the mutex; do not call from the audio read path. Seeking clears
     * history but preserves the stream counter, as the custom seek changes only the file cursor.
     */
    void reset(bool restartStream = false)
    {
        QMutexLocker lock(&m_mutex);
        clear();
        if (restartStream)
            m_streamFrames.storeRelaxed(0);
    }

private:
    /** @brief RMS measurement tagged with the exclusive end frame in the output stream. */
    struct Window
    {
        qint64 endFrame = 0;
        qreal left = 0, right = 0;
    };

    /**
     * @brief Clear measurement history and partial-window state without rewinding the stream.
     * @pre The caller holds m_mutex.
     */
    void clear()
    {
        m_frames = 0;
        m_sampleRate = 0;
        m_writeIndex = 0;
        m_count = 0;
        m_energyLeft = 0;
        m_energyRight = 0;
        m_nextFrame = 0;
    }

    static constexpr int Capacity = 512;
    QMutex m_mutex;
    QVector<Window> m_windows;
    QAtomicInteger<qint64> m_streamFrames {0};
    qint64 m_nextFrame = 0;
    int m_frames = 0, m_sampleRate = 0;
    int m_writeIndex = 0, m_count = 0;
    qreal m_energyLeft = 0, m_energyRight = 0;
};
#endif
