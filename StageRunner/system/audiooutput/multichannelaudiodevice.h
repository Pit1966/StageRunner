// StageRunner - Copyright (C) 2026 Peter Steinmeyer
// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef MULTICHANNELAUDIODEVICE_H
#define MULTICHANNELAUDIODEVICE_H

#include <QAudioBuffer>
#include <QIODevice>
#include <QMutex>

/**
 * @brief Buffered four-channel PCM source for the Qt 5 audio output.
 *
 * Input uses the standard order FL, FR, optional FC/LFE, surround L/R.
 * Stored and output frames are interleaved FL, FR, surround L/R in S16LE.
 * @note Qt 5 QAudioFormat carries no speaker mask; nonstandard layouts are not supported.
 */
class MultiChannelAudioDevice : public QIODevice
{
    Q_OBJECT
public:
    explicit MultiChannelAudioDevice(QObject *parent = nullptr);
    /**
     * @brief Identify the device as a sequential stream.
     * @return Always true; use seekMs() for audio position changes.
     */
    bool isSequential() const override { return true; }
    qint64 bytesAvailable() const override;
    bool atEnd() const override;
    bool readyForPlayback(qint64 minimumBytes) const;
    void resetAudio();
    static bool validateSourceLayout(const QString &path, QString *error);
    bool appendBuffer(const QAudioBuffer &buffer, QString *error);
    void finishDecoding();
    QAudioFormat audioFormat() const;
    void setLoopCount(int loops);
    void setPanning(int pan, int maxPan);
    bool seekMs(qint64 ms);
    qint64 positionUs() const;
    int currentLoop() const;

signals:
    /**
     * @brief Report samples supplied to the output for queued level and FFT processing.
     * @param samples Value copy of the PCM block; the original destination belongs to the output thread.
     * @param generation Identifier of the source that supplied this block.
     */
    void samplesRead(QByteArray samples, quint64 generation);

public:
    quint64 generation() const;
protected:
    qint64 readData(char *data, qint64 maxlen) override;
    /**
     * @brief Reject writes to this read-only audio device.
     * @return Always -1.
     */
    qint64 writeData(const char *, qint64) override { return -1; }
private:
    mutable QMutex m_mutex;
    QByteArray m_pcm;
    QAudioFormat m_sourceFormat;
    QAudioFormat m_format;
    qint64 m_position = 0;
    qint64 m_pendingSeekMs = 0;
    int m_loopTarget = 1;
    int m_loop = 1;
    bool m_finished = false;
    qreal m_leftGain = 1;
    qreal m_rightGain = 1;
    quint64 m_generation = 0;
};
#endif
