// StageRunner - Copyright (C) 2026 Peter Steinmeyer
// SPDX-License-Identifier: GPL-2.0-or-later
#include "videoclipaudio.h"
#include "appcontrol/appcentral.h"
#include "appcontrol/audiocontrol.h"
#include "appcontrol/usersettings.h"
#include "fx/fxclipitem.h"
#include "log.h"
#include "audiooutput/audiofileinfo.h"
#include <QMediaPlayer>
#ifdef IS_QT6
#include "audiooutput/multichannelaudiobackend6.h"
#include "audiooutput/audioiodevice6.h"
#include <QAudioOutput>
#else
#include "audiooutput/multichannelaudiobackend.h"
#include "audiooutput/audioiodevice.h"
#endif

using namespace AUDIO;

VideoClipAudio::VideoClipAudio(QMediaPlayer *player) : QObject(player), m_player(player)
{
    m_timer.setInterval(40);
    connect(&m_timer, &QTimer::timeout, this, &VideoClipAudio::synchronize);
    // React immediately to pause/stop as well as polling for drift and seeks.
#ifdef IS_QT6
    connect(player, &QMediaPlayer::playbackStateChanged, this, [this] { synchronize(); });
#else
    connect(player, &QMediaPlayer::stateChanged, this, [this] { synchronize(); });
#endif
}

VideoClipAudio::~VideoClipAudio()
{
    clear();
}

void VideoClipAudio::clear()
{
    m_timer.stop();
    if (m_audio)
        m_audio->stop();
    delete m_audio;
    m_audio = nullptr;
    m_wasPlaying = false;
    m_lastVideoPosition = -1;
}

/** Prepare before changing the media source; silent videos need no decoder. */
void VideoClipAudio::prepare(FxClipItem *clip, int slot)
{
    clear();
    m_slot = slot;
    m_path = clip->filePath();
    m_name = clip->name();
    m_pan = clip->panning;
    m_failed = false;
    const bool enabled = AppCentral::ref().userSettings->pAudioOutputType == OUT_MULTICHANNEL;
#ifdef IS_QT6
    m_player->audioOutput()->setMuted(enabled);
#else
    m_player->setMuted(enabled);
#endif
    if (enabled) {
        AudioFileInfo info(m_path);
        info.inspectFile();
        // The player's audio-availability flag can still describe the previous
        // clip during source changes. Never start an audio decoder for a file
        // positively identified as video-only.
        if (info.audioTrackStatus() == AudioFileInfo::NoAudioTrack) {
            emit AppCentral::ref().unitAudio->meterChannelCountChanged(m_slot, 2);
            emit AppCentral::ref().unitAudio->vuLevelsChanged(m_slot, 0, 0, 0, 0);
            return;
        }
#ifndef IS_QT6
        m_decodeFormat = info.pcmDecodeFormat();
#endif
        m_timer.start();
    }
}

void VideoClipAudio::setVolume(qreal gain)
{
    m_gain = qBound(qreal(0), gain, qreal(1));
    if (m_audio)
        m_audio->setVolume(qRound(m_gain * 10000), 10000);
}

void VideoClipAudio::setPanning(int pan)
{
    m_pan = pan;
    if (m_audio)
        m_audio->setPanning(pan, MAX_PAN);
}

/** Keep one-pass audio aligned with the video; video owns looping and seeking. */
void VideoClipAudio::synchronize()
{
    if (!m_timer.isActive() || m_failed)
        return;
#ifdef IS_QT6
    const bool playing = m_player->playbackState() == QMediaPlayer::PlayingState;
    const bool hasAudio = m_player->hasAudio();
#else
    const bool playing = m_player->state() == QMediaPlayer::PlayingState;
    const bool hasAudio = m_player->isAudioAvailable();
#endif
    if (!playing) {
        if (m_audio && m_wasPlaying) {
            m_audio->pause(true);
            emit AppCentral::ref().unitAudio->vuLevelsChanged(m_slot, 0, 0, 0, 0);
        }
        m_wasPlaying = false;
        return;
    }
    auto *control = AppCentral::ref().unitAudio;
    if (!m_audio && hasAudio) {
        if (m_slot < 0 || m_slot >= control->usedSlots())
            return;
        auto *settings = AppCentral::ref().userSettings;
        QString device = settings->pSlotAudioDevice[m_slot];
        if (!device.isEmpty() && device != "system default") {
            bool found = false;
#ifdef IS_QT6
            AudioIODevice::getAudioDevice(device, &found);
#else
            AudioIODevice::getAudioDeviceInfo(device, &found);
#endif
            if (!found && !QString(settings->pSlotAltAudioDevice[m_slot]).isEmpty())
                device = settings->pSlotAltAudioDevice[m_slot];
        }
        m_audio = new MultiChannelAudioBackend(*control->audioSlot(m_slot), device);
        m_bufferMs = settings->pAudioBufferDurationMs;
        m_audio->setAudioBufferDurationMs(m_bufferMs);
        m_audio->setPanning(m_pan, MAX_PAN);
        setVolume(m_gain);
        connect(m_audio, &AudioPlayer::meterChannelCountChanged, this, [this, control](int channels) {
            emit control->meterChannelCountChanged(m_slot, channels);
        });
        connect(m_audio, &AudioPlayer::vuLevelsChanged, this,
                [this, control](qreal fl, qreal fr, qreal sl, qreal sr) {
            emit control->vuLevelsChanged(m_slot, fl, fr, sl, sr);
        });
        connect(m_audio, &AudioPlayer::statusChanged, this, [this](AudioStatus status) {
            if (status == AUDIO_ERROR) {
                m_failed = true;
                // Defer transport changes until the decoder's callback has returned.
                QTimer::singleShot(0, this, [this] {
                    if (m_failed) {
                        m_player->stop();
                        POPUPERRORMSG("Video audio", m_audio->audioErrorString());
                    }
                });
            }
        });
#ifdef IS_QT6
        const bool sourceAccepted = m_audio->setSourceFilename(m_path, m_name);
#else
        // Native planar AAC fails negotiation in Qt 5's GStreamer decoder.
        // Request interleaved PCM using the actual audio track's format.
        const bool sourceAccepted = m_audio->setSourceFilename(m_path, m_name, m_decodeFormat);
#endif
        if (!sourceAccepted)
            return;
        m_audio->seekPlayPosMs(m_player->position());
    }
    if (!m_audio || m_failed)
        return;
    const qint64 position = m_player->position();
    const bool jumpedBack = m_lastVideoPosition >= 0 && position < m_lastVideoPosition;
    // The audio read cursor includes queued output. Allow that latency plus a
    // small tolerance, avoiding repeated resets during normal playback.
    const qint64 drift = m_audio->currentPlayPosMs() - position;
    const bool realign = !m_wasPlaying || jumpedBack || m_audio->state() == AUDIO_BUFFERING
        || drift < -80 || drift > m_bufferMs + 80;
    if (realign) {
        m_audio->seekPlayPosMs(position);
        if (!m_wasPlaying || m_audio->state() == AUDIO_STOPPED)
            m_audio->start(1);
        if (!m_wasPlaying)
            m_audio->pause(false);
    }
    m_wasPlaying = true;
    m_lastVideoPosition = position;
}
