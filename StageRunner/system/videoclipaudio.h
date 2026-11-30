// StageRunner - Copyright (C) 2026 Peter Steinmeyer
// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VIDEOCLIPAUDIO_H
#define VIDEOCLIPAUDIO_H

#include <QObject>
#include <QTimer>
#include <QAudioFormat>

class QMediaPlayer;
class MultiChannelAudioBackend;
class FxClipItem;

/** Four-channel clip audio following the video player's transport. */
class VideoClipAudio : public QObject
{
public:
    explicit VideoClipAudio(QMediaPlayer *player);
    ~VideoClipAudio() override;
    void prepare(FxClipItem *clip, int slot);
    void setVolume(qreal gain);
    void setPanning(int pan);

private:
    void synchronize();
    void clear();
    QMediaPlayer *m_player;
    MultiChannelAudioBackend *m_audio = nullptr;
    QTimer m_timer;
    QAudioFormat m_decodeFormat;
    QString m_path;
    QString m_name;
    int m_slot = -1;
    int m_pan = 0;
    int m_bufferMs = 0;
    qreal m_gain = 1;
    bool m_failed = false;
    bool m_wasPlaying = false;
    qint64 m_lastVideoPosition = -1;
};
#endif
