// StageRunner - Copyright (C) 2026 Peter Steinmeyer
// SPDX-License-Identifier: GPL-2.0-or-later
#include "multichannelaudiodevice6.h"
#include <QAudio>
#include <QFile>
#include <QUrl>
#include <QtEndian>
#include <cmath>
#include <cstring>
#include <limits>

namespace {
constexpr int FrameBytes = 4 * sizeof(qint16);
qreal normalizedSample(qint16 value) { return qreal(value) / 32768.0; }

/**
 * @brief Convert one supported PCM sample to signed 16-bit audio.
 * @param data Pointer to the encoded sample.
 * @param format Source sample format and byte order.
 * @return Converted sample; nonfinite floating-point values produce silence.
 */
qint16 sample16(const uchar *data, const QAudioFormat &format)
{
    switch (format.sampleFormat()) {
    case QAudioFormat::UInt8:
        return (int(*data) - 128) * 256;
    case QAudioFormat::Int16:
        return qFromUnaligned<qint16>(data);
    case QAudioFormat::Int32:
        return qint16(qFromUnaligned<qint32>(data) >> 16);
    case QAudioFormat::Float: {
        const float value = qFromUnaligned<float>(data);
        if (!std::isfinite(value))
            return 0;
        return qint16(qBound(-32768, qRound(qBound(-1.0f, value, 1.0f) * 32768.0), 32767));
    }
    default:
        return 0;
    }
}
}

/**
 * @brief Open an unbuffered, read-only device for four-channel PCM output.
 * @param parent Parent QObject.
 */
MultiChannelAudioDevice::MultiChannelAudioDevice(QObject *parent) : QIODevice(parent), m_decoder(new QAudioDecoder(this))
{
    connect(m_decoder, &QAudioDecoder::bufferReady, this, &MultiChannelAudioDevice::onDecoderBufferReady);
    connect(m_decoder, &QAudioDecoder::finished, this, &MultiChannelAudioDevice::onDecoderFinished);
    connect(m_decoder, QOverload<QAudioDecoder::Error>::of(&QAudioDecoder::error),
            this, &MultiChannelAudioDevice::onDecoderError);
    connect(m_decoder, &QAudioDecoder::durationChanged, this, &MultiChannelAudioDevice::onDecoderDurationChanged);
    connect(this, &MultiChannelAudioDevice::samplesRead, this, &MultiChannelAudioDevice::onSamplesRead, Qt::QueuedConnection);
    open(QIODevice::ReadOnly | QIODevice::Unbuffered);
}

MultiChannelAudioDevice::~MultiChannelAudioDevice()
{
    m_decoder->disconnect(this);
    stop();
}

/** @brief Prepare a new source; start() starts asynchronous decoding. */
bool MultiChannelAudioDevice::setSourceFilename(const QString &path)
{
    stop();
    resetAudio();
    m_audioError = AUDIO::AUDIO_ERR_NONE;
    m_lastErrorText.clear();
    m_decoder->setSource(QUrl());
    QString error;
    if (!validateSourceLayout(path, &error)) {
        fail(error);
        return false;
    }
    m_decoder->setSource(QUrl::fromLocalFile(path));
    // Keep source channels intact so center/LFE can be discarded explicitly.
    m_decoder->setAudioFormat(QAudioFormat());
    return true;
}

void MultiChannelAudioDevice::start(int loops)
{
    if (!hasSource() || m_audioError != AUDIO::AUDIO_ERR_NONE)
        return;
    stop();
    resetAudio();
    setLoopCount(loops);
    m_stopping = false;
    m_decoder->start();
}

void MultiChannelAudioDevice::stop()
{
    m_stopping = true;
    m_decoder->stop();
    finishDecoding();
    {
        QMutexLocker lock(&m_mutex);
        ++m_generation;
    }
    resetVuLevel();
    m_leftFFT.clearBuffer();
    m_rightFFT.clearBuffer();
}

bool MultiChannelAudioDevice::hasSource() const { return !m_decoder->source().isEmpty(); }

bool MultiChannelAudioDevice::isDecodingFinished() const
{
    QMutexLocker lock(&m_mutex);
    return m_finished;
}

/** @brief Prepare output before converting and storing each decoded block. */
void MultiChannelAudioDevice::onDecoderBufferReady()
{
    if (m_stopping || m_audioError != AUDIO::AUDIO_ERR_NONE)
        return;
    const QAudioBuffer buffer = m_decoder->read();
    if (!buffer.isValid() || !buffer.format().isValid()) {
        fail(tr("Invalid decoded audio buffer."));
        return;
    }
    if (!audioFormat().isValid()) {
        const QAudioFormat format = outputFormatForSource(buffer.format());
        setAudioFormat(format);
        emit outputFormatReady(format, buffer.format().channelCount());
        if (m_stopping || m_audioError != AUDIO::AUDIO_ERR_NONE)
            return;
    }
    QString error;
    if (!appendBuffer(buffer, &error))
        fail(error);
}

void MultiChannelAudioDevice::onDecoderFinished()
{
    if (m_stopping || m_audioError != AUDIO::AUDIO_ERR_NONE)
        return;
    finishDecoding();
    if (!audioFormat().isValid()) {
        fail(tr("The audio file contains no decodable audio frames."));
        return;
    }
    emit decodingFinished();
}

void MultiChannelAudioDevice::onDecoderError(QAudioDecoder::Error error)
{
    if (error != QAudioDecoder::NoError && !m_stopping)
        fail(m_decoder->errorString());
}

void MultiChannelAudioDevice::onDecoderDurationChanged(qint64 milliseconds)
{
    if (!m_stopping && milliseconds > 0)
        emit audioDurationDetected(milliseconds);
}

void MultiChannelAudioDevice::fail(const QString &message)
{
    m_audioError = AUDIO::AUDIO_ERR_DECODER;
    m_lastErrorText = message;
    stop();
    emit audioErrorOccurred();
}

/**
 * @brief Clear decoded data and reset format, position and loop state.
 * @note Advances the source generation so queued samples from the previous source can be ignored.
 */
void MultiChannelAudioDevice::resetAudio()
{
    resetVuLevel(true);
    m_leftFFT.clearBuffer();
    m_rightFFT.clearBuffer();
    QMutexLocker lock(&m_mutex);
    m_pcm.clear();
    m_deliveredBytes = 0;
    m_sourceFormat = QAudioFormat();
    m_format = QAudioFormat();
    m_position = 0;
    m_pendingSeekMs = 0;
    m_loop = 1;
    m_loopTarget = 1;
    m_finished = false;
    ++m_generation;
}

/**
 * @brief Check known WAV speaker masks for compatible quad or 5.1 layouts.
 * @param path Local source file path.
 * @param error Non-null destination for the error description on failure.
 * @return false if the file cannot be opened or a known incompatible layout is detected.
 * @note Decoded speaker positions are checked separately in appendBuffer().
 */
bool MultiChannelAudioDevice::validateSourceLayout(const QString &path, QString *error)
{
    // Validate WAV metadata as well as the decoded Qt channel configuration.
    // Reject known incompatible WAV layouts
    // instead of treating e.g. FL/FR/FC/BC (also called 4.0) as quad surround.
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        *error = file.errorString();
        return false;
    }
    const QByteArray header = file.read(12);
    if (header.size() != 12 || header.left(4) != "RIFF" || header.mid(8, 4) != "WAVE")
        return true;
    while (!file.atEnd()) {
        const QByteArray chunk = file.read(8);
        if (chunk.size() != 8) break;
        const quint32 size = qFromLittleEndian<quint32>(chunk.constData() + 4);
        const qint64 next = file.pos() + qint64(size) + (size & 1);
        if (chunk.left(4) == "fmt ") {
            const QByteArray fmt = file.read(qMin(quint32(40), size));
            if (fmt.size() >= 24 && qFromLittleEndian<quint16>(fmt.constData()) == 0xfffe) {
                const int channels = qFromLittleEndian<quint16>(fmt.constData() + 2);
                const quint32 mask = qFromLittleEndian<quint32>(fmt.constData() + 20);
                if (mask && ((channels == 4 && mask != 0x33 && mask != 0x603) ||
                             (channels == 6 && mask != 0x3f && mask != 0x60f))) {
                    *error = tr("Unsupported WAV speaker layout. Expected front L/R and surround L/R, optionally with center and LFE.");
                    return false;
                }
            }
            break;
        }
        if (next > file.size() || !file.seek(next)) break;
    }
    return true;
}

/**
 * @brief Select front and surround channels and append converted PCM to the buffer.
 * @param buffer Decoded mono, stereo, quad or standard 5.1 audio.
 * @param error Non-null destination for the error description on failure.
 * @return true if the buffer was converted and appended successfully.
 * @note Output is interleaved signed 16-bit native-endian PCM at the source sample rate.
 */
bool MultiChannelAudioDevice::appendBuffer(const QAudioBuffer &buffer, QString *error)
{
    const QAudioFormat source = buffer.format();
    const int channels = source.channelCount();
    const bool supportedSample = source.sampleFormat() == QAudioFormat::UInt8 ||
        source.sampleFormat() == QAudioFormat::Int16 || source.sampleFormat() == QAudioFormat::Int32 ||
        source.sampleFormat() == QAudioFormat::Float;
    const int sampleBytes = source.bytesPerSample();
    if (!buffer.isValid() || !source.isValid() ||
        !supportedSample || (channels != 1 && channels != 2 && channels != 4 && channels != 6)) {
        *error = tr("Unsupported decoded audio format. Expected mono, stereo, quad or 5.1 PCM.");
        return false;
    }
    const int sourceFrameBytes = sampleBytes * channels;
    if (buffer.byteCount() % sourceFrameBytes) {
        *error = tr("Decoded audio buffer contains an incomplete frame.");
        return false;
    }
    const int frames = buffer.byteCount() / sourceFrameBytes;
    if (frames > std::numeric_limits<int>::max() / FrameBytes) {
        *error = tr("Decoded audio buffer is too large.");
        return false;
    }
    QByteArray converted(frames * FrameBytes, '\0');
    const uchar *input = buffer.constData<uchar>();
    auto *output = reinterpret_cast<uchar *>(converted.data());
    // Mono goes to both front speakers; stereo leaves the surrounds silent.
    int mapping[4] = {0, channels == 1 ? 0 : 1,
                           channels == 6 ? 4 : (channels == 4 ? 2 : -1),
                           channels == 6 ? 5 : (channels == 4 ? 3 : -1)};
    if (channels >= 4 && source.channelConfig() != QAudioFormat::ChannelConfigUnknown) {
        mapping[0] = source.channelOffset(QAudioFormat::FrontLeft);
        mapping[1] = source.channelOffset(QAudioFormat::FrontRight);
        mapping[2] = source.channelOffset(QAudioFormat::BackLeft);
        mapping[3] = source.channelOffset(QAudioFormat::BackRight);
        if (mapping[2] < 0 && mapping[3] < 0) {
            mapping[2] = source.channelOffset(QAudioFormat::SideLeft);
            mapping[3] = source.channelOffset(QAudioFormat::SideRight);
        }
        for (int channel : mapping) {
            if (channel < 0 || channel >= channels) {
                *error = tr("Unsupported decoded speaker layout. Expected front L/R and surround L/R.");
                return false;
            }
        }
    }
    for (int frame = 0; frame < frames; ++frame) {
        for (int channel = 0; channel < 4; ++channel) {
            if (mapping[channel] >= 0) {
                const qint16 value = sample16(input + frame * sourceFrameBytes + mapping[channel] * sampleBytes, source);
                qToUnaligned(value, output + frame * FrameBytes + channel * sizeof(qint16));
            }
        }
    }
    QMutexLocker lock(&m_mutex);
    if (m_sourceFormat.isValid() && (m_sourceFormat != source ||
        m_sourceFormat.channelConfig() != source.channelConfig())) {
        *error = tr("The decoded audio format changed during playback.");
        return false;
    }
    if (converted.size() > std::numeric_limits<int>::max() - m_pcm.size()) {
        *error = tr("The decoded audio exceeds the memory buffer limit.");
        return false;
    }
    if (!m_sourceFormat.isValid()) {
        m_sourceFormat = source;
        if (!m_format.isValid())
            m_format = outputFormatForSource(source);
		m_position = (m_pendingSeekMs / 1000 * m_format.sampleRate() +
                      m_pendingSeekMs % 1000 * m_format.sampleRate() / 1000) * FrameBytes;
    }
    m_pcm.append(converted);
    lock.unlock();

    emit readyRead();
    return true;
}

/**
 * @brief Mark decoding as complete and clamp the read position to the available data.
 */
void MultiChannelAudioDevice::finishDecoding()
{
    QMutexLocker lock(&m_mutex);
    m_finished = true;
    m_position = qMin(m_position, qint64(m_pcm.size()));
}

/**
 * @brief Get the format of the converted output data.
 * @return Four-channel PCM format, or an invalid format before the first accepted buffer.
 */
QAudioFormat MultiChannelAudioDevice::audioFormat() const
{
    QMutexLocker lock(&m_mutex);
    return m_format;
}

/**
 * @brief Describe the fixed four-channel, signed 16-bit conversion output.
 * @param source Decoded format providing the sample rate.
 */
QAudioFormat MultiChannelAudioDevice::outputFormatForSource(const QAudioFormat &source)
{
    QAudioFormat format;
    format.setSampleRate(source.sampleRate());
    format.setChannelConfig(QAudioFormat::channelConfig(QAudioFormat::FrontLeft,
        QAudioFormat::FrontRight, QAudioFormat::BackLeft, QAudioFormat::BackRight));
    format.setSampleFormat(QAudioFormat::Int16);
    return format;
}

void MultiChannelAudioDevice::setAudioFormat(const QAudioFormat &format)
{
	QMutexLocker lock(&m_mutex);
	m_format = format;
}

/**
 * @brief Wait for real decoded PCM before starting the output.
 * @note Finished decoding permits short files and short tails after seeking.
 * Synthetic underrun silence from bytesAvailable() must not satisfy this check.
 */
bool MultiChannelAudioDevice::readyForPlayback(qint64 minimumBytes) const
{
    QMutexLocker lock(&m_mutex);
    return m_finished || qint64(m_pcm.size()) - m_position >= qMax(qint64(FrameBytes), minimumBytes);
}

/**
 * @brief Report readable data, including pending loops or temporary silence.
 * @return Available byte count for the next read.
 */
qint64 MultiChannelAudioDevice::bytesAvailable() const
{
    QMutexLocker lock(&m_mutex);
    qint64 available = qMax(qint64(0), qint64(m_pcm.size()) - m_position);
    if (!available && !m_pcm.isEmpty()) {
        if (m_finished && (m_loopTarget < 0 || m_loop < m_loopTarget))
            available = m_pcm.size();
        else if (!m_finished)
            available = FrameBytes; // readData supplies silence until decoding catches up.
    }
    return available + QIODevice::bytesAvailable();
}

/**
 * @brief Check whether decoding and all requested playback passes have finished.
 * @return true if no further audio remains to be read.
 */
bool MultiChannelAudioDevice::atEnd() const
{
    QMutexLocker lock(&m_mutex);
    return m_finished && m_position >= m_pcm.size() &&
           (m_pcm.isEmpty() || (m_loopTarget > 0 && m_loop >= m_loopTarget));
}

/**
 * @brief Set the playback repeat count and reset the current pass to one.
 * @param loops Total passes; negative values repeat indefinitely, zero plays once.
 */
void MultiChannelAudioDevice::setLoopCount(int loops)
{
    QMutexLocker lock(&m_mutex);
    m_loopTarget = loops < 0 ? -1 : qMax(1, loops);
    m_loop = 1;
}

/**
 * @brief Set matching left/right gains for the front and surround pairs.
 * @param pan Balance position; nonpositive values disable panning.
 * @param maxPan Maximum balance position; nonpositive values disable panning.
 */
void MultiChannelAudioDevice::setPanning(int pan, int maxPan)
{
    QMutexLocker lock(&m_mutex);
    m_leftGain = m_rightGain = 1;
    if (pan <= 0 || maxPan <= 0)
        return;
    pan = qBound(1, pan, maxPan);
    // A left/right balance applied equally to front and surround pairs.
    const qreal balance = qreal(pan) / maxPan;
    m_leftGain = QAudio::convertVolume(qMin(1.0, 2 * (1 - balance)), QAudio::LogarithmicVolumeScale, QAudio::LinearVolumeScale);
    m_rightGain = QAudio::convertVolume(qMin(1.0, 2 * balance), QAudio::LogarithmicVolumeScale, QAudio::LinearVolumeScale);
}

/**
 * @brief Set or defer the read position in milliseconds.
 * @param ms Position from the beginning of the file.
 * @return true if accepted; false for an invalid position or a position beyond completed data.
 * @note A forward seek may wait for decoding to supply the requested data.
 */
bool MultiChannelAudioDevice::seekMs(qint64 ms)
{
    if (ms < 0 || ms > std::numeric_limits<int>::max())
        return false;
    QMutexLocker lock(&m_mutex);
    m_pendingSeekMs = ms;
    if (m_format.isValid()) {
        const qint64 position = (ms / 1000 * m_format.sampleRate() + ms % 1000 * m_format.sampleRate() / 1000) * FrameBytes;
        if (position > m_pcm.size() && m_finished)
            return false;
        m_position = position;
    }
    ++m_generation; // Discard queued FFT blocks from before the seek.
    lock.unlock();
    resetVuLevel();
    m_leftFFT.clearBuffer();
    m_rightFFT.clearBuffer();
    return true;
}

/**
 * @brief Get the read position expressed in microseconds.
 * @return Read position, or the pending seek position before the format is known.
 */
qint64 MultiChannelAudioDevice::positionUs() const
{
    QMutexLocker lock(&m_mutex);
    return m_format.sampleRate() > 0 ? m_position / FrameBytes * 1000000 / m_format.sampleRate() : m_pendingSeekMs * 1000;
}

/**
 * @brief Get the current playback pass.
 * @return One-based pass number.
 */
int MultiChannelAudioDevice::currentLoop() const
{
    QMutexLocker lock(&m_mutex);
    return m_loop;
}

/**
 * @brief Get the identifier of the current source generation.
 * @return Generation counter advanced by resetAudio().
 */
quint64 MultiChannelAudioDevice::generation() const
{
    QMutexLocker lock(&m_mutex);
    return m_generation;
}

/**
 * @brief Supply complete PCM frames, applying loops and panning.
 * @param data Destination buffer owned by the caller.
 * @param maxlen Maximum number of bytes requested.
 * @return Number of bytes supplied, or zero at completion or for a request smaller than one frame.
 * @note Temporary decoder underruns produce silence without advancing the file position.
 */
qint64 MultiChannelAudioDevice::readData(char *data, qint64 maxlen)
{
    QMutexLocker lock(&m_mutex);
    maxlen -= maxlen % FrameBytes;
    qint64 copied = 0;
    while (copied < maxlen) {
        if (m_position >= m_pcm.size()) {
            if (!m_finished) {
                // Keep the output alive while decoding catches up, without advancing the file position.
                std::memset(data + copied, 0, size_t(maxlen - copied));
                copied = maxlen;
                break;
            }
            if (m_pcm.isEmpty() || (m_loopTarget > 0 && m_loop >= m_loopTarget))
                break;
            m_position = 0;
            ++m_loop;
        }
        const qint64 count = qMin(maxlen - copied, qint64(m_pcm.size()) - m_position);
        std::memcpy(data + copied, m_pcm.constData() + m_position, size_t(count));
        copied += count;
        m_position += count;
    }
    auto *samples = reinterpret_cast<uchar *>(data);
    for (qint64 offset = 0; offset < copied; offset += sizeof(qint16)) {
        const qreal gain = (offset / sizeof(qint16)) % 2 == 0 ? m_leftGain : m_rightGain;
        const qint16 value = qFromUnaligned<qint16>(samples + offset);
        qToUnaligned(qint16(qRound(value * gain)), samples + offset);
    }
    const auto *pcm = reinterpret_cast<const qint16 *>(data);
    const int frames = int(copied / FrameBytes);
    if (frames > 0) {
        m_frontMeter.process(pcm, frames, 4, m_format.sampleRate(), normalizedSample);
        m_surroundMeter.process(pcm + 2, frames, 4, m_format.sampleRate(), normalizedSample);
    }
    m_deliveredBytes += copied;
    const quint64 generation = m_generation;
    const QByteArray block = isFFTEnabled() ? QByteArray(data, int(copied)) : QByteArray();
    lock.unlock();
    if (!block.isEmpty())
        emit samplesRead(block, generation);
    return copied;
}

/** @brief Retrieve the front and surround meters at the same output position. */
void MultiChannelAudioDevice::takeVuLevels(qint64 displayFrame, qreal &fl, qreal &fr, qreal &sl, qreal &sr)
{
    m_frontMeter.take(displayFrame, fl, fr);
    m_surroundMeter.take(displayFrame, sl, sr);
}

void MultiChannelAudioDevice::resetVuLevel(bool restartStream)
{
    m_frontMeter.reset(restartStream);
    m_surroundMeter.reset(restartStream);
}

qint64 MultiChannelAudioDevice::deliveredBytes() const
{
    QMutexLocker lock(&m_mutex);
    return m_deliveredBytes;
}

void MultiChannelAudioDevice::setFFTEnabled(bool enabled)
{
    m_fftEnabled.storeRelaxed(enabled);
    m_leftFFT.clearBuffer();
    m_rightFFT.clearBuffer();
}

/** @brief Process owned sample copies on the device's thread, outside readData(). */
void MultiChannelAudioDevice::onSamplesRead(const QByteArray &samples, quint64 sourceGeneration)
{
    if (!isFFTEnabled() || sourceGeneration != generation())
        return;
    const int frames = samples.size() / FrameBytes;
    const auto *data = reinterpret_cast<const uchar *>(samples.constData());
    for (int frame = 0; frame < frames; ++frame) {
        m_leftFFT.appendToBuffer(normalizedSample(qFromUnaligned<qint16>(data + frame * FrameBytes)));
        m_rightFFT.appendToBuffer(normalizedSample(qFromUnaligned<qint16>(data + frame * FrameBytes + 2)));
    }
    const qreal maxFrequency = audioFormat().sampleRate() / 2.0;
    m_leftSpectrum.setMaxFrequency(maxFrequency);
    m_rightSpectrum.setMaxFrequency(maxFrequency);
    while (m_leftFFT.bufferFilled()) {
        m_leftFFT.calculateFFT();
        m_leftSpectrum.fillSpectrumFFTQVectorArray(m_leftFFT.fftComplexArray());
        emit frqSpectrumChanged(&m_leftSpectrum);
        if (!isFFTEnabled() || sourceGeneration != generation())
            return;
    }
    while (m_rightFFT.bufferFilled()) {
        m_rightFFT.calculateFFT();
        m_rightSpectrum.fillSpectrumFFTQVectorArray(m_rightFFT.fftComplexArray());
        emit frqSpectrumChanged(&m_rightSpectrum);
        if (!isFFTEnabled() || sourceGeneration != generation())
            return;
    }
}
