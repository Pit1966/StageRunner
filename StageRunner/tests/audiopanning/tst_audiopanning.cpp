#include <QtTest>
#ifdef IS_QT6
#include "../../system/audiooutput/audioiodevice6.h"
#else
#include "../../system/audiooutput/audioiodevice.h"
#endif
#include "../../system/log.h"
#include <QtEndian>
#include <cstring>
#include <limits>

class PanningDevice : public AudioIODevice
{
public:
    using AudioIODevice::AudioIODevice;
    using AudioIODevice::calcPanning;
};

class TestAudioPanning : public QObject
{
    Q_OBJECT
    AudioFormat format(AudioFormat::SampleFormat type, int channels = 2)
    {
        AudioFormat result = AudioFormat::defaultFormat();
        result.setSampleFormat(type);
        result.setChannelCount(channels);
#ifdef IS_QT5
        result.setByteOrder(QSysInfo::ByteOrder == QSysInfo::LittleEndian
            ? QAudioFormat::LittleEndian : QAudioFormat::BigEndian);
#endif
        return result;
    }
    void apply(char *data, int size, const AudioFormat &format, int pan)
    {
        PanningDevice device(format);
        device.setPanning(pan, 200);
        device.calcPanning(data, size, format);
    }
    double halfGain() const
    {
        return QAudio::convertVolume(0.5, QAudio::LogarithmicVolumeScale, QAudio::LinearVolumeScale);
    }
private slots:
    void initTestCase() { logThread = new Log; }
    void cleanupTestCase() { delete logThread; logThread = nullptr; }
    void int32Extremes()
    {
        const qint32 lo = std::numeric_limits<qint32>::min();
        const qint32 hi = std::numeric_limits<qint32>::max();
        qint32 samples[] = {lo, hi, hi, lo};
        auto f = format(AudioFormat::Int32);
        apply(reinterpret_cast<char *>(samples), sizeof(samples), f, 150);
        QCOMPARE(samples[0], qint32(qRound64(lo * halfGain())));
        QCOMPARE(samples[2], qint32(qRound64(hi * halfGain())));
        QCOMPARE(samples[1], hi); QCOMPARE(samples[3], lo);
        apply(reinterpret_cast<char *>(samples), sizeof(samples), f, 1);
        QCOMPARE(samples[1], 0); QCOMPARE(samples[3], 0);
        apply(reinterpret_cast<char *>(samples), sizeof(samples), f, 200);
        QCOMPARE(samples[0], 0); QCOMPARE(samples[2], 0);
    }
    void floatBalance()
    {
        float samples[] = {-0.75f, 0.5f, 2.0f, -2.0f};
        auto f = format(AudioFormat::Float);
        apply(reinterpret_cast<char *>(samples), sizeof(samples), f, 51);
        QCOMPARE(samples[0], -0.75f); QCOMPARE(samples[1], float(0.5 * halfGain()));
        QCOMPARE(samples[2], 2.0f); QCOMPARE(samples[3], float(-2.0 * halfGain()));
        apply(reinterpret_cast<char *>(samples), sizeof(samples), f, 200);
        QCOMPARE(samples[0], 0.0f); QCOMPARE(samples[2], 0.0f);
    }
    void channelAndBufferBoundaries()
    {
        qint32 samples[] = {100, -200, 300, -400, 500};
        auto f = format(AudioFormat::Int32, 4);
        apply(reinterpret_cast<char *>(samples), sizeof(samples), f, 200);
        QCOMPARE(samples[0], 0); QCOMPARE(samples[1], -200);
        QCOMPARE(samples[2], 300); QCOMPARE(samples[3], -400);
        QCOMPARE(samples[4], 500); // Incomplete frame is untouched.
        f.setChannelCount(0);
        apply(reinterpret_cast<char *>(samples), sizeof(samples), f, 1);
        QCOMPARE(samples[1], -200);
        f.setChannelCount(1);
        apply(reinterpret_cast<char *>(samples + 4), 4, f, 150);
        QCOMPARE(samples[4], qint32(qRound64(500 * halfGain())));
    }
    void unalignedBuffer()
    {
        QByteArray bytes(9, '\0');
        qint32 values[] = {123456, -246800};
        std::memcpy(bytes.data() + 1, values, 8);
        apply(bytes.data() + 1, 8, format(AudioFormat::Int32), 150);
        std::memcpy(values, bytes.constData() + 1, 8);
        QCOMPARE(values[0], qint32(qRound64(123456 * halfGain())));
        QCOMPARE(values[1], -246800);
    }
#ifdef IS_QT5
    void bigEndian()
    {
        QByteArray bytes = QByteArray::fromHex("40000000c0000000");
        auto f = format(AudioFormat::Int32);
        f.setByteOrder(QAudioFormat::BigEndian);
        apply(bytes.data(), bytes.size(), f, 150);
        QCOMPARE(qFromBigEndian<qint32>(bytes.constData()), qint32(qRound64(1073741824 * halfGain())));
        QCOMPARE(bytes.mid(4), QByteArray::fromHex("c0000000"));
        bytes = QByteArray::fromHex("3f800000bf800000");
        f.setSampleFormat(AudioFormat::Float);
        apply(bytes.data(), bytes.size(), f, 150);
        const quint32 bits = qFromBigEndian<quint32>(bytes.constData());
        float value;
        std::memcpy(&value, &bits, sizeof(value));
        QCOMPARE(value, float(halfGain()));
        QCOMPARE(bytes.mid(4), QByteArray::fromHex("bf800000"));
    }
#endif
};
QTEST_GUILESS_MAIN(TestAudioPanning)
#include "tst_audiopanning.moc"
