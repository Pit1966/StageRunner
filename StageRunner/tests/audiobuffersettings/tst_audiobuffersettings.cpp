// StageRunner - Copyright (C) 2026 Peter Steinmeyer
// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>
#include "../../system/audiooutput/audiobuffersettings.h"
#include "../../system/audiooutput/multichannelaudiobuffer.h"

/** @brief Verify duration conversion, legacy migration, and safe PulseAudio alignment. */
class AudioBufferSettingsTest : public QObject
{
    Q_OBJECT
private:
    /**
     * @brief Construct a valid signed 16-bit PCM format for conversion tests.
     * @param rate Sample rate in Hz.
     * @param channels Number of output channels.
     * @return PCM format supported by the selected Qt version.
     */
    static QAudioFormat format(int rate, int channels)
    {
        QAudioFormat result;
        result.setSampleRate(rate);
        result.setChannelCount(channels);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        result.setSampleFormat(QAudioFormat::Int16);
#else
        result.setSampleSize(16);
        result.setSampleType(QAudioFormat::SignedInt);
        result.setByteOrder(QAudioFormat::LittleEndian);
        result.setCodec("audio/pcm");
#endif
        return result;
    }
private slots:
    /** @brief Verify that the default preserves the former stereo buffer duration. */
    void stereoDefault()
    {
        QCOMPARE(AudioBufferSettings::bytesForDuration(100, format(48000, 2)), 19200);
        QCOMPARE(AudioBufferSettings::bytesForDuration(40, format(48000, 2)), 7680);
        QCOMPARE(AudioBufferSettings::bytesForDuration(20, format(48000, 2)), 3840);
    }
    /** @brief Verify conversion uses actual channel count and sample rate. */
    void variableOutputFormat()
    {
        QCOMPARE(AudioBufferSettings::bytesForDuration(100, format(48000, 4)), 38400);
        QCOMPARE(AudioBufferSettings::bytesForDuration(100, format(44100, 4)), 35280);
        QCOMPARE(AudioBufferSettings::bytesForDuration(1, format(44100, 2)), 180);
        QCOMPARE(AudioBufferSettings::bytesForDuration(100, QAudioFormat()), 0);
    }
    /** @brief Verify old ignored values use a safe default and explicit byte values migrate. */
    void legacyMigration()
    {
        QCOMPARE(AudioBufferSettings::legacyDurationMs(19200), 100);
        QCOMPARE(AudioBufferSettings::legacyDurationMs(18000), 94);
        QCOMPARE(AudioBufferSettings::legacyDurationMs(16384), 86);
        QCOMPARE(AudioBufferSettings::legacyDurationMs(8192), 100);
        QCOMPARE(AudioBufferSettings::legacyDurationMs(100000), 521);
    }
    /** @brief Verify Qt 5 PulseAudio receives complete periods even for arbitrary millisecond values. */
    void pulseAlignment()
    {
        const QAudioFormat pcm = format(48000, 2);
        QCOMPARE(MultiChannelAudio::outputBufferSize(AudioBufferSettings::bytesForDuration(41, pcm), pcm, "pulse"), 11520);
        QCOMPARE(MultiChannelAudio::outputBufferSize(AudioBufferSettings::bytesForDuration(1, pcm), pcm, "pulse"), 7680);
        QCOMPARE(MultiChannelAudio::outputBufferSize(AudioBufferSettings::bytesForDuration(100, pcm), pcm, "pulse"), 19200);
    }
};
QTEST_APPLESS_MAIN(AudioBufferSettingsTest)
#include "tst_audiobuffersettings.moc"
