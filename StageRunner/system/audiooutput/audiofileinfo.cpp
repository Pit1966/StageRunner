#include "audiofileinfo.h"

#include <QProcess>
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonArray>
#include <QDebug>

AudioFileInfo::AudioFileInfo()
	: QObject()
{
}

AudioFileInfo::AudioFileInfo(const QString &filePath)
	: QObject()
	, m_file(filePath)
{
}

AudioFileInfo::~AudioFileInfo()
{
	delete m_proc;
}

bool AudioFileInfo::inspectFile()
{
	m_audioTrackStatus = UnknownAudioTracks;
	m_durationMs = 0;
	m_channels = 0;
	m_sampleRate = 0;
	if (!m_proc)
		m_proc = new QProcess(this);

	QString prog = "mediainfo";

	QStringList paras;
	paras << "--output=JSON" << m_file;

	m_proc->start(prog, paras);
	if (!m_proc->waitForFinished(2000)) {
		m_proc->kill();
		m_proc->waitForFinished();
		return false;
	}

	if (m_proc->exitCode() != 0) {
		qDebug() << "mediainfo fail exit" << m_proc->readAllStandardError();
		return false;
	}

	QByteArray result = m_proc->readAllStandardOutput();

	QJsonObject json = QJsonDocument::fromJson(result).object();
	QJsonValue media = json.value("media");
	if (media.isUndefined())
		return false;
	QJsonValue tracks = media.toObject().value("track");
	if (!tracks.isArray())
		return false;
	const QJsonArray trackList = tracks.toArray();
	for (const auto &entry : trackList) {
		// A recognized video track establishes that this is a media file;
		// absent/unreadable metadata must not be mistaken for silent video.
		if (entry.toObject().value("@type").toString() == "Video")
			m_audioTrackStatus = NoAudioTrack;
	}
	for (const auto &entry : trackList) {
		const auto audio = entry.toObject();
		if (audio.value("@type").toString() == "Audio") {
			m_audioTrackStatus = HasAudioTrack;
			m_channels = audio.value("Channels").toString().toInt();
			m_sampleRate = audio.value("SamplingRate").toString().toInt();
			break;
		}
	}
	if (trackList.size() < 2)
		return false;
	QJsonValue track = trackList.at(1);
	if (track.isUndefined())
		return false;

	QJsonValue duration = track.toObject().value("Duration");
	if (duration.isUndefined())
		return false;

	m_durationMs = duration.toString().toDouble() * 1000;

	return true;
}

int AudioFileInfo::getDurationMs()
{
	return m_durationMs;
}

#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
QAudioFormat AudioFileInfo::pcmDecodeFormat() const
{
    QAudioFormat format;
    if (m_channels <= 0 || m_sampleRate <= 0)
        return format;
    format.setCodec("audio/pcm");
    format.setChannelCount(m_channels);
    format.setSampleRate(m_sampleRate);
    format.setSampleSize(16);
    format.setSampleType(QAudioFormat::SignedInt);
    format.setByteOrder(QAudioFormat::LittleEndian);
    return format;
}
#endif
