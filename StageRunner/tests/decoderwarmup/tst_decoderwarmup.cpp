#include "../../system/audiooutput/decoderwarmup.h"

#include <QElapsedTimer>
#include <QMediaDevices>
#include <QtTest>

class DecoderWarmupTest : public QObject
{
	Q_OBJECT
private slots:
	void missingDevice()
	{
		const auto result = DecoderWarmup::run(QAudioDevice());
		QVERIFY(!result.ok);
		QCOMPARE(result.detail, QStringLiteral("no audio output device"));
		QVERIFY(result.elapsedMs < 2000);
	}

	void mutedPlayback()
	{
		const auto device = QMediaDevices::defaultAudioOutput();
		if (device.isNull()) QSKIP("No audio output available");
		const auto result = DecoderWarmup::run(device);
		qInfo() << result.detail << result.elapsedMs << "ms";
		QVERIFY2(result.ok, qPrintable(result.detail));
		QVERIFY(result.elapsedMs <= 2000);
	}

	void shortDeadlineAndRecovery()
	{
		const auto device = QMediaDevices::defaultAudioOutput();
		if (device.isNull()) QSKIP("No audio output available");
		QElapsedTimer elapsed;
		elapsed.start();
		const auto result = DecoderWarmup::run(device, 1);
		QVERIFY(!result.ok);
		QVERIFY(result.detail.contains(QStringLiteral("timeout")));
		QVERIFY(elapsed.elapsed() < 250); // scheduling tolerance, not a 2 s backend wait
		QTest::qWait(250); // let the interrupted worker clean up
		const auto retry = DecoderWarmup::run(device);
		QVERIFY2(retry.ok, qPrintable(retry.detail));
	}
};

QTEST_GUILESS_MAIN(DecoderWarmupTest)
#include "tst_decoderwarmup.moc"
