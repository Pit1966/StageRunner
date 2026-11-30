#ifndef AUDIOFILEINFO_H
#define AUDIOFILEINFO_H

#include <QObject>
#include <QAudioFormat>

class QProcess;

class AudioFileInfo : public QObject
{
	Q_OBJECT
public:
	enum AudioTrackStatus { UnknownAudioTracks, NoAudioTrack, HasAudioTrack };
	AudioTrackStatus audioTrackStatus() const { return m_audioTrackStatus; }

private:
	QString m_file;
	QProcess * m_proc	= nullptr;

	int m_durationMs	= 0;
	AudioTrackStatus m_audioTrackStatus = UnknownAudioTracks;
	int m_channels = 0;
	int m_sampleRate = 0;

public:
	explicit AudioFileInfo();
	explicit AudioFileInfo(const QString &filePath);
	~AudioFileInfo();

	bool inspectFile();
	int getDurationMs();
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
	/** Interleaved PCM with the source channel count and sample rate, or invalid if unknown. */
	QAudioFormat pcmDecodeFormat() const;
#endif

signals:

};

#endif // AUDIOFILEINFO_H
