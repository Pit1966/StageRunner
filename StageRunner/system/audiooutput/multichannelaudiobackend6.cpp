// StageRunner - Copyright (C) 2026 Peter Steinmeyer
// SPDX-License-Identifier: GPL-2.0-or-later
#include "multichannelaudiobackend6.h"
#include "audiobuffersettings.h"
#include "multichannelaudiodevice6.h"
#include "multichannelaudiobuffer.h"
#include "audioformat.h"
#include "system/log.h"
#include "tool/psmovingaverage.h"
#include <QFile>
#include <QUrl>
#include <QMediaDevices>
#include <QTimer>
#include <QtEndian>
#include <cmath>

using namespace AUDIO;

/**
 * @brief Create a four-channel Qt audio backend.
 * @param slot Audio slot owning the playback controls.
 * @param deviceName Output device name; an empty or unknown name selects the default device.
 */
MultiChannelAudioBackend::MultiChannelAudioBackend(AudioSlot &slot, const QString &deviceName)
    : AudioPlayer(slot), m_device(new MultiChannelAudioDevice(this)),
      m_outputDevice(QMediaDevices::defaultAudioOutput())
{
    if (!deviceName.isEmpty() && deviceName != "system default") {
        for (const auto &device : QMediaDevices::audioOutputs()) {
            if (device.description() == deviceName) {
                m_outputDevice = device;
                break;
            }
        }
    }
    connect(m_device, &MultiChannelAudioDevice::samplesRead,
            this, &MultiChannelAudioBackend::processSamples, Qt::QueuedConnection);
}

/**
 * @brief Stop decoding and output, and release playback resources.
 */
MultiChannelAudioBackend::~MultiChannelAudioBackend()
{
    m_stopping = true;
    if (m_output) {
        m_output->disconnect(this);
        m_output->stop();
        delete m_output;
    }
    if (m_decoder) {
        m_decoder->disconnect(this);
        m_decoder->stop();
    }
    delete m_leftAvg;
    delete m_rightAvg;
}

/**
 * @brief Set the source file and start asynchronous decoding.
 * @param path Local audio file path.
 * @param fxName Effect name used for playback information.
 * @return true if the file was accepted and decoding started without an immediate error.
 * @note Later decoder or output errors are reported through statusChanged().
 */
bool MultiChannelAudioBackend::setSourceFilename(const QString &path, const QString &fxName)
{
    stop();
    if (!QFile::exists(path))
        return false;
    delete m_output;
    m_output = nullptr;
    delete m_decoder;
    m_decoder = nullptr;
    m_audioError = AUDIO_ERR_NONE;
    m_audioErrorString.clear();
    m_mediaPath = path;
    m_fxName = fxName;
    m_device->resetAudio();
    m_leftFFT.clearBuffer();
    m_rightFFT.clearBuffer();
    m_currentPlaybackSamplerate = 0;
    m_loopCnt = 1;
    QString layoutError;
    if (!MultiChannelAudioDevice::validateSourceLayout(path, &layoutError)) {
        fail(layoutError, AUDIO_ERR_DECODER);
        return false;
    }
    m_decoder = new QAudioDecoder(this);
    connect(m_decoder, &QAudioDecoder::bufferReady, this, &MultiChannelAudioBackend::processBuffer);
    connect(m_decoder, &QAudioDecoder::finished, this, [this] {
        if (m_stopping || m_audioError != AUDIO_ERR_NONE) return;
        m_device->finishDecoding();
        if (!m_device->audioFormat().isValid()) {
            fail(tr("The audio file contains no decodable audio frames."), AUDIO_ERR_DECODER);
            return;
        }
        tryStart();
    });
    connect(m_decoder, QOverload<QAudioDecoder::Error>::of(&QAudioDecoder::error), this,
            [this](QAudioDecoder::Error error) {
        if (error != QAudioDecoder::NoError && !m_stopping)
            fail(m_decoder->errorString(), AUDIO_ERR_DECODER);
    });
    connect(m_decoder, &QAudioDecoder::durationChanged, this, [this](qint64 ms) {
        if (ms > 0)
            emit mediaDurationChanged(ms);
    });
    // Preserve the decoder's native channel count and sample rate. Requesting quad
    // here could downmix center/LFE before we have a chance to discard them.
    m_decoder->setSource(QUrl::fromLocalFile(path));
    m_decoder->setAudioFormat(QAudioFormat());
    m_decoder->start();
    return m_audioError == AUDIO_ERR_NONE;
}

/**
 * @brief Convert a decoded buffer and prepare the four-channel output.
 *
 * The first buffer determines the sample rate. Unsupported output formats
 * are reported as errors instead of falling back to stereo.
 */
void MultiChannelAudioBackend::processBuffer()
{
    if (m_stopping || m_audioError != AUDIO_ERR_NONE)
        return;
    const QAudioBuffer buffer = m_decoder->read();
    QString error;
    if (!m_device->appendBuffer(buffer, &error)) {
        fail(error, AUDIO_ERR_DECODER);
        return;
    }
    if (!m_output) {
        const QAudioFormat format = m_device->audioFormat();
        if (m_outputDevice.isNull() || !m_outputDevice.isFormatSupported(format)) {
            fail(tr("Audio device '%1' does not support four-channel, 16-bit PCM at %2 Hz.")
                 .arg(m_outputDevice.description()).arg(format.sampleRate()), AUDIO_ERR_PROBE);
            return;
        }
        m_output = new QAudioSink(m_outputDevice, format, this);
        connect(m_output, &QAudioSink::stateChanged, this, &MultiChannelAudioBackend::outputStateChanged);
        applyOutputBufferSize();
        m_output->setVolume(m_volumeGain);
        // Use the decoded source format, not the always-four-channel output format.
        emit meterChannelCountChanged(buffer.format().channelCount() >= 4 ? 4 : 2);
    }
    tryStart();
}

/**
 * @brief Request playback once decoded data and the output are ready.
 * @param loops Number of passes; negative values repeat indefinitely, zero plays once.
 */
void MultiChannelAudioBackend::start(int loops)
{
    if (m_audioError != AUDIO_ERR_NONE || !m_decoder)
        return;
    m_device->setLoopCount(loops);
    m_loopTarget = loops < 0 ? -1 : qMax(1, loops);
    m_startRequested = true;
    setStatus(AUDIO_BUFFERING);
    tryStart();
}

/**
 * @brief Start pending playback when data, delay and pause conditions allow it.
 */
void MultiChannelAudioBackend::tryStart()
{
    if (m_startRequested && m_device->atEnd()) {
        // An initial seek may point at or beyond the end of a short file.
        if (!m_output || m_output->state() == QAudio::StoppedState)
            stop();
        return;
    }
    if (!m_startRequested || !m_output || m_paused || m_startDelayedTimerId ||
        m_audioError != AUDIO_ERR_NONE || m_device->bytesAvailable() == 0)
        return;
    if (m_output->state() == QAudio::StoppedState) {
        applyOutputBufferSize();
        // The first decoder block may be much smaller than the output's initial
        // read. Avoid interleaving that block with synthetic underrun silence.
        const qint64 requested = m_bufferDurationMs > 0
            ? AudioBufferSettings::bytesForDuration(m_bufferDurationMs, m_output->format())
            : m_bufferSize;
        const qint64 minimum = qMax(qint64(m_output->format().bytesForDuration(40000)),
                                   qMax(requested, qint64(m_output->bufferSize())));
        if (!m_device->readyForPlayback(minimum))
            return;
        m_output->start(m_device);
        if (m_output->error() != QAudio::NoError)
            fail(tr("Could not start four-channel audio output (error %1).").arg(m_output->error()), AUDIO_ERR_PROBE);
    }
}

/**
 * @brief Stop decoding and output, cancel the start delay and clear the meter levels.
 * @note Preserve the meter channel count for restarting the file in the slot.
 */
void MultiChannelAudioBackend::stop()
{
    m_stopping = true;
    m_startRequested = false;
    m_paused = false;
    if (m_startDelayedTimerId) {
        killTimer(m_startDelayedTimerId);
        m_startDelayedTimerId = 0;
    }
    if (m_output)
        m_output->stop();
    if (m_decoder)
        m_decoder->stop();
    m_device->finishDecoding();
    m_stopping = false;
    setStatus(AUDIO_STOPPED);
    emit vuLevelsChanged(0, 0, 0, 0);
}

/**
 * @brief Suspend or resume playback.
 * @param paused true to pause, false to resume or start pending playback.
 */
void MultiChannelAudioBackend::pause(bool paused)
{
    m_paused = paused;
    if (paused) {
        if (m_output && m_output->state() != QAudio::StoppedState)
            m_output->suspend();
        setStatus(AUDIO_PAUSED);
    } else {
        if (m_output && m_output->state() == QAudio::SuspendedState)
            m_output->resume();
        else
            tryStart();
    }
}

/**
 * @brief Get the current read position in the decoded audio.
 * @return Position in microseconds, excluding output-device latency.
 */
qint64 MultiChannelAudioBackend::currentPlayPosUs() const { return m_device->positionUs(); }
/**
 * @brief Get the current read position in milliseconds.
 * @return Position in milliseconds, excluding output-device latency.
 */
qint64 MultiChannelAudioBackend::currentPlayPosMs() const { return currentPlayPosUs() / 1000; }

/**
 * @brief Change the playback position and discard already queued output.
 * @param ms Requested position in milliseconds from the beginning of the file.
 * @return true if the position was accepted; false for an invalid or unavailable position.
 */
bool MultiChannelAudioBackend::seekPlayPosMs(qint64 ms)
{
    if (!m_device->seekMs(ms))
        return false;
    // Discard samples already queued for the old position.
    if (m_output && m_output->state() != QAudio::StoppedState) {
        m_stopping = true;
        m_output->reset();
        m_stopping = false;
        tryStart();
    }
    return true;
}

/**
 * @brief Set the volume for all four output channels.
 * @param volume Requested volume on the caller's scale.
 * @param maximum Full-scale volume; nonpositive values mute the output.
 */
void MultiChannelAudioBackend::setVolume(int volume, int maximum)
{
    m_currentVolume = volume;
    m_volumeGain = maximum > 0 ? qBound(0.0, qreal(volume) / maximum, 1.0) : 0;
    if (m_output)
        m_output->setVolume(m_volumeGain);
}

/**
 * @brief Apply a left/right balance to both front and surround channels.
 * @param pan Balance position; zero disables panning.
 * @param maximum Maximum balance position (fully right).
 */
void MultiChannelAudioBackend::setPanning(int pan, int maximum)
{
    m_currentPan = pan;
    m_device->setPanning(pan, maximum);
}

/**
 * @brief Store the requested output buffer size.
 * @param bytes Requested size in bytes; nonpositive values select the platform default.
 * @note An existing stopped output is updated immediately; active output is updated on its next start.
 */
void MultiChannelAudioBackend::setAudioBufferSize(int bytes)
{
    m_bufferDurationMs = 0;
    m_bufferSize = bytes;
    if (m_output && m_output->state() == QAudio::StoppedState)
        applyOutputBufferSize();
}

/**
 * @brief Apply an output buffer size aligned to complete audio frames.
 * @note Called after output creation or while the output is stopped.
 */
void MultiChannelAudioBackend::applyOutputBufferSize()
{
    // Qt 6 has no device realm; use frame alignment without the Qt 5 Pulse workaround.
    const QString realm;
    const int requested = m_bufferDurationMs > 0
        ? AudioBufferSettings::bytesForDuration(m_bufferDurationMs, m_output->format()) : m_bufferSize;
    const int effective = MultiChannelAudio::outputBufferSize(requested, m_output->format(), realm);
    if (effective > 0 && m_output->bufferSize() != effective) {
        m_output->setBufferSize(effective);
        if (effective != requested)
            LOGTEXT(tr("Multichannel audio: align output buffer from %1 to %2 bytes for %3.")
                    .arg(requested).arg(effective).arg(realm));
    }
}

/**
 * @brief Get the current output buffer size.
 * @return Effective Qt output size in bytes, or the requested size before output creation.
 */
int MultiChannelAudioBackend::audioBufferSize() const
{
    return m_output ? m_output->bufferSize() : m_bufferSize;
}

/**
 * @brief Start pending playback after the start-delay timer expires.
 */
void MultiChannelAudioBackend::delayedStartEvent() { tryStart(); }

/**
 * @brief Translate Qt output state changes into StageRunner playback status.
 * @param state New Qt audio output state.
 * @note Natural completion waits for IdleState so buffered audio is not truncated.
 */
void MultiChannelAudioBackend::outputStateChanged(QAudio::State state)
{
    if (m_stopping)
        return;
    if (state == QAudio::ActiveState)
        setStatus(AUDIO_RUNNING);
    else if (state == QAudio::SuspendedState)
        setStatus(AUDIO_PAUSED);
    else if (state == QAudio::IdleState) {
        // Idle means Qt has drained its output buffer. Do not stop in readData:
        // that would truncate the tail still waiting in QAudioSink.
        if (m_device->atEnd()) {
            const quint64 generation = m_device->generation();
            QTimer::singleShot(0, this, [this, generation] {
                if (generation == m_device->generation() && m_output &&
                    m_output->state() == QAudio::IdleState && m_device->atEnd())
                    stop();
            });
        } else {
            emit audioIdleEventsChanged(++m_audioIdleEventCount);
        }
    } else if (state == QAudio::StoppedState && m_startRequested) {
        fail(tr("Four-channel audio output stopped unexpectedly (error %1).")
             .arg(m_output->error()), AUDIO_ERR_PROBE);
    }
}

/**
 * @brief Store and emit a playback status if it has changed.
 * @param status New StageRunner audio status.
 */
void MultiChannelAudioBackend::setStatus(AudioStatus status)
{
    if (m_status != status) {
        m_status = status;
        emit statusChanged(status);
    }
}

/**
 * @brief Record a playback error, stop the backend and report error status.
 * @param message Description of the failure.
 * @param error StageRunner audio error code.
 */
void MultiChannelAudioBackend::fail(const QString &message, AudioErrorType error)
{
    m_audioError = error;
    m_audioErrorString = message;
    LOGERROR(tr("Multichannel audio '%1': %2").arg(m_mediaPath, message));
    stop();
    setStatus(AUDIO_ERROR);
}

/**
 * @brief Calculate four-channel levels and the existing front-channel FFT.
 * @param samples Copy of the interleaved four-channel PCM supplied to the output.
 * @param generation Source generation used to ignore samples from a previous file.
 */
void MultiChannelAudioBackend::processSamples(const QByteArray &samples, quint64 generation)
{
    if (!m_startRequested || generation != m_device->generation())
        return;
    m_loopCnt = m_device->currentLoop();
    // Existing signal drives progress/fades and the front-channel FFT.
    calcVuLevel(samples.constData(), samples.size(), AudioFormat(m_device->audioFormat()));
    if (!m_startRequested) return; // Progress handling may have stopped the effect.
    const int frames = samples.size() / 8;
    if (!frames)
        return;
    qreal energy[4] = {};
    const auto *data = reinterpret_cast<const uchar *>(samples.constData());
    for (int frame = 0; frame < frames; ++frame) {
        for (int channel = 0; channel < 4; ++channel) {
            const qreal value = qFromUnaligned<qint16>(data + frame * 8 + channel * 2) / 32768.0;
            energy[channel] += value * value;
        }
    }
    emit vuLevelsChanged(1.8 * std::sqrt(energy[0] / frames), 1.8 * std::sqrt(energy[1] / frames),
                         1.8 * std::sqrt(energy[2] / frames), 1.8 * std::sqrt(energy[3] / frames));
}

/**
 * @brief Store a buffer duration until the source's actual output format is available.
 * @param milliseconds Requested duration, clamped to the user setting range.
 * @note A stopped output is updated immediately; an active output uses it on its next start.
 */
void MultiChannelAudioBackend::setAudioBufferDurationMs(int milliseconds)
{
    m_bufferDurationMs = qBound(AudioBufferSettings::MinimumMs, milliseconds, AudioBufferSettings::MaximumMs);
    if (m_output && m_output->state() == QAudio::StoppedState)
        applyOutputBufferSize();
}
