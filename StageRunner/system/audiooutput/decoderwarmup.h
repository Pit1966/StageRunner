#ifndef DECODERWARMUP_H
#define DECODERWARMUP_H

#include <QAudioDevice>
#include <QString>

// Standalone Qt6 decoder/output probe. Never occupies a show audio slot.
class DecoderWarmup
{
public:
	struct Result {
		bool ok = false;
		QString detail;
		qint64 elapsedMs = 0;
	};

	// Waits at most 2000 ms. A blocked backend is cleaned up in its own thread
	// when it returns; it is never forcibly terminated.
	static Result run(const QAudioDevice &device, int timeoutMs = 2000);
};

#endif
