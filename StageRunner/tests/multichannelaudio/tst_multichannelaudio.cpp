#include <QtTest>
#include <QAudioDecoder>
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QAudioSink>
#include <QMediaDevices>
#else
#include <QAudioOutput>
#endif
#include "../../system/audiooutput/multichannelaudiobuffer.h"
#include <QTemporaryFile>
#include <QTemporaryDir>
#include <QProcess>
#include <QStandardPaths>
#include <QtEndian>
#include <limits>
#include <cmath>
#include "../../system/audiooutput/audiofileinfo.h"
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include "../../system/audiooutput/multichannelaudiodevice6.h"
#else
#include "../../system/audiooutput/multichannelaudiodevice.h"
#endif

namespace {
QAudioFormat format(int channels, int bits = 16, bool floatingPoint = false)
{
    QAudioFormat f;
    f.setSampleRate(48000); f.setChannelCount(channels);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    f.setSampleFormat(floatingPoint ? QAudioFormat::Float : bits == 8 ? QAudioFormat::UInt8 :
                      bits == 16 ? QAudioFormat::Int16 : QAudioFormat::Int32);
#else
    f.setCodec("audio/pcm");
    f.setSampleSize(bits);
    f.setSampleType(floatingPoint ? QAudioFormat::Float : bits == 8 ? QAudioFormat::UnSignedInt : QAudioFormat::SignedInt);
    f.setByteOrder(QAudioFormat::LittleEndian);
#endif
    return f;
}
QByteArray pcm(std::initializer_list<qint16> values)
{
    QByteArray data(int(values.size()) * 2, '\0');
    int offset = 0;
    for (qint16 value : values) { qToLittleEndian(value, data.data() + offset); offset += 2; }
    return data;
}
QByteArray wave(const QByteArray &data, int channels)
{
    QByteArray result;
    QDataStream s(&result, QIODevice::WriteOnly);
    s.setByteOrder(QDataStream::LittleEndian);
    s.writeRawData("RIFF", 4); s << quint32(60 + data.size()); s.writeRawData("WAVEfmt ", 8);
    s << quint32(40) << quint16(0xfffe) << quint16(channels) << quint32(48000)
      << quint32(48000 * channels * 2) << quint16(channels * 2) << quint16(16)
      << quint16(22) << quint16(16) << quint32(channels == 4 ? 0x33 : 0x3f);
    const QByteArray guid = QByteArray::fromHex("0100000000001000800000aa00389b71");
    s.writeRawData(guid.constData(), guid.size());
    s.writeRawData("data", 4); s << quint32(data.size()); s.writeRawData(data.constData(), data.size());
    return result;
}
}

class TestMultiChannelAudio : public QObject
{
    Q_OBJECT
private slots:
    void routing_data()
    {
        QTest::addColumn<int>("channels"); QTest::addColumn<QByteArray>("input"); QTest::addColumn<QByteArray>("expected");
        QTest::newRow("mono") << 1 << pcm({1000}) << pcm({1000,1000,0,0});
        QTest::newRow("stereo") << 2 << pcm({1000,-2000}) << pcm({1000,-2000,0,0});
        QTest::newRow("quad") << 4 << pcm({1000,2000,3000,4000}) << pcm({1000,2000,3000,4000});
        QTest::newRow("5.1") << 6 << pcm({1000,2000,3000,4000,5000,6000}) << pcm({1000,2000,5000,6000});
        QTest::newRow("center-lfe-only") << 6 << pcm({0,0,32767,-32768,0,0}) << pcm({0,0,0,0});
    }
    void routing()
    {
        QFETCH(int,channels); QFETCH(QByteArray,input); QFETCH(QByteArray,expected);
        MultiChannelAudioDevice device; QString error;
        QVERIFY2(device.appendBuffer(QAudioBuffer(input, format(channels)), &error), qPrintable(error));
        device.finishDecoding();
        QCOMPARE(device.read(64), expected); QVERIFY(device.atEnd());
        QCOMPARE(device.audioFormat().channelCount(),4);
    }
    void conversion()
    {
        MultiChannelAudioDevice device; QString error;
        auto f = format(4);
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
        f.setByteOrder(QAudioFormat::BigEndian);
        QVERIFY(device.appendBuffer(QAudioBuffer(QByteArray::fromHex("80007fff0100ff00"),f), &error));
        device.finishDecoding(); QCOMPARE(device.read(8),pcm({-32768,32767,256,-256}));
        device.resetAudio(); f=format(4,24);
        QVERIFY(device.appendBuffer(QAudioBuffer(QByteArray::fromHex("000080ffff7f00010000ffff"),f), &error));
        QCOMPARE(device.read(8),pcm({-32768,32767,1,-1}));
#endif
        device.resetAudio(); f=format(4,32);
        QVERIFY(device.appendBuffer(QAudioBuffer(QByteArray::fromHex("00000080ffffff7f000001000000ffff"),f), &error));
        QCOMPARE(device.read(8),pcm({-32768,32767,1,-1}));
        device.resetAudio(); f=format(4,8);
        QVERIFY(device.appendBuffer(QAudioBuffer(QByteArray::fromHex("0080ff40"),f), &error));
        QCOMPARE(device.read(8),pcm({-32768,0,32512,-16384}));
        device.resetAudio(); f=format(4,32,true);
        QByteArray data=QByteArray::fromHex("0000803f000080bf0000003f0000c07f");
        QVERIFY(device.appendBuffer(QAudioBuffer(data,f), &error));
        QCOMPARE(device.read(8),pcm({32767,-32768,16384,0}));
    }
    void loopsAndPanning()
    {
        MultiChannelAudioDevice device; QString error;
        const auto source=pcm({1000,2000,3000,4000});
        QVERIFY(device.appendBuffer(QAudioBuffer(source,format(4)), &error));
        device.finishDecoding(); device.setLoopCount(3);
        QCOMPARE(device.read(80), source+source+source); QVERIFY(device.atEnd()); QCOMPARE(device.currentLoop(),3);
        QVERIFY(device.seekMs(0)); device.setLoopCount(-1); QVERIFY(device.bytesAvailable()>0); device.setPanning(200,200);
        const auto right=pcm({0,2000,0,4000});
        QCOMPARE(device.read(24),right+right+right); QVERIFY(!device.atEnd());
        device.setPanning(0,200); QVERIFY(device.seekMs(0)); QCOMPARE(device.read(8),source);
    }
    void seekAndStreaming()
    {
        MultiChannelAudioDevice device; QString error;
        QVERIFY(device.seekMs(1));
        QByteArray first; for (int i=0;i<48;++i) first+=pcm({1,2,3,4});
        QVERIFY(device.appendBuffer(QAudioBuffer(first,format(4)), &error));
        QCOMPARE(device.read(8),QByteArray(8,'\0')); QCOMPARE(device.positionUs(),qint64(1000));
        QVERIFY(device.appendBuffer(QAudioBuffer(pcm({5,6,7,8}),format(4)), &error));
        device.finishDecoding(); QCOMPARE(device.read(8),pcm({5,6,7,8})); QVERIFY(device.atEnd());
        QVERIFY(!device.seekMs(1000)); QVERIFY(!device.seekMs(-1));
        QVERIFY(device.seekMs(0)); QCOMPARE(device.read(8),pcm({1,2,3,4}));
        const auto generation=device.generation(); device.resetAudio(); QVERIFY(device.generation()!=generation);
    }
    void formatValidation()
    {
        MultiChannelAudioDevice device; QString error;
        QVERIFY(!device.appendBuffer(QAudioBuffer(pcm({1,2,3}),format(3)), &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(device.appendBuffer(QAudioBuffer(pcm({1,2,3,4}),format(4)), &error));
        auto changed=format(4); changed.setSampleRate(44100);
        QVERIFY(!device.appendBuffer(QAudioBuffer(pcm({1,2,3,4}),changed), &error));
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    void speakerLayouts()
    {
        MultiChannelAudioDevice device; QString error;
        auto f = format(6);
        f.setChannelConfig(QAudioFormat::channelConfig(QAudioFormat::FrontLeft, QAudioFormat::FrontRight,
            QAudioFormat::FrontCenter, QAudioFormat::LFE, QAudioFormat::SideLeft, QAudioFormat::SideRight));
        QVERIFY2(device.appendBuffer(QAudioBuffer(pcm({1,2,3,4,5,6}),f), &error), qPrintable(error));
        QCOMPARE(device.read(8),pcm({1,2,5,6}));
        QCOMPARE(device.audioFormat().channelOffset(QAudioFormat::BackLeft),2);
        // Same count and sample format, but a different layout within one stream.
        f.setChannelConfig(QAudioFormat::ChannelConfigSurround5Dot1);
        QVERIFY(!device.appendBuffer(QAudioBuffer(pcm({1,2,3,4,5,6}),f), &error));
        device.resetAudio();
        QVERIFY(device.appendBuffer(QAudioBuffer(pcm({1,2,3,4,5,6}),f), &error));
        QCOMPARE(device.read(8),pcm({1,2,5,6}));
        device.resetAudio();
        f.setChannelConfig(QAudioFormat::channelConfig(QAudioFormat::FrontLeft, QAudioFormat::FrontRight,
            QAudioFormat::FrontCenter, QAudioFormat::BackCenter));
        QVERIFY(!device.appendBuffer(QAudioBuffer(pcm({1,2,3,4}),f), &error));
        device.resetAudio();
        f.setChannelConfig(QAudioFormat::channelConfig(QAudioFormat::FrontLeft, QAudioFormat::FrontRight,
            QAudioFormat::SideLeft, QAudioFormat::SideRight));
        QVERIFY(device.appendBuffer(QAudioBuffer(pcm({1,2,3,4}),f), &error));
        QCOMPARE(device.read(8),pcm({1,2,3,4}));
    }
#endif
    void outputBufferSizing()
    {
        const auto f = format(4);
        QCOMPARE(MultiChannelAudio::outputBufferSize(12000, f, "pulseaudio"), 15360);
#ifdef Q_OS_LINUX
        QCOMPARE(MultiChannelAudio::outputBufferSize(12000, f, "default"), 15360);
#endif
        for (int requested : {1, 5000, 7680, 12000, 16384, 32768}) {
            const int size = MultiChannelAudio::outputBufferSize(requested, f, "pulse");
            QVERIFY(size >= requested);
            QVERIFY(size >= 2 * f.bytesForDuration(20000));
            QCOMPARE(size % f.bytesForDuration(20000), 0);
        }
        auto cd = f; cd.setSampleRate(44100);
        QCOMPARE(MultiChannelAudio::outputBufferSize(12000, cd, "pulse"), 14112);
        QCOMPARE(MultiChannelAudio::outputBufferSize(0, f, "pulse"), 0);
        QCOMPARE(MultiChannelAudio::outputBufferSize(12000, f, "alsa"), 12000);
    }
    void outputWithSmallBuffer()
    {
        // Explicit opt-in: this opens a real output device, always muted.
        if (!qEnvironmentVariableIsSet("STAGERUNNER_TEST_AUDIO_OUTPUT"))
            QSKIP("Set STAGERUNNER_TEST_AUDIO_OUTPUT=1 to run the muted output regression test");
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        const auto outputDevice = QMediaDevices::defaultAudioOutput();
#else
        const auto outputDevice = QAudioDeviceInfo::defaultOutputDevice();
#endif
        auto f = format(4);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        f.setChannelConfig(QAudioFormat::channelConfig(QAudioFormat::FrontLeft, QAudioFormat::FrontRight,
            QAudioFormat::BackLeft, QAudioFormat::BackRight));
#endif
        QVERIFY2(outputDevice.isFormatSupported(f), "Test requires a four-channel 48 kHz output");
        MultiChannelAudioDevice device; QString error;
        QVERIFY(device.appendBuffer(QAudioBuffer(QByteArray(48000 * 8, '\0'), f), &error));
        device.finishDecoding();
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        QAudioSink output(outputDevice, f);
        const QString realm;
#else
        QAudioOutput output(outputDevice, f);
        const QString realm = outputDevice.realm();
#endif
        output.setVolume(0);
        output.setBufferSize(MultiChannelAudio::outputBufferSize(12000, f, realm));
        output.start(&device);
        QTRY_VERIFY_WITH_TIMEOUT(device.positionUs() > 20000, 1000);
        QTRY_COMPARE_WITH_TIMEOUT(output.state(), QAudio::IdleState, 3000);
        QCOMPARE(device.positionUs(), qint64(1000000));
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        // Qt 6's backend clock need not equal the exact number of frames consumed.
        // Require elapsed playback within one output buffer of the full duration;
        // the device position above checks the exact frame count separately.
        QVERIFY(qAbs(output.processedUSecs() - 1000000) <= f.durationForBytes(output.bufferSize()));
#else
        QCOMPARE(output.processedUSecs(), qint64(1000000));
#endif
        output.stop();
    }
    void waveLayouts()
    {
        QTemporaryFile file; QVERIFY(file.open()); QString error;
        QByteArray data = wave(pcm({1,2,3,4}),4);
        file.write(data); file.flush();
        QVERIFY(MultiChannelAudioDevice::validateSourceLayout(file.fileName(),&error));
        // FL/FR/FC/BC is not the quad layout requested for this backend.
        qToLittleEndian(quint32(0x107),data.data()+40);
        file.resize(0); file.seek(0); file.write(data); file.flush();
        QVERIFY(!MultiChannelAudioDevice::validateSourceLayout(file.fileName(),&error));
        qToLittleEndian(quint32(0x603),data.data()+40);
        file.resize(0); file.seek(0); file.write(data); file.flush();
        QVERIFY(MultiChannelAudioDevice::validateSourceLayout(file.fileName(),&error));
    }
    void silentVideoMetadata()
    {
        const auto ffmpeg = QStandardPaths::findExecutable("ffmpeg");
        if (ffmpeg.isEmpty() || QStandardPaths::findExecutable("mediainfo").isEmpty())
            QSKIP("ffmpeg and mediainfo are needed for the silent-video regression test");
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath("silent.mp4");
        QProcess process;
        process.start(ffmpeg, {"-v", "error", "-f", "lavfi", "-i",
            "color=size=64x64:rate=25:duration=1", "-an", "-c:v", "mpeg4", path});
        QVERIFY(process.waitForFinished(10000));
        QCOMPARE(process.exitCode(), 0);
        AudioFileInfo info(path);
        QCOMPARE(info.audioTrackStatus(), AudioFileInfo::UnknownAudioTracks);
        QVERIFY(info.inspectFile());
        QCOMPARE(info.audioTrackStatus(), AudioFileInfo::NoAudioTrack);
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
        QVERIFY(!info.pcmDecodeFormat().isValid());
#endif
        // Reusing an inspector after a failed read must not retain "no audio".
        QVERIFY(QFile::remove(path));
        QVERIFY(!info.inspectFile());
        QCOMPARE(info.audioTrackStatus(), AudioFileInfo::UnknownAudioTracks);
    }
    void aacVideo_data()
    {
        QTest::addColumn<int>("channels");
        QTest::newRow("quad-aac-mov") << 4;
        QTest::newRow("5.1-aac-mov") << 6;
    }
    void aacVideo()
    {
        QFETCH(int, channels);
        const auto ffmpeg = QStandardPaths::findExecutable("ffmpeg");
        if (ffmpeg.isEmpty() || QStandardPaths::findExecutable("mediainfo").isEmpty())
            QSKIP("ffmpeg and mediainfo are needed for the AAC regression test");
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QByteArray input;
        constexpr double pi = 3.14159265358979323846;
        for (int frame = 0; frame < 48000; ++frame) {
            for (int channel = 0; channel < channels; ++channel)
                input += pcm({qint16(10000 * std::sin(2 * pi * (300 + channel * 200) * frame / 48000))});
        }
        QFile wav(dir.filePath("source.wav"));
        QVERIFY(wav.open(QIODevice::WriteOnly));
        wav.write(wave(input, channels));
        wav.close();
        const QString path = dir.filePath("aac.mov");
        QProcess process;
        process.start(ffmpeg, {"-v", "error", "-i", wav.fileName(), "-f", "lavfi", "-i",
            "color=size=64x64:rate=25:duration=1", "-map", "1:v", "-map", "0:a",
            "-c:v", "mpeg4", "-c:a", "aac", "-b:a", "384k", path});
        QVERIFY(process.waitForFinished(10000));
        QCOMPARE(process.exitCode(), 0);
        AudioFileInfo info(path);
        QVERIFY(info.inspectFile());
        QCOMPARE(info.audioTrackStatus(), AudioFileInfo::HasAudioTrack);
        QAudioDecoder decoder;
        MultiChannelAudioDevice device;
        QString error;
        int decodedChannels = 0;
        connect(&decoder, &QAudioDecoder::bufferReady, this, [&] {
            const auto buffer = decoder.read();
            decodedChannels = buffer.format().channelCount();
            if (!device.appendBuffer(buffer, &error)) decoder.stop();
        });
        QSignalSpy finished(&decoder, &QAudioDecoder::finished);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        decoder.setSource(QUrl::fromLocalFile(path));
#else
        const auto requested = info.pcmDecodeFormat();
        QVERIFY(requested.isValid());
        QCOMPARE(requested.channelCount(), channels);
        QCOMPARE(requested.sampleRate(), 48000);
        decoder.setSourceFilename(path);
        decoder.setAudioFormat(requested);
#endif
        decoder.start();
        QVERIFY2(finished.wait(20000), qPrintable(decoder.errorString() + error));
        QCOMPARE(decodedChannels, channels);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        device.finishDecoding();
        const auto output = device.readAll();
        QVERIFY(output.size() >= 47000 * 8);
        // AAC is lossy and may add padding. Check channel identity via each
        // tone's spectral energy, independent of phase/delay and exact samples.
        for (int out = 0; out < 4; ++out) {
            const int source = channels == 6 && out >= 2 ? out + 2 : out;
            double energy[6] = {};
            const int frames = output.size() / 8;
            for (int tone = 0; tone < channels; ++tone) {
                double real = 0, imag = 0;
                for (int frame = 0; frame < frames; ++frame) {
                    const double sample = qFromLittleEndian<qint16>(output.constData() + frame * 8 + out * 2);
                    const double angle = 2 * pi * (300 + tone * 200) * frame / 48000;
                    real += sample * std::cos(angle);
                    imag += sample * std::sin(angle);
                }
                energy[tone] = real * real + imag * imag;
            }
            QVERIFY(energy[source] > 1e12);
            for (int tone = 0; tone < channels; ++tone)
                if (tone != source) QVERIFY(energy[tone] < energy[source] * 0.01);
        }
    }
    void decoderPreservesChannels_data()
    {
        QTest::addColumn<int>("channels"); QTest::addColumn<bool>("flac"); QTest::addColumn<bool>("video");
        QTest::newRow("quad-wav")<<4<<false<<false; QTest::newRow("5.1-wav")<<6<<false<<false;
        QTest::newRow("quad-flac")<<4<<true<<false; QTest::newRow("5.1-flac")<<6<<true<<false;
        QTest::newRow("quad-video")<<4<<true<<true; QTest::newRow("5.1-video")<<6<<true<<true;
    }
    void decoderPreservesChannels()
    {
        QFETCH(int,channels); QFETCH(bool,flac); QFETCH(bool,video);
        QTemporaryFile file; QVERIFY(file.open());
        QByteArray input;
        const auto frame=channels==4 ? pcm({1000,2000,5000,6000}) : pcm({1000,2000,3000,4000,5000,6000});
        for(int i=0;i<48000;++i) input+=frame;
        file.write(wave(input,channels)); file.flush();
        QString path = file.fileName();
        QTemporaryDir converted;
        if (flac) {
            const auto ffmpeg = QStandardPaths::findExecutable("ffmpeg");
            if (ffmpeg.isEmpty()) QSKIP("ffmpeg is needed to generate the FLAC integration fixture");
            const auto flacPath = converted.filePath(video ? "fixture.mkv" : "fixture.flac");
            QProcess process;
            QStringList args = {"-v", "error", "-i", path};
            if (video)
                args << "-f" << "lavfi" << "-i" << "color=size=64x64:rate=25:duration=1"
                     << "-map" << "1:v" << "-map" << "0:a" << "-c:v" << "ffv1";
            args << "-c:a" << "flac" << flacPath;
            process.start(ffmpeg, args);
            QVERIFY(process.waitForFinished(10000)); QCOMPARE(process.exitCode(),0);
            path = flacPath;
        }
        QAudioDecoder decoder; MultiChannelAudioDevice device; QString error; int decodedChannels=0;
        connect(&decoder,&QAudioDecoder::bufferReady,this,[&] {
            auto buffer=decoder.read(); decodedChannels=buffer.format().channelCount();
            if (!device.appendBuffer(buffer,&error)) decoder.stop();
        });
        QSignalSpy finished(&decoder,&QAudioDecoder::finished);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        decoder.setSource(QUrl::fromLocalFile(path));
#else
        decoder.setSourceFilename(path);
#endif
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
        AudioFileInfo info(path);
        info.inspectFile();
        decoder.setAudioFormat(info.pcmDecodeFormat());
#endif
        decoder.start();
        QVERIFY2(finished.wait(10000),qPrintable(decoder.errorString()+error));
        QCOMPARE(decodedChannels,channels); QVERIFY2(error.isEmpty(),qPrintable(error));
        device.finishDecoding(); QByteArray output=device.readAll(); QCOMPARE(output.size(),48000*8);
        QCOMPARE(output.left(8),pcm({1000,2000,5000,6000}));
        QCOMPARE(output.right(8),pcm({1000,2000,5000,6000}));
    }
};
QTEST_GUILESS_MAIN(TestMultiChannelAudio)
#include "tst_multichannelaudio.moc"
