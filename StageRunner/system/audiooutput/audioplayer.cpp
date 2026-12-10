//=======================================================================
//  StageRunner
//  Multi platform software that controls sound effects, sound recordings
//  and lighting systems on small to medium-sized stages
//
//  Copyright (C) 2013-2026 by Peter Steinmeyer (Pit1966 on github)
//  (C) Copyright 2019 stonechip entertainment
//
//  This program is free software; you can redistribute it and/or
//  modify it under the terms of the GNU General Public License
//  as published by the Free Software Foundation; version 2 of
//  the License, or (at your option) any later version.
//
//  This program is distributed in the hope that it will be useful,
//  but WITHOUT ANY WARRANTY; without even the implied warranty of
//  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//  GNU General Public License for more details.
//
//  You should have received a copy of the GNU General Public License
//  along with this program; if not, write to the Free Software
//  Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
//=======================================================================

#include <QtEndian>
#include <cstring>
#include <limits>
#include "system/audiooutput/audioformat.h"
#include "system/audiooutput/audiobuffersettings.h"
#include "system/audiooutput/audioplayer.h"
#include "system/log.h"
#include "system/audioslot.h"
#include "tool/psmovingaverage.h"

#include <math.h>
#include <QTimerEvent>
#include <QDebug>

using namespace AUDIO;

AudioPlayer::AudioPlayer(AudioSlot &audioChannel)
	: QObject()
	, m_parentAudioSlot(audioChannel)
	, m_leftAvg(new PsMovingAverage<qreal>(4))
	, m_rightAvg(new PsMovingAverage<qreal>(4))
{
}

/**
 * @brief Return slot number (aka channel number) of this audio player instance
 * @return
 */
int AudioPlayer::currentAudioSlotNumber() const
{
	return m_parentAudioSlot.slotNumber;
}

/**
 * @brief Returns runtime of current running audio fx in parent slot
 * @return runtime in milliseconds or -1, if nothing is running
 */
int AudioPlayer::currentRunTimeMs() const
{
	return m_parentAudioSlot.currentRunTime();
}

bool AudioPlayer::setStartDelay(int ms)
{
	if (ms <= 0)
		return true;

	if (m_startDelayedTimerId) {
		qWarning() << Q_FUNC_INFO << "timer for start delay already set";
		return false;
	}

	m_startDelayedTimerId = startTimer(ms, Qt::PreciseTimer);

	return (m_startDelayedTimerId > 0);
}

/**
 * @brief AudioPlayer::setSourceFilename
 * @param path
 * @param fxName
 * @return
 *
 * @note also resets error message flags (m_errorMask = 0)
 */
bool AudioPlayer::setSourceFilename(const QString &path, const QString &fxName)
{
	m_errorMask = 0;

	if (path != m_mediaPath)
		m_mediaPath = path;

	if (m_fxName != fxName)
		m_fxName = fxName;

	return true;
}

void AudioPlayer::calcPanning(char *data, int size, const AudioFormat &audioFormat)
{
	int channels = audioFormat.channelCount();
	if (!data || size <= 0 || channels <= 0)
		return;
	qint64 frames = size / channels;

	switch (audioFormat.sampleFormat()) {
	case AudioFormat::Int32: {
		frames /= sizeof(qint32);
		for (int chan = 0; chan < qMin(channels, 2); ++chan) {
			const double gain = chan == 0 ? m_panVolLeft : m_panVolRight;
			if (gain == 1.0)
				continue;
			for (qint64 frame = 0; frame < frames; ++frame) {
				char *sample = data + (frame * channels + chan) * sizeof(qint32);
#ifdef IS_QT5
				qint32 value = audioFormat.byteOrder() == QAudioFormat::LittleEndian
					? qFromLittleEndian<qint32>(sample) : qFromBigEndian<qint32>(sample);
#else
				qint32 value;
				std::memcpy(&value, sample, sizeof(value));
#endif
				const double scaled = qBound(double(std::numeric_limits<qint32>::min()),
					double(value) * gain, double(std::numeric_limits<qint32>::max()));
				value = qint32(qRound64(scaled));
#ifdef IS_QT5
				if (audioFormat.byteOrder() == QAudioFormat::LittleEndian)
					qToLittleEndian(value, sample);
				else
					qToBigEndian(value, sample);
#else
				std::memcpy(sample, &value, sizeof(value));
#endif
			}
		}
		break;
	}
	case AudioFormat::Float: {
		frames /= sizeof(float);
		for (int chan = 0; chan < qMin(channels, 2); ++chan) {
			const double gain = chan == 0 ? m_panVolLeft : m_panVolRight;
			if (gain == 1.0)
				continue;
			for (qint64 frame = 0; frame < frames; ++frame) {
				char *sample = data + (frame * channels + chan) * sizeof(float);
#ifdef IS_QT5
				quint32 bits = audioFormat.byteOrder() == QAudioFormat::LittleEndian
					? qFromLittleEndian<quint32>(sample) : qFromBigEndian<quint32>(sample);
				float value;
				std::memcpy(&value, &bits, sizeof(value));
#else
				float value;
				std::memcpy(&value, sample, sizeof(value));
#endif
				value = gain == 0.0 ? 0.0f : float(value * gain);
#ifdef IS_QT5
				std::memcpy(&bits, &value, sizeof(bits));
				if (audioFormat.byteOrder() == QAudioFormat::LittleEndian)
					qToLittleEndian(bits, sample);
				else
					qToBigEndian(bits, sample);
#else
				std::memcpy(sample, &value, sizeof(value));
#endif
			}
		}
		break;
	}
	case AudioFormat::Int16:
		{
			qint16 *dat = reinterpret_cast<qint16*>(data);
			frames /= 2;

			for (int chan = 0; chan < channels; chan++) {
				for (int frame = 0; frame<frames; frame++) {
					const qint16 val = dat[frame*channels+chan];
					const qreal valF = AudioFormat::pcm16ToReal(val);
					switch (chan) {
					case 0:
						dat[frame*channels+chan] = AudioFormat::realToPcm16(valF * m_panVolLeft);
						break;
					case 1:
						dat[frame*channels+chan] = AudioFormat::realToPcm16(valF * m_panVolRight);
						break;
					}
				}
			}

		}
		break;
	default:
		if (!(m_errorMask & 1)) {
			m_errorMask |= 1;
			LOGERROR(QString("Could not apply panning for audio sample format %1").arg(audioFormat.sampleFormat()));
		}

	}
}

void AudioPlayer::calcVuLevel(const char *data, int size, const AudioFormat &audioFormat)
{
	//	static QTime checktime;
	//	qDebug("calcLast %dms",checktime.elapsed());
	//	checktime.start();

	qreal left = 0;
	qreal right = 0;
	qreal energy[4] = {0,0,0,0};
	qreal peak[4] = {0,0,0,0};

	int channels = audioFormat.channelCount();
	qint64 frames = size / channels;

	if (frames == 0) return;
	// qDebug() << "calcVuLevel" << size << QThread::currentThread()->objectName() << "sampleformat" << audioFormat.sampleFormat();
	switch (audioFormat.sampleFormat()) {
	case AudioFormat::Int16:
		{
			const qint16 *dat = reinterpret_cast<const qint16*>(data);
			frames /= 2;

			for (int chan = 0; chan < channels; chan++) {
				for (int frame = 0; frame<frames; frame++) {
					const qint16 val = dat[frame*channels+chan];
					const qreal valF = AudioFormat::pcm16ToReal(val);
					if (valF > sample_peak)
						sample_peak = valF;
					if (valF > peak[chan])
						peak[chan] = valF;

					energy[chan] += valF * valF;
					if (m_fftEnabled) {
						switch (chan) {
						case 0:
							m_leftFFT.appendToBuffer(valF);
							break;
						case 1:
							m_rightFFT.appendToBuffer(valF);
							break;
						}
					}
				}
			}
		}
		break;
	case AudioFormat::Int32:
		{
			const qint32 *dat = reinterpret_cast<const qint32*>(data);
			frames /= 4;

			for (int chan = 0; chan < channels; chan++) {
				for (int frame = 0; frame<frames; frame++) {
					const qint32 val = dat[frame*channels+chan];
					const qreal valF = AudioFormat::pcm32ToReal(val);
					if (valF > sample_peak)
						sample_peak = valF;
					if (valF > peak[chan])
						peak[chan] = valF;

					energy[chan] += valF * valF;
					if (m_fftEnabled) {
						switch (chan) {
						case 0:
							m_leftFFT.appendToBuffer(valF);
							break;
						case 1:
							m_rightFFT.appendToBuffer(valF);
							break;
						}
					}
				}
			}
		}
		break;

	case AudioFormat::Float:
		{
			const float *dat = reinterpret_cast<const float*>(data);
			frames /= 4;

			for (int chan = 0; chan < channels; chan++) {
				for (int frame = 0; frame<frames; frame++) {
					const float val = dat[frame*channels+chan];
					// const qreal valF = AudioIODevice::realToRealNorm(val,audioFormat);
					const float valF = val;

					if (valF > sample_peak)
						sample_peak = valF;
					if (valF > peak[chan])
						peak[chan] = valF;

					energy[chan] += valF * valF;
					if (m_fftEnabled) {
						switch (chan) {
						case 0:
							m_leftFFT.appendToBuffer(valF);
							break;
						case 1:
							m_rightFFT.appendToBuffer(valF);
							break;
						}
					}
				}
			}
		}
		break;
	case AudioFormat::Uint8:
	case AudioFormat::Unknown:
		DEBUGERROR("Sampletype in audiostream unknown or unsupported");
		return;
	}

	left = sqrt(energy[0] / frames);
	right = sqrt(energy[1] / frames);

	// qDebug("left:%f right:%f",left,right);
	if (left/frames > frame_energy_peak)
		frame_energy_peak = left/frames;

	m_leftAvg->append(left);
	m_rightAvg->append(right);

	// double vl = m_leftAvg->currentAvg();
	// double vr = m_rightAvg->currentAvg();

	emit vuLevelChanged(left * 1.8,right * 1.8);

	if (m_fftEnabled) {
		while (m_leftFFT.bufferFilled()) {
			m_leftFFT.calculateFFT();

			m_leftSpectrum.fillSpectrumFFTQVectorArray(m_leftFFT.fftComplexArray());
			if (audioFormat.sampleRate() > m_currentPlaybackSamplerate) {
				m_currentPlaybackSamplerate = audioFormat.sampleRate();
				m_leftSpectrum.setMaxFrequency(double(m_currentPlaybackSamplerate) / 2);
			}
			emit frqSpectrumChanged(&m_leftSpectrum);
		}
	} else {
		m_leftFFT.clearBuffer();
	}
	if (m_fftEnabled) {
		while (m_rightFFT.bufferFilled()) {
			m_rightFFT.calculateFFT();

			m_rightSpectrum.fillSpectrumFFTQVectorArray(m_rightFFT.fftComplexArray());
			if (audioFormat.sampleRate() > m_currentPlaybackSamplerate) {
				m_currentPlaybackSamplerate = audioFormat.sampleRate();
				m_leftSpectrum.setMaxFrequency(double(m_currentPlaybackSamplerate) / 2);
			}
			emit frqSpectrumChanged(&m_rightSpectrum);
		}
	} else {
		m_rightFFT.clearBuffer();
	}
}

void AudioPlayer::timerEvent(QTimerEvent *event)
{
	int id = event->timerId();
	if (id == m_startDelayedTimerId) {
		m_startDelayedTimerId = 0;
		killTimer(id);
		qDebug() << "Start Delay Timer killed";
		delayedStartEvent();
	}
}

/**
 * @brief Apply an output buffer duration using the fixed stereo IO-Device format.
 * @param milliseconds Requested buffer duration in milliseconds.
 * @note Variable-format backends override this method; unsupported backends retain
 * their existing no-op setAudioBufferSize() behavior.
 */
void AudioPlayer::setAudioBufferDurationMs(int milliseconds)
{
    setAudioBufferSize(AudioBufferSettings::bytesForDuration(milliseconds, AudioFormat::defaultFormat()));
}
