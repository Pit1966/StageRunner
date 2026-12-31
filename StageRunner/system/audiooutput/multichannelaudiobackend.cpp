// StageRunner - Copyright (C) 2026 Peter Steinmeyer
// SPDX-License-Identifier: GPL-2.0-or-later
#include "multichannelaudiobackend.h"
#include "audiobuffersettings.h"
#include "multichannelaudiodevice.h"
#include "multichannelaudiobuffer.h"
#include "audioformat.h"
#include "system/log.h"
#include "system/audioslot.h"
#include "tool/psmovingaverage.h"
#include <QFile>
#include <QTimer>

using namespace AUDIO;

/**
 * @brief Create a four-channel Qt audio backend.
 * @param slot Audio slot owning the playback controls.
 * @param deviceName Output device name; an empty or unknown name selects the default device.
 */
MultiChannelAudioBackend::MultiChannelAudioBackend(AudioSlot &slot, const QString &deviceName)
    : AudioPlayer(slot), m_audioIODev(new MultiChannelAudioDevice(this)),
      m_outputDevice(QAudioDeviceInfo::defaultOutputDevice())
{
    if (!deviceName.isEmpty() && deviceName != "system default") {
        for (const auto &device : QAudioDeviceInfo::availableDevices(QAudio::AudioOutput)) {
            if (device.deviceName() == deviceName) {
                m_outputDevice = device;
                break;
            }
        }
    }
    connect(m_audioIODev, &MultiChannelAudioDevice::outputFormatReady,
            this, &MultiChannelAudioBackend::onAudioOutputFormatReady);
    connect(m_audioIODev, &QIODevice::readyRead,
            this, &MultiChannelAudioBackend::onAudioIODevDataAvailable, Qt::QueuedConnection);
    connect(m_audioIODev, &MultiChannelAudioDevice::decodingFinished,
            this, &MultiChannelAudioBackend::onAudioIODevDataAvailable);
    connect(m_audioIODev, &MultiChannelAudioDevice::audioErrorOccurred,
            this, &MultiChannelAudioBackend::onAudioIODevError);
    connect(m_audioIODev, &MultiChannelAudioDevice::audioDurationDetected,
            this, &MultiChannelAudioBackend::onMediaDurationDetected);
    connect(m_audioIODev, &MultiChannelAudioDevice::frqSpectrumChanged,
            this, &MultiChannelAudioBackend::frqSpectrumChanged);

    m_meterTimer = new QTimer(this);
    m_meterTimer->setInterval(20);
    m_meterTimer->setTimerType(Qt::PreciseTimer);
    connect(m_meterTimer, &QTimer::timeout, this, &MultiChannelAudioBackend::onMeterTimeout);
    m_finishTimer = new QTimer(this);
    m_finishTimer->setSingleShot(true);
    m_finishTimer->setInterval(0);
    connect(m_finishTimer, &QTimer::timeout, this, &MultiChannelAudioBackend::onPlaybackFinished);
}

/**
 * @brief Stop decoding and output, and release playback resources.
 */
MultiChannelAudioBackend::~MultiChannelAudioBackend()
{
    disconnect();
    stop();
    delete m_audioOutput;
    delete m_audioIODev;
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
    delete m_audioOutput;
    m_audioOutput = nullptr;
    m_audioError = AUDIO_ERR_NONE;
    m_audioErrorString.clear();
    AudioPlayer::setSourceFilename(path, fxName);
    m_loopCnt = 1;
    if (!m_audioIODev->setSourceFilename(path))
        return false;
    m_audioIODev->start(1);
    return m_audioError == AUDIO_ERR_NONE;
}

/**
 * @brief Validate the device's output format and prepare the sink before conversion.
 * @note Source sample rate is known only after the first decoder block arrives.
 */
void MultiChannelAudioBackend::onAudioOutputFormatReady(const QAudioFormat &format, int sourceChannels)
{
    if (m_stopping || m_audioError != AUDIO_ERR_NONE || m_audioOutput)
        return;
    if (m_outputDevice.isNull()) {
        fail(tr("No audio output device is available."), AUDIO_ERR_PROBE);
        return;
    }
    QString description;
    QDebug(&description) << format;
    LOGTEXT(tr("Audioformat: %1").arg(description));
    if (!m_outputDevice.isFormatSupported(format)) {
        fail(tr("Audio device '%1' does not support four-channel, 16-bit PCM at %2 Hz.")
             .arg(m_outputDevice.deviceName()).arg(format.sampleRate()), AUDIO_ERR_PROBE);
        return;
    }
    m_audioOutput = new QAudioOutput(m_outputDevice, format, this);
    connect(m_audioOutput, &QAudioOutput::stateChanged, this, &MultiChannelAudioBackend::onAudioOutputStatusChanged);
    applyOutputBufferSize();
    m_audioOutput->setVolume(m_volumeGain);
    emit meterChannelCountChanged(sourceChannels >= 4 ? 4 : 2);
}

void MultiChannelAudioBackend::onAudioIODevDataAvailable()
{
    // Decoding may finish after the sink already reported IdleState.
    if (m_startRequested && m_audioOutput && m_audioOutput->state() == QAudio::IdleState && m_audioIODev->atEnd()) {
        m_finishTimer->start();
        return;
    }
    tryStart();
}

void MultiChannelAudioBackend::onAudioIODevError()
{
    fail(m_audioIODev->lastErrorText(), m_audioIODev->audioError());
}

void MultiChannelAudioBackend::onMediaDurationDetected(qint64 milliseconds)
{
    emit mediaDurationChanged(milliseconds);
}

/**
 * @brief Request playback once decoded data and the output are ready.
 * @param loops Number of passes; negative values repeat indefinitely, zero plays once.
 */
void MultiChannelAudioBackend::start(int loops)
{
    if (m_audioError != AUDIO_ERR_NONE || !m_audioIODev->hasSource())
        return;
    m_loopCnt = 1;
    m_audioIODev->setLoopCount(loops);
    m_loopTarget = loops < 0 ? -1 : qMax(1, loops);
    m_firstOutputProgressLogged = false;
    m_startRequested = true;
    setStatus(AUDIO_BUFFERING);
    tryStart();
}

/**
 * @brief Start pending playback when data, delay and pause conditions allow it.
 */
void MultiChannelAudioBackend::tryStart()
{
    if (m_startRequested && m_audioIODev->atEnd()) {
        // An initial seek may point at or beyond the end of a short file.
        if (!m_audioOutput || m_audioOutput->state() == QAudio::StoppedState)
            stop();
        return;
    }
    if (!m_startRequested || !m_audioOutput || m_paused || m_startDelayedTimerId ||
        m_audioError != AUDIO_ERR_NONE || m_audioIODev->bytesAvailable() == 0)
        return;
    if (m_audioOutput->state() == QAudio::StoppedState) {
        applyOutputBufferSize();
        // The first decoder block may be much smaller than the output's initial
        // read. Avoid interleaving that block with synthetic underrun silence.
        const qint64 requested = m_bufferDurationMs > 0
            ? AudioBufferSettings::bytesForDuration(m_bufferDurationMs, m_audioOutput->format())
            : m_bufferSize;
        const qint64 minimum = qMax(qint64(m_audioOutput->format().bytesForDuration(40000)),
                                   qMax(requested, qint64(m_audioOutput->bufferSize())));
        if (!m_audioIODev->readyForPlayback(minimum))
            return;
        m_audioOutput->start(m_audioIODev);
        if (m_audioOutput->error() != QAudio::NoError)
            fail(tr("Could not start four-channel audio output (error %1).").arg(m_audioOutput->error()), AUDIO_ERR_PROBE);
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
    m_meterTimer->stop();
    m_finishTimer->stop();
    if (m_audioOutput) {
        m_audioOutput->stop();
    }
    m_audioIODev->stop();
    m_meterFrontLeft = m_meterFrontRight = 0;
    m_meterSurroundLeft = m_meterSurroundRight = 0;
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
        if (m_audioOutput && m_audioOutput->state() != QAudio::StoppedState)
            m_audioOutput->suspend();
        setStatus(AUDIO_PAUSED);
    } else {
        if (m_audioOutput && m_audioOutput->state() == QAudio::SuspendedState)
            m_audioOutput->resume();
        else
            tryStart();
    }
}

/**
 * @brief Get the current read position in the decoded audio.
 * @return Position in microseconds, excluding output-device latency.
 */
qint64 MultiChannelAudioBackend::currentPlayPosUs() const { return m_audioIODev->positionUs(); }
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
    if (!m_audioIODev->seekMs(ms))
        return false;
    m_meterFrontLeft = m_meterFrontRight = 0;
    m_meterSurroundLeft = m_meterSurroundRight = 0;
    m_finishTimer->stop();
    // Discard samples already queued for the old position.
    if (m_audioOutput && m_audioOutput->state() != QAudio::StoppedState) {
        m_meterTimer->stop();
        m_stopping = true;
        m_audioOutput->reset();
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
    if (m_audioOutput)
        m_audioOutput->setVolume(m_volumeGain);
}

/**
 * @brief Apply a left/right balance to both front and surround channels.
 * @param pan Balance position; zero disables panning.
 * @param maximum Maximum balance position (fully right).
 */
void MultiChannelAudioBackend::setPanning(int pan, int maximum)
{
    m_currentPan = pan;
    m_audioIODev->setPanning(pan, maximum);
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
    if (m_audioOutput && m_audioOutput->state() == QAudio::StoppedState)
        applyOutputBufferSize();
}

/**
 * @brief Apply an output buffer size aligned to complete audio frames.
 * @note Called after output creation or while the output is stopped.
 */
void MultiChannelAudioBackend::applyOutputBufferSize()
{
    // Retain the Qt 5 PulseAudio prebuffer alignment workaround.
    const QString realm = m_outputDevice.realm();
    const int requested = m_bufferDurationMs > 0
        ? AudioBufferSettings::bytesForDuration(m_bufferDurationMs, m_audioOutput->format()) : m_bufferSize;
    const int effective = MultiChannelAudio::outputBufferSize(requested, m_audioOutput->format(), realm);
    if (effective > 0 && m_audioOutput->bufferSize() != effective) {
        m_audioOutput->setBufferSize(effective);
        if (debug >= 1 && effective != requested)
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
    return m_audioOutput ? m_audioOutput->bufferSize() : m_bufferSize;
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
void MultiChannelAudioBackend::onAudioOutputStatusChanged(QAudio::State state)
{
    if (m_stopping)
        return;
    if (state == QAudio::ActiveState) {
        m_meterTimer->start();
        setStatus(AUDIO_RUNNING);
    } else if (state == QAudio::SuspendedState) {
        m_meterTimer->stop();
        setStatus(AUDIO_PAUSED);
    } else if (state == QAudio::IdleState) {
        // Idle means Qt has drained its output buffer. Do not stop in readData:
        // that would truncate the tail still waiting in QAudioOutput.
        if (m_audioIODev->atEnd()) {
            m_finishTimer->start();
        } else {
            emit audioIdleEventsChanged(++m_audioIdleEventCount);
        }
    } else if (state == QAudio::StoppedState && m_startRequested) {
        fail(tr("Four-channel audio output stopped unexpectedly (error %1).")
             .arg(m_audioOutput->error()), AUDIO_ERR_PROBE);
    }
}

/**
 * @brief Store and emit a playback status if it has changed.
 * @param status New StageRunner audio status.
 */
void MultiChannelAudioBackend::setStatus(AudioStatus status)
{
    if (m_currentAudioStatus != status) {
        m_currentAudioStatus = status;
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

/** @brief Stop only after the sink has consumed the final buffered frames. */
void MultiChannelAudioBackend::onPlaybackFinished()
{
    logFirstOutputProgress();
    if (m_audioOutput && m_audioOutput->state() == QAudio::IdleState && m_audioIODev->atEnd())
        stop();
}

/** @brief Publish playback-aligned meters and keep progress/fade handling ticking. */
void MultiChannelAudioBackend::onMeterTimeout()
{
    if (!m_startRequested || !m_audioOutput)
        return;
    logFirstOutputProgress();
    const QAudioFormat format = m_audioOutput->format();
    const qint64 position = AudioLevelMeter::displayFrame(
        m_audioIODev->deliveredBytes(), m_audioOutput->bufferSize(), m_audioOutput->bytesFree(),
        format.bytesPerFrame(), format.sampleRate(), m_meterDisplayOffsetMs);
    m_audioIODev->takeVuLevels(position, m_meterFrontLeft, m_meterFrontRight,
                              m_meterSurroundLeft, m_meterSurroundRight);
    m_loopCnt = m_audioIODev->currentLoop();
    emit vuLevelChanged(m_meterFrontLeft * 1.8, m_meterFrontRight * 1.8);
    if (!m_startRequested)
        return;
    emit vuLevelsChanged(m_meterFrontLeft * 1.8, m_meterFrontRight * 1.8,
                         m_meterSurroundLeft * 1.8, m_meterSurroundRight * 1.8);
}

/**
 * @brief Log the first observed output progress once per playback request.
 * @note This is an estimate, sampled by the 20 ms meter timer, not a measurement
 * of speaker output. Hardware latency, mute and leading silence are not detected.
 * The elapsed time shares AudioSlot's preparation/running log origin.
 */
void MultiChannelAudioBackend::logFirstOutputProgress()
{
    if (!m_startRequested || m_firstOutputProgressLogged || !m_audioOutput)
        return;
    const qint64 processedUs = m_audioOutput->processedUSecs();
    if (processedUs <= 0)
        return;
    m_firstOutputProgressLogged = true;
    DEVELTEXT("Audio output progress first observed (audible-start estimate) after [ms] %d; "
              "processed [ms] %.1f; slot %d; polling 20 ms; hardware latency/mute/silence not measured",
              m_parentAudioSlot.currentRunTime(), double(processedUs) / 1000.0,
              currentAudioSlotNumber() + 1);
}

void MultiChannelAudioBackend::setFFTEnabled(bool enabled)
{
    m_audioIODev->setFFTEnabled(enabled);
}

bool MultiChannelAudioBackend::isFFTEnabled() const
{
    return m_audioIODev->isFFTEnabled();
}

/**
 * @brief Store a buffer duration until the source's actual output format is available.
 * @param milliseconds Requested duration, clamped to the user setting range.
 * @note A stopped output is updated immediately; an active output uses it on its next start.
 */
void MultiChannelAudioBackend::setAudioBufferDurationMs(int milliseconds)
{
    m_bufferDurationMs = qBound(AudioBufferSettings::MinimumMs, milliseconds, AudioBufferSettings::MaximumMs);
    if (m_audioOutput && m_audioOutput->state() == QAudio::StoppedState)
        applyOutputBufferSize();
}
