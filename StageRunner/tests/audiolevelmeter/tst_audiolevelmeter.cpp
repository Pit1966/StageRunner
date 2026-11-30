// StageRunner - Copyright (C) 2026 Peter Steinmeyer
// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>
#include <QIODevice>
#include <future>
#include <vector>
#include "../../system/audiooutput/audiolevelmeter.h"

/** @brief Verify windowing, playback alignment, lifecycle changes, and nonblocking access. */
class AudioLevelMeterTest : public QObject
{
    Q_OBJECT
private:
    /**
     * @brief Feed constant stereo float samples at 48 kHz.
     * @param meter Meter under test.
     * @param frames Number of frames to supply.
     * @param left Constant left amplitude.
     * @param right Constant right amplitude.
     */
    static void feed(AudioLevelMeter &meter, int frames, float left, float right)
    {
        std::vector<float> pcm(frames * 2);
        for (int i = 0; i < frames; ++i) {
            pcm[2 * i] = left;
            pcm[2 * i + 1] = right;
        }
        meter.process(pcm.data(), frames, 2, 48000, [](float v) { return qreal(v); });
    }
private slots:
    /** @brief Verify that a 10 ms window spans separate audio reads. */
    void windowsSpanReadBoundaries()
    {
        AudioLevelMeter meter;
        qreal left = 0, right = 0;
        feed(meter, 479, -0.5f, 0.25f);
        QVERIFY(meter.take(479, left, right));
        QCOMPARE(left, qreal(0));
        feed(meter, 1, -0.5f, 0.25f);
        QVERIFY(meter.take(480, left, right));
        QCOMPARE(left, qreal(0.5));
        QCOMPARE(right, qreal(0.25));
    }

    /** @brief Verify that prefetched impulses appear only when their playback position is reached. */
    void prefetchedImpulseIsNotShownEarly()
    {
        AudioLevelMeter meter;
        feed(meter, 4800, 0, 0); // first 100 ms silent
        feed(meter, 480, -0.75f, -0.75f);
        feed(meter, 4320, 0, 0); // remainder of the second 100 ms silent
        qreal left = 0, right = 0;
        QVERIFY(meter.take(4800, left, right));
        QCOMPARE(left, qreal(0));
        QVERIFY(meter.take(5280, left, right));
        QCOMPARE(left, qreal(0.75));
        QCOMPARE(right, qreal(0.75));
        // A stationary output position (pause) must retain the displayed level.
        QVERIFY(meter.take(5280, left, right));
        QCOMPARE(left, qreal(0.75));
        QVERIFY(meter.take(6240, left, right));
        QCOMPARE(left, qreal(0));
        // A delayed UI tick must not replay an old impulse.
        QVERIFY(meter.take(9600, left, right));
        QCOMPARE(left, qreal(0));
    }

    /** @brief Verify RMS energy averaging and independent maxima in the display interval. */
    void rmsAndIndependentChannelMaxima()
    {
        AudioLevelMeter meter;
        feed(meter, 240, 1, 0);
        feed(meter, 240, 0, 0);
        feed(meter, 480, 0, -0.5f);
        qreal left = 0, right = 0;
        QVERIFY(meter.take(960, left, right));
        QVERIFY(qAbs(left - std::sqrt(0.5)) < 1e-12);
        QCOMPARE(right, qreal(0.5));
    }

    /** @brief Verify that seeking clears history without rewinding the output stream counter. */
    void seekAndRestartResetDifferentClocks()
    {
        AudioLevelMeter meter;
        feed(meter, 600, 1, 1);
        meter.reset();
        qreal left = 0, right = 0;
        QVERIFY(meter.take(600, left, right));
        QCOMPARE(left, qreal(0));
        feed(meter, 360, 0.5f, 0.5f);
        QVERIFY(meter.take(960, left, right));
        QCOMPARE(left, qreal(0));
        feed(meter, 120, 0.5f, 0.5f);
        QVERIFY(meter.take(1080, left, right));
        QCOMPARE(left, qreal(0.5));
        meter.reset(true);
        feed(meter, 480, 0.25f, 0.25f);
        QVERIFY(meter.take(480, left, right));
        QCOMPARE(left, qreal(0.25));
    }

    /** @brief Verify integer normalization, mono duplication, and 44.1 kHz window length. */
    void integerFormatsAnd44100Hz()
    {
        AudioLevelMeter meter;
        std::vector<qint16> pcm16(441, -16384);
        meter.process(pcm16.data(), 441, 1, 44100,
                      [](qint16 v) { return qreal(v) / 32768; });
        qreal left = 0, right = 0;
        QVERIFY(meter.take(441, left, right));
        QCOMPARE(left, qreal(0.5));
        QCOMPARE(right, left);
        meter.reset(true);
        std::vector<qint32> pcm32(480 * 2, -1073741824);
        meter.process(pcm32.data(), 480, 2, 48000,
                      [](qint32 v) { return qreal(v) / 2147483648.0; });
        QVERIFY(meter.take(480, left, right));
        QCOMPARE(left, qreal(0.5));
        QCOMPARE(right, left);
    }

    /** @brief Verify buffer compensation and both signs of the additional display offset. */
    void bufferOccupancyAndManualOffset()
    {
        // 200 ms delivered, 100 ms still queued: display position is 100 ms.
        QCOMPARE(AudioLevelMeter::displayFrame(38400, 19200, 0, 4, 48000, 0), qint64(4800));
        // Half the output buffer has drained: advance to 150 ms.
        QCOMPARE(AudioLevelMeter::displayFrame(38400, 19200, 9600, 4, 48000, 0), qint64(7200));
        QCOMPARE(AudioLevelMeter::displayFrame(38400, 19200, 0, 4, 48000, 50), qint64(2400));
        QCOMPARE(AudioLevelMeter::displayFrame(38400, 19200, 0, 4, 48000, -50), qint64(7200));
        AudioLevelMeter meter;
        feed(meter, 480, 1, 1);
        qreal left = 1, right = 1;
        QVERIFY(meter.take(AudioLevelMeter::displayFrame(1920, 19200, 19200, 4, 48000, 50), left, right));
        QCOMPARE(left, qreal(0));
        QCOMPARE(AudioLevelMeter::displayFrame(0, 19200, 99999, 4, 48000, 0), qint64(0));
        QCOMPARE(AudioLevelMeter::displayFrame(100, 0, 0, 0, 48000, 0), qint64(-1));
    }

    /** @brief Verify bounded storage replaces old entries while retaining recent timestamps. */
    void ringOverflowDropsOnlyOldMeasurements()
    {
        AudioLevelMeter meter;
        feed(meter, 480 * 600, 0.5f, 0.25f);
        qreal left = 0, right = 0;
        QVERIFY(meter.take(480, left, right));
        QCOMPARE(left, qreal(0));
        QVERIFY(meter.take(480 * 600, left, right));
        QCOMPARE(left, qreal(0.5));
        QCOMPARE(right, qreal(0.25));
    }

    /** @brief Verify contention never blocks audio and skipped frames do not shift later windows. */
    void audioReaderDoesNotWaitForBusyMeter()
    {
        AudioLevelMeter meter;
        std::promise<void> entered, release;
        auto released = release.get_future();
        float sample = 0;
        auto holder = std::async(std::launch::async, [&]() {
            meter.process(&sample, 1, 1, 48000, [&](float v) {
                entered.set_value();
                released.wait();
                return qreal(v);
            });
        });
        entered.get_future().wait();
        auto reader = std::async(std::launch::async, [&]() { feed(meter, 480, 1, 1); });
        const bool returned = reader.wait_for(std::chrono::seconds(1)) == std::future_status::ready;
        qreal left = 0, right = 0;
        const bool displayReturned = !meter.take(481, left, right);
        release.set_value();
        reader.get();
        holder.get();
        QVERIFY(returned);
        QVERIFY(displayReturned);
        feed(meter, 480, 0.25f, 0.25f);
        QVERIFY(meter.take(960, left, right));
        QCOMPARE(left, qreal(0));
        QVERIFY(meter.take(961, left, right));
        QCOMPARE(left, qreal(0.25));
    }

    /** @brief Verify the QIODevice byte cursor excludes internal read-ahead, as used by the backend. */
    void devicePositionExcludesPrefetch()
    {
        /** @brief Buffered PCM fixture mirroring AudioIODevice's default nonsequential behavior. */
        class Source : public QIODevice
        {
        public:
            qint64 fetched = 0;
            /** @brief Supply silence and count bytes fetched into QIODevice's internal buffer. */
            qint64 readData(char *data, qint64 size) override
            {
                memset(data, 0, size_t(size));
                fetched += size;
                return size;
            }
            /** @brief Reject writes to this read-only fixture. */
            qint64 writeData(const char *, qint64) override { return -1; }
        } source;
        QVERIFY(source.open(QIODevice::ReadOnly));
        QCOMPARE(source.read(3840).size(), 3840);
        QCOMPARE(source.pos(), qint64(3840));
        QVERIFY(source.fetched >= source.pos());
        QCOMPARE(source.read(3840).size(), 3840);
        QCOMPARE(source.pos(), qint64(7680));
        QCOMPARE(AudioLevelMeter::displayFrame(source.pos(), 19200, 15360, 4, 48000, 0), qint64(960));
        source.close();
        QVERIFY(source.open(QIODevice::ReadOnly));
        QCOMPARE(source.pos(), qint64(0));
    }
};
QTEST_APPLESS_MAIN(AudioLevelMeterTest)
#include "tst_audiolevelmeter.moc"
