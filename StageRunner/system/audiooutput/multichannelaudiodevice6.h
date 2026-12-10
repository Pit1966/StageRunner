// StageRunner - Copyright (C) 2026 Peter Steinmeyer
// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef MULTICHANNELAUDIODEVICE6_H
#define MULTICHANNELAUDIODEVICE6_H

#include "audiolevelmeter.h"
#include "system/commandsystem.h"
#include "tool/fftrealfixlenwrapper.h"
#include "tool/frqspectrum.h"
#include <QAudioBuffer>
#include <QAudioDecoder>
#include <QIODevice>
#include <QMutex>

/**
 * @brief Decode, buffer and analyze four-channel PCM for the Qt 6 audio output.
 *
 * Input uses Qt speaker-position metadata when available.
 * Stored and output frames are interleaved FL, FR, surround L/R in native-endian signed 16-bit PCM.
 * @note Known speaker positions select front and back/side surround pairs;
 * sources without position metadata use the standard channel order.
 */
class MultiChannelAudioDevice : public QIODevice
{
    Q_OBJECT
public:
    explicit MultiChannelAudioDevice(QObject *parent = nullptr);
    ~MultiChannelAudioDevice() override;
    bool setSourceFilename(const QString &path);
    void start(int loops = 1);
    void stop();
    bool hasSource() const;
    bool isDecodingFinished() const;
    AUDIO::AudioErrorType audioError() const { return m_audioError; }
    const QString &lastErrorText() const { return m_lastErrorText; }
    void setFFTEnabled(bool enabled);
    bool isFFTEnabled() const { return m_fftEnabled.loadRelaxed(); }
    void takeVuLevels(qint64 displayFrame, qreal &fl, qreal &fr, qreal &sl, qreal &sr);
    void resetVuLevel(bool restartStream = false);
    qint64 deliveredBytes() const;
    /**
     * @brief Identify the device as a sequential stream.
     * @return Always true; use seekMs() for audio position changes.
     */
    bool isSequential() const override { return true; }
    /**
     * @brief Accept a sink transport reset without seeking the audio file.
     * @note Qt's PulseAudio sink resets its source when closing. This unbuffered
     * sequential device has no QIODevice read-ahead to discard; file position
     * changes are handled explicitly by seekMs() and resetAudio().
     */
    bool reset() override { return true; }
    qint64 bytesAvailable() const override;
    bool atEnd() const override;
    bool readyForPlayback(qint64 minimumBytes) const;
    void resetAudio();
    static bool validateSourceLayout(const QString &path, QString *error);
    bool appendBuffer(const QAudioBuffer &buffer, QString *error);
    void finishDecoding();
    QAudioFormat audioFormat() const;
    static QAudioFormat outputFormatForSource(const QAudioFormat &source);
	void setAudioFormat(const QAudioFormat &format);
    void setLoopCount(int loops);
    void setPanning(int pan, int maxPan);
    bool seekMs(qint64 ms);
    qint64 positionUs() const;
    int currentLoop() const;

signals:
    // Delivered synchronously before the first block is appended, so the backend
    // can validate and prepare its sink, or stop decoding on an output error.
    void outputFormatReady(const QAudioFormat &format, int sourceChannels);
    void audioDurationDetected(qint64 ms);
    void decodingFinished();
    void audioErrorOccurred();
    void frqSpectrumChanged(FrqSpectrum *spectrum);
    /**
     * @brief Report samples supplied to the output for queued FFT processing when enabled.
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
private slots:
    void onDecoderBufferReady();
    void onDecoderFinished();
    void onDecoderError(QAudioDecoder::Error error);
    void onDecoderDurationChanged(qint64 milliseconds);
    void onSamplesRead(const QByteArray &samples, quint64 generation);

private:
    void fail(const QString &message);
    QAudioDecoder *m_decoder;
    bool m_stopping = true;
    AUDIO::AudioErrorType m_audioError = AUDIO::AUDIO_ERR_NONE;
    QString m_lastErrorText;
    AudioLevelMeter m_frontMeter;
    AudioLevelMeter m_surroundMeter;
    QAtomicInteger<int> m_fftEnabled {0};
    FFTRealFixLenWrapper m_leftFFT;
    FFTRealFixLenWrapper m_rightFFT;
    FrqSpectrum m_leftSpectrum;
    FrqSpectrum m_rightSpectrum;
    qint64 m_deliveredBytes = 0;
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
