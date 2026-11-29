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

#ifndef STAGERUNNERMAINWIN_H
#define STAGERUNNERMAINWIN_H

#include "ui_stagerunnermainwin.h"

#include <QString>
#include <QStyle>
#include <QTextEdit>
#include <QTimer>


class AppCentral;
class QErrorMessage;
class FxItemPropertyWidget;
class QDockWidget;
class SceneStatusWidget;
class FxSceneItem;
class SequenceStatusWidget;
class FxListWidget;
class UserSettings;
class FxScriptItem;
class PsDockWidget;
class UniverseEditorWidget;
class FxPlayListItem;
class FxTimeLineItem;
class FxSeqItem;
class MDViewWidget;

class StageRunnerMainWin : public QMainWindow, private Ui::StageRunnerMainWin
{
	Q_OBJECT
private:
	AppCentral *appCentral;
	QErrorMessage *msg_dialog			= nullptr;
	PsDockWidget *fxitem_editor_dock	= nullptr;
	PsDockWidget *scene_status_dock		= nullptr;
	PsDockWidget *sequence_status_dock	= nullptr;
	PsDockWidget *template_dock			= nullptr;
	UniverseEditorWidget *m_universeEditor = nullptr;
	MDViewWidget *m_mdView				= nullptr;

	QLabel *m_timeLabel		= nullptr;
	QTimer m_statusTimer;							///< feeds time label

	QStringList m_recentProjectPaths;				///< This list holds the pathnames of last used projects (max. 10)

public:
	QStyle *dialWidgetStyle					= nullptr;
	QTextEdit *logWidget					= nullptr;
	FxItemPropertyWidget *fxItemEditor		= nullptr;
	SceneStatusWidget *sceneStatusDisplay	= nullptr;
	SequenceStatusWidget *seqStatusDisplay	= nullptr;
	FxListWidget *templateWidget			= nullptr;

	int activeKeyModifiers			= 0;

public:
	StageRunnerMainWin(AppCentral * myapp);
	~StageRunnerMainWin();

	void initModules();
	void initConnects();

	void clearProject();
	void initAppDefaults();
	void showShadowLog();
	void showModuleError();
	void copyGuiSettingsToProject();
	void copyProjectSettingsToGui();

	void openFxSceneItemPanel(FxSceneItem *fx);
	void openFxPlayListItemPanel(FxPlayListItem *fx);
	void openFxSeqItemPanel(FxSeqItem *fx);
	void openFxScriptPanel(FxScriptItem *fx);
	void openFxTimeLinePanel(FxTimeLineItem *fx);
	void setProjectName(const QString &path);
	void loadProject(const QString &path);

private:
	bool eventFilter(QObject *obj, QEvent *event);
	void closeEvent(QCloseEvent *event);
	void resizeEvent(QResizeEvent *event);

public slots:
	void showInfoMsg(const QString &where, const QString &text);
	void showErrorMsg(const QString &where, const QString &text);
	void setApplicationGuiStyle(const QString &style);
	void updateDialWidgetStyle(const QString &style = "");
	void openFxPropertyEditor(FxItem *item);
	void openFxItemPanel(FxItem *fx);
	void applyUserSettingsToGui(UserSettings *set);
	AUDIO::AudioOutputType guiSetAudioOutput(AUDIO::AudioOutputType type);
	void addRecentProject(const QString &pathname);

private slots:
	void setStatusMessage(const QString &msg, int displayTimeMs);
	void onStatusTimer();
	void onAudioIdleEventsChanged(int count);
	void onMediaPlayerInstancesCreated(const QString &msg);

	void on_addAudioFxButton_clicked();
	void on_actionLoad_Project_triggered();
	void on_actionNew_Project_triggered();
	void on_actionEdit_Mode_toggled(bool arg1);
	void on_actionSetup_triggered();
	void on_actionSave_Project_triggered();
	void on_actionSave_Project_as_triggered();
	void on_actionConsolidate_Project_triggered();
	void on_actionExit_StageRunner_triggered();
	void on_actionLight_InitDefaultUniverses_triggered();

	void on_addFxSceneButton_clicked();
	void on_debugLevelSpin_valueChanged(int arg1);
	void on_stopMainLoopButton_clicked();
	void on_actionDMX_Input_triggered();
	void on_actionDMX_Output_triggered();
	void on_actionInput_Assign_Mode_triggered(bool checked);
	void on_addAudioPlayListButton_clicked();
	void on_addAudioTrackButton_clicked();
	void on_actionInitialize_plugins_DMX_triggered();
	void on_actionInfo_triggered();
	void on_addFxSeqButton_clicked();
	void on_actionConfigDefaultAudio_triggered(bool checked);
	void on_actionMultichannel_audio_mode_triggered(bool checked);
	void on_actionClassic_audio_mode_triggered(bool checked);
	void on_actionExperimental_audio_mode_triggered(bool checked);
	void on_actionUse_SDL_audio_triggered(bool arg1);
	void on_actionOpen_FxItem_triggered();
	void on_saveTemplatesButton_clicked();
	void on_loadTemplatesButton_clicked();
	void on_actionShow_Templates_triggered();
	void on_actionShow_Fx_Properties_Editor_triggered();
	void on_actionShow_Scene_Status_triggered();
	void on_actionShow_Sequence_Status_triggered();
	void on_saveUniverseButton_clicked();
	void on_loadUniverseButton_clicked();
	void on_actionVirtualDmxOutput_triggered(bool checked);
	void onRecentProjectActionSelected();
	void on_actionOpen_universe_layout_editor_triggered();
	void on_actionNotes_triggered();
	void on_actionFullscreen_triggered(bool checked);
	void on_actionDelete_FX_Item_triggered();
	void on_actionClose_video_window_triggered();
	void on_showFontsButton_clicked();
	void on_actionAboutOpenHelpText_triggered();

private:
	void init();
	void setup_gui_docks();
	void restore_window();
};

#endif // STAGERUNNERMAINWIN_H
