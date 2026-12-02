#include <QtTest>
#include <limits>
#include "../../system/audiooutput/videoaudiolevels.h"

class VideoAudioLevelsTest : public QObject
{
    Q_OBJECT
private slots:
    void formats_data()
    {
        QTest::addColumn<int>("sampleFormat");
        QTest::newRow("uint8") << int(QAudioFormat::UInt8);
        QTest::newRow("int16") << int(QAudioFormat::Int16);
        QTest::newRow("int32") << int(QAudioFormat::Int32);
        QTest::newRow("float") << int(QAudioFormat::Float);
    }
    void formats()
    {
        QFETCH(int, sampleFormat);
        QAudioFormat f;
        f.setSampleRate(48000);
        f.setChannelCount(1);
        f.setSampleFormat(QAudioFormat::SampleFormat(sampleFormat));
        QAudioBuffer b(2, f);
        switch (f.sampleFormat()) {
        case QAudioFormat::UInt8: b.data<quint8>()[0] = 192; b.data<quint8>()[1] = 64; break;
        case QAudioFormat::Int16: b.data<qint16>()[0] = 16384; b.data<qint16>()[1] = -16384; break;
        case QAudioFormat::Int32: b.data<qint32>()[0] = 1073741824; b.data<qint32>()[1] = -1073741824; break;
        case QAudioFormat::Float: b.data<float>()[0] = .5f; b.data<float>()[1] = -.5f; break;
        default: QFAIL("Unexpected format");
        }
        const auto levels = VideoAudioLevels::measure(b);
        QVERIFY(qAbs(levels.values[0] - .9) < .01);
        QCOMPARE(levels.values[0], levels.values[1]);
        QCOMPARE(levels.channels, 2);
        QCOMPARE(levels.values[2], 0.0);
    }
    void surroundMapping()
    {
        QAudioFormat f;
        f.setSampleRate(48000);
        f.setSampleFormat(QAudioFormat::Float);
        f.setChannelConfig(QAudioFormat::ChannelConfigSurround5Dot1);
        QAudioBuffer b(2, f);
        for (int i = 0; i < b.sampleCount(); ++i) b.data<float>()[i] = 1;
        const QAudioFormat::AudioChannelPosition positions[] = {
            QAudioFormat::FrontLeft, QAudioFormat::FrontRight,
            QAudioFormat::BackLeft, QAudioFormat::BackRight};
        for (int c = 0; c < 4; ++c) {
            int offset = f.channelOffset(positions[c]);
            QVERIFY(offset >= 0);
            b.data<float>()[offset] = (c + 1) * .1f;
            b.data<float>()[f.channelCount() + offset] = -(c + 1) * .1f;
        }
        const auto levels = VideoAudioLevels::measure(b);
        QCOMPARE(levels.channels, 4);
        for (int c = 0; c < 4; ++c)
            QVERIFY(qAbs(levels.values[c] - .18 * (c + 1)) < .00001);
    }
    void emptyAndNonFinite()
    {
        QCOMPARE(VideoAudioLevels::measure(QAudioBuffer()).values[0], 0.0);
        QAudioFormat f;
        f.setSampleRate(48000); f.setChannelCount(2); f.setSampleFormat(QAudioFormat::Float);
        QAudioBuffer b(1, f);
        b.data<float>()[0] = std::numeric_limits<float>::quiet_NaN();
        b.data<float>()[1] = std::numeric_limits<float>::infinity();
        const auto levels = VideoAudioLevels::measure(b);
        QCOMPARE(levels.values[0], 0.0);
        QCOMPARE(levels.values[1], 0.0);
    }
};
QTEST_GUILESS_MAIN(VideoAudioLevelsTest)
#include "tst_videoaudiolevels.moc"
