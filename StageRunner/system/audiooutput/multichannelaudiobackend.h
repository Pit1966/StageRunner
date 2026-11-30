// StageRunner - Copyright (C) 2026 Peter Steinmeyer
// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef MULTICHANNELAUDIOBACKEND_H
#define MULTICHANNELAUDIOBACKEND_H

#include "audioplayer.h"
#include <QAudioDeviceInfo>
#include <QAudioOutput>
#include <QAudioDecoder>

class MultiChannelAudioDevice;

/**
 * @brief Qt 5.15 playback backend with front L/R and surround L/R outputs.
 */
class MultiChannelAudioBackend : public AudioPlayer
{
    Q_OBJECT
public:
    MultiChannelAudioBackend(AudioSlot &slot, const QString &deviceName);
    ~MultiChannelAudioBackend() override;
    /**
     * @brief Identify the multichannel backend.
     * @return AUDIO::OUT_MULTICHANNEL.
     */
    AUDIO::AudioOutputType outputType() const override { return AUDIO::OUT_MULTICHANNEL; }
    bool setSourceFilename(const QString &path, const QString &fxName) override;
    /** Request PCM conversion while preserving the source channel count and sample rate. */
    bool setSourceFilename(const QString &path, const QString &fxName, const QAudioFormat &decodeFormat);
    void start(int loops) override;
    void stop() override;
    void pause(bool paused) override;
    qint64 currentPlayPosUs() const override;
    qint64 currentPlayPosMs() const override;
    bool seekPlayPosMs(qint64 ms) override;
    void setVolume(int volume, int maximum) override;
    void setPanning(int pan, int maximum) override;
    /**
     * @brief Get the last requested volume.
     * @return Volume on the scale passed to setVolume().
     */
    int volume() const override { return m_currentVolume; }
    /**
     * @brief Get the current StageRunner playback status.
     * @return Last recorded audio status.
     */
    AUDIO::AudioStatus state() const override { return m_status; }
    void setAudioBufferSize(int bytes) override;
    void setAudioBufferDurationMs(int milliseconds) override;
    int audioBufferSize() const override;
    void delayedStartEvent() override;

private:
    void processBuffer();
    void tryStart();
    void applyOutputBufferSize();
    void outputStateChanged(QAudio::State state);
    void setStatus(AUDIO::AudioStatus status);
    void fail(const QString &message, AUDIO::AudioErrorType error);
    void processSamples(const QByteArray &samples, quint64 generation);

    MultiChannelAudioDevice *m_device;
    QAudioDecoder *m_decoder = nullptr;
    QAudioOutput *m_output = nullptr;
    QAudioDeviceInfo m_outputDevice;
    AUDIO::AudioStatus m_status = AUDIO::AUDIO_STOPPED;
    bool m_startRequested = false;
    bool m_paused = false;
    bool m_stopping = false;
    int m_bufferSize = 0;
    int m_bufferDurationMs = 0;
    qreal m_volumeGain = 1;
};
#endif
