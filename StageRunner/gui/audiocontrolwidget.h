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

#ifndef AUDIOCONTROLWIDGET_H
#define AUDIOCONTROLWIDGET_H

#include "../system/commandsystem.h"

#include "ui_audiocontrolwidget.h"

#include <QList>

//using namespace AUDIO;

class AudioSlot;
class AppCentral;
class AudioSlotWidget;
class FrqSpectrum;

class AudioControlWidget : public QGroupBox, private Ui::AudioControlWidget
{
	Q_OBJECT
private:
	AppCentral *appcentral;

public:
	QList<AudioSlotWidget*> audioSlotWidgets;

public:
	AudioControlWidget(QWidget *parent = 0);
	void setFFTGraphVisibleFromMask(qint32 mask);
	void setVolumeDialVisibleFromMask(qint32 mask);
	void setGuiSettingForSlot(int slotNum, const QString &key, const QString &val);
	QString guiSettingForSlot(int slotNum, const QString &key);
	QString completeGuiSettings();
	bool setCompleteGuiSettings(const QString &settings);

protected:
	void resizeEvent(QResizeEvent *event);

private:
	void init();
	void init_gui();

public slots:
	void audioCtrlReceiver(AUDIO::AudioCtrlMsg msg);
	void audioCtrlRepeater(AUDIO::AudioCtrlMsg msg);
	void setVuMeterLevels(int slot, qreal fl, qreal fr, qreal sl, qreal sr);
	void setMultiChannelMeters(bool enabled);
	void setMeterChannelCount(int slot, int channels);
	void setVuMeterLevel(int channel, qreal left, qreal right);
	void setFFTSpectrum(int channel, FrqSpectrum *spectrum);
	void setStatus(const QString &statMsg);
	void setStatusExt(const QString &statMsgExt);


signals:
	void playClicked(int slotNum);
	void stopClicked(int slotNum);
	void volumeChanged(int slotNum, int volume);
	void audioCtrlCmdEmitted(AUDIO::AudioCtrlMsg msg);

};

#endif // AUDIOCONTROLWIDGET_H
