#include "decoderwarmup.h"

#include <QAudioBuffer>
#include <QAudioDecoder>
#include <QAudioSink>
#include <QBuffer>
#include <QDataStream>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTemporaryFile>
#include <QThread>
#include <QTimer>
#include <QUrl>

namespace {
constexpr int SampleRate = 48000;
constexpr int Channels = 2;
constexpr int Frames = SampleRate / 10;
constexpr int DataBytes = Frames * Channels * 2;

class WarmupThread : public QThread
{
public:
	QAudioDevice device;
	int budgetMs = 2000;
	DecoderWarmup::Result result;

protected:
	void run() override
	{
		QElapsedTimer elapsed;
		elapsed.start();
		result.detail = QStringLiteral("timeout");
		if (isInterruptionRequested())
			return;
		if (device.isNull()) {
			result.detail = QStringLiteral("no audio output device");
			return;
		}

		QAudioFormat format;
		format.setSampleRate(SampleRate);
		format.setChannelCount(Channels);
		format.setSampleFormat(QAudioFormat::Int16);
		if (!device.isFormatSupported(format)) {
			result.detail = QStringLiteral("48 kHz stereo Int16 output not supported");
			return;
		}

		QTemporaryFile file;
		if (!file.open()) {
			result.detail = QStringLiteral("cannot create temporary WAV: %1").arg(file.errorString());
			return;
		}
		QDataStream wav(&file);
		wav.setByteOrder(QDataStream::LittleEndian);
		wav.writeRawData("RIFF", 4);
		wav << quint32(36 + DataBytes);
		wav.writeRawData("WAVEfmt ", 8);
		wav << quint32(16) << quint16(1) << quint16(Channels)
			<< quint32(SampleRate) << quint32(SampleRate * Channels * 2)
			<< quint16(Channels * 2) << quint16(16);
		wav.writeRawData("data", 4);
		wav << quint32(DataBytes);
		const QByteArray silence(DataBytes, '\0');
		wav.writeRawData(silence.constData(), silence.size());
		if (wav.status() != QDataStream::Ok || !file.flush() || file.size() != 44 + DataBytes) {
			result.detail = QStringLiteral("cannot write complete temporary WAV");
			return;
		}
		file.close();

		QEventLoop loop;
		QTimer watchdog;
		watchdog.setInterval(10);
		watchdog.setTimerType(Qt::PreciseTimer);
		QAudioDecoder decoder;
		QByteArray decoded;
		QBuffer pcm(&decoded);
		QAudioSink sink(device, format);
		sink.setVolume(0);
		bool done = false;
		bool playing = false;
		bool wasActive = false;
		auto finish = [&](bool ok, const QString &detail) {
			if (done) return;
			done = true;
			result.ok = ok;
			result.detail = detail;
			loop.quit();
		};
		auto expired = [&]() {
			return isInterruptionRequested() || elapsed.elapsed() >= budgetMs;
		};
		QObject::connect(&watchdog, &QTimer::timeout, &loop, [&]() {
			if (expired())
				finish(false, QStringLiteral("timeout"));
			else if (playing && wasActive && sink.state() == QAudio::IdleState && pcm.atEnd()
					 && sink.processedUSecs() >= 99000)
				finish(true, QStringLiteral("100 ms silence decoded and played muted; format, size and PCM checked"));
		});
		QObject::connect(&decoder, &QAudioDecoder::bufferReady, &loop, [&]() {
			const QAudioBuffer buffer = decoder.read();
			if (done) return;
			if (expired()) {
				finish(false, QStringLiteral("timeout"));
				return;
			}
			if (!buffer.isValid() || buffer.format() != format
					|| decoded.size() + buffer.byteCount() > DataBytes) {
				finish(false, QStringLiteral("unexpected decoded format or size"));
				return;
			}
			decoded.append(buffer.constData<char>(), buffer.byteCount());
		});
		QObject::connect(&decoder, QOverload<QAudioDecoder::Error>::of(&QAudioDecoder::error),
				&loop, [&](QAudioDecoder::Error) {
			finish(false, QStringLiteral("decoder: %1").arg(decoder.errorString()));
		});
		QObject::connect(&sink, &QAudioSink::stateChanged, &loop, [&](QAudio::State state) {
			if (state == QAudio::ActiveState) wasActive = true;
			if (state == QAudio::StoppedState && sink.error() != QAudio::NoError)
				finish(false, QStringLiteral("audio output error %1").arg(int(sink.error())));
		});
		QObject::connect(&decoder, &QAudioDecoder::finished, &loop, [&]() {
			if (done || playing) return;
			if (expired()) {
				finish(false, QStringLiteral("timeout"));
				return;
			}
			if (decoded != silence) {
				finish(false, QStringLiteral("decoded PCM is not exactly 100 ms of silence"));
				return;
			}
			if (!pcm.open(QIODevice::ReadOnly)) {
				finish(false, QStringLiteral("cannot open PCM playback buffer"));
				return;
			}
			playing = true;
			sink.start(&pcm);
		});

		watchdog.start();
		decoder.setAudioFormat(format);
		decoder.setSource(QUrl::fromLocalFile(file.fileName()));
		if (!expired() && !done) decoder.start();
		if (expired()) finish(false, QStringLiteral("timeout"));
		if (!done) loop.exec();
		watchdog.stop();
		sink.stop();
		decoder.stop();
	}
};
}

DecoderWarmup::Result DecoderWarmup::run(const QAudioDevice &device, int timeoutMs)
{
	QElapsedTimer elapsed;
	elapsed.start();
	const int budget = qBound(1, timeoutMs, 2000);
	auto *worker = new WarmupThread;
	worker->device = device;
	worker->budgetMs = budget;
	// The worker owns all multimedia resources. On timeout it may outlive this
	// call, without referencing caller data or playing any audible samples.
	QObject::connect(worker, &QThread::finished, worker, &QObject::deleteLater);
	worker->start();
	const int remaining = qMax(0, budget - int(elapsed.elapsed()));
	if (!worker->wait(static_cast<unsigned long>(remaining))) {
		worker->requestInterruption();
		return {false, QStringLiteral("timeout (limit %1 ms)").arg(budget), elapsed.elapsed()};
	}
	Result result = worker->result;
	result.elapsedMs = elapsed.elapsed();
	QObject::disconnect(worker, nullptr, worker, nullptr);
	delete worker;
	return result;
}
