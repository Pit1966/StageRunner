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

#include <QDebug>
#include <QLineEdit>
#include <QDrag>
#include <QPainter>
#include <QKeyEvent>

#include "fxlistwidget.h"
#include "system/log.h"
#include "system/fxcontrol.h"
#include "system/messagedialog.h"
#include "system/lightcontrol.h"
#include "system/videocontrol.h"
#include "fx/fxlist.h"
#include "fx/fxitem_includes.h"
#include "fx/fxitemobj.h"
#include "appcontrol/appcentral.h"
#include "appcontrol/usersettings.h"
#include "appcontrol/audiocontrol.h"
#include "appcontrol/colorsettings.h"
#include "customwidget/pslineedit.h"
#include "gui/fxlistwidgetitem.h"
#include "gui/customwidget/extmimedata.h"
#include "gui/fxitempropertywidget.h"
#include "fx/fxplaylistitem.h"
#include "fx/fxitemtool.h"
#include "fx/execcenter.h"
#include "fx/executer.h"
#include "tool/qtstatictools.h"


MutexQList<FxListWidget*>FxListWidget::globalFxListWidgetList;

FxListWidget::FxListWidget(QWidget *parent) :
	QWidget(parent)
{
	setupUi(this);
	setStandAlone(false);
	fadeToButton->setVisible(false);

	fxTable->setDragEnabled(true);
	fxTable->setSelectionMode(QAbstractItemView::SingleSelection);
	fxTable->setDragDropMode(QAbstractItemView::DragDrop);
	// fxTable->setDropIndicatorShown(true);
	fxTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
	fxTable->setSelectionMode(QAbstractItemView::NoSelection);


	fxTable->verticalHeader()->setVisible(false);
	// fxTable->setContextMenuPolicy(Qt::NoContextMenu);

	QPalette pal = fxTable->palette();
	pal.setBrush(QPalette::Highlight,Qt::darkGreen);
	fxTable->setPalette(pal);

	// Push a pointer to this widget to the global Pointer list to keep track of all FxListWidgets
	globalFxListWidgetList.lockAppend(this);

	// fxTable->viewport()->acceptDrops();
	connect(fxTable,SIGNAL(dropEventReceived(QString,int)),this,SIGNAL(dropEventReceived(QString,int)),Qt::QueuedConnection);
	connect(fxTable,SIGNAL(dropEventReceived(QString,int)),this,SLOT(drop_event_receiver(QString,int)),Qt::QueuedConnection);
	connect(fxTable,SIGNAL(rowMovedFromTo(int,int)),this,SLOT(moveRowFromTo(int,int)),Qt::QueuedConnection);
	connect(fxTable,SIGNAL(rowClonedFrom(PTableWidget*,int,int,bool)),this,SLOT(cloneRowFromPTable(PTableWidget*,int,int,bool)),Qt::QueuedConnection);

	connect (AppCentral::instance(), SIGNAL(keyPressModifiersChanged(uint)), this, SLOT(setActiveKeyModifiers(uint)));
}

FxListWidget::~FxListWidget()
{
	// Remove tracking information in global FxListWidget list
	globalFxListWidgetList.removeOne(this);

	// qDebug("FxListWidget destroyed");
}

void FxListWidget::setFxList(FxList *fxlist)
{
	m_curSelectedFxItem = 0;
	m_selectedRows.clear();
	fxTable->clear();

	m_isModified = true;
	if (!fxlist) {
		m_fxList = 0;
		return;
	}
	if (m_fxList != fxlist) {
		m_fxList = fxlist;
		disconnect(this,SLOT(refreshList()));
		connect(fxlist,SIGNAL(fxListChanged()),this,SLOT(refreshList()));
	}

	int rows = fxlist->size();

	int col_name = -1;
	int col_id = -1;
	int col_hold = -1;

	QStringList header;
	if (fxlist->showColumnKeyFlag) {
		header << tr("Key");
	}

	col_name = header.size();
	header << tr("Name");
	header << tr("Function");

	if (fxlist->showColumnIdFlag) {
		col_id = header.size();
		header << tr("Id");
	}
	if (fxlist->showColumnPredelayFlag) {
		header << tr("PreDelay");
	}
	if (fxlist->showColumnFadeinFlag) {
		header << tr("FadeIN");
	}
	if (fxlist->showColumnMoveFlag) {
		header << tr("Move");
	}
	if (fxlist->showColumnHoldFlag) {
		col_hold = header.size();
		header << tr(" Hold ");
	}
	if (fxlist->showColumnFadeoutFlag) {
		header << tr("FadeOUT");
	}
	if (fxlist->showColumnPostdelayFlag) {
		header << tr("PostDelay");
	}


	fxTable->setRowCount(rows);
	fxTable->setColumnCount(header.size());

	fxTable->setHorizontalHeaderLabels(header);

	QFont key_font;
	key_font.setPointSize(14);
	key_font.setBold(true);


	for (int t=0; t<rows; t++) {
		FxItem *fx = fxlist->at(t);
		create_fxlist_row(fx, fxlist, t);
		updateFxListRow(fx, fxlist, t);
	}

	// fxTable->resizeColumnsToContents();
	resizeTableElements();

	QHeaderView *hview = fxTable->horizontalHeader();
	if (col_name >= 0)
		hview->setSectionResizeMode(col_name,QHeaderView::Stretch);
	if (col_id >= 0)
		hview->setSectionResizeMode(col_id,QHeaderView::ResizeToContents);
	if (col_hold >= 0)
		hview->setSectionResizeMode(col_hold,QHeaderView::ResizeToContents);

	autoProceedCheck->setChecked(fxlist->autoProceedSequence());
	loopCheck->setChecked(fxlist->isLooped());
	randomCheckBox->setChecked(fxlist->isRandomized());

	// resizeTableElements();
}

void FxListWidget::resizeTableElements()
{
	QHeaderView *hview = fxTable->horizontalHeader();
	for (int t=0; t<hview->count(); t++) {
		hview->setSectionResizeMode(t,QHeaderView::ResizeToContents);
	}
}



void FxListWidget::setAutoProceedSequence(bool state)
{
	if (m_fxList) {
		autoProceedCheck->setChecked(state);
		m_fxList->setAutoProceedSequence(state);
	}
}

void FxListWidget::setFadeToButtonVisible(bool state)
{
	fadeToButton->setVisible(state);
}

void FxListWidget::setLoop(int loops)
{
	if (m_fxList) {
		if (loops > 0) {
			loopCheck->setChecked(true);
		} else {
			loopCheck->setChecked(false);
		}
	}
	if (m_originFxItem) {
		m_originFxItem->setLoopValue(loops);
	}
}

QList<FxListWidgetItem *> FxListWidget::getItemListForRow(int row)
{
	WidItemList list;
	if (row >=0 && row < fxTable->rowCount()) {
		for (int col=0; col<fxTable->columnCount(); col++) {
			FxListWidgetItem *item = qobject_cast<FxListWidgetItem*>(fxTable->cellWidget(row,col));
			if (item) {
				list.append(item);
			}
		}
	}
	return list;
}

int FxListWidget::getRowThatContainsFxItem(FxItem *fx)
{
	for (int row=0; row < fxTable->rowCount(); row++) {
		FxListWidgetItem *item = qobject_cast<FxListWidgetItem*>(fxTable->cellWidget(row,0));
		if (item && item->linkedFxItem == fx) {
			return row;
		}
	}
	return -1;
}

FxItem *FxListWidget::getFxItemAtRow(int row) const
{
	if (row < 0 || row >= fxTable->rowCount()) return 0;
	FxListWidgetItem *item = qobject_cast<FxListWidgetItem*>(fxTable->cellWidget(row,0));
	if (!item)
		return nullptr;

	return item->linkedFxItem;
}

void FxListWidget::setOriginFx(FxItem *fx)
{
	m_originFxItem = fx;

	QRect rect = QtStaticTools::stringToQRect(fx->widgetPosition());
	if (!rect.isNull()) {
		setGeometry(rect);
	}
}

FxListWidgetItem *FxListWidget::getFxListItemAtPos(QPoint pos)
{
	pos = fxTable->mapFromParent(pos);
	if (fxTable->horizontalHeader()) {
		pos.setY(pos.y()-fxTable->horizontalHeader()->height());
	}

	if (pos.y() < 0)	// out of visible scope. Is above
		return nullptr;

	if (fxTable->verticalHeader()) {
		pos.setX(pos.x()-fxTable->verticalHeader()->width());
	}
	for (int col=0; col<fxTable->columnCount(); col++) {
		for (int row=0; row<fxTable->rowCount(); row++) {
			FxListWidgetItem *item = reinterpret_cast<FxListWidgetItem*>(fxTable->cellWidget(row,col));
			if (!item)
				continue;

			if (item->geometry().contains(pos))
				return item;
		}
	}

	return 0;
}

FxListWidgetItem *FxListWidget::getFxListWidgetItemFor(FxItem *fx)
{
	for (int row=0; row < fxTable->rowCount(); row++) {
		FxListWidgetItem *item = qobject_cast<FxListWidgetItem*>(fxTable->cellWidget(row,1));
		if (item && item->linkedFxItem == fx) {
			return item;
		}
	}
	return nullptr;
}


/**
 * @brief Get row number for FxItem
 * @param fx FxItem address to search for
 * @return number of row in table; if given FxItem does not exist: -2
 */
int FxListWidget::getFxListRowFor(FxItem *fx)
{
	if (!fx)
		return -2;

	FxListWidgetItem *item = getFxListWidgetItemFor(fx);
	if (item) {
		return item->myRow;
	} else {
		return -2;
	}
}

void FxListWidget::setStandAlone(bool state)
{
	closeButton->setHidden(!state);
	titleLabel->setHidden(!state);
	loopCheck->setHidden(!state);
	autoProceedCheck->setHidden(state);
	randomCheckBox->setHidden(!state);
	m_isStandAlone = state;
}

/**
 * @brief Check if FxItem can be inserted in this FxList instance
 * @param fx
 * @return true, if fx can fit into FxList parent Fx Type
 */
bool FxListWidget::isFxItemPossibleHere(FxItem *fx)
{
	if (!FxItem::exists(fx))
		return false;

	if (!m_originFxItem)
		return true;

	int fxtype = fx->fxType();

	switch (m_originFxItem->fxType()) {
	case FX_SEQUENCE:
		if (fxtype == FX_AUDIO || fxtype == FX_SCENE || fxtype == FX_SCRIPT || fxtype == FX_TIMELINE)
			return true;
		break;
	case FX_AUDIO_PLAYLIST:
		if (fxtype == FX_AUDIO)
			return true;
		break;
	default:
		return false;
	}

	return false;
}


void FxListWidget::generateDropAllowedFxTypeList(FxItem *fx)
{
	QList<int>list;

	if (FxItem::exists(fx)) {
		switch (fx->fxType()) {
		case FX_SEQUENCE:
			list.append(FX_SCENE);
			break;
		case FX_AUDIO_PLAYLIST:
			list.append(FX_AUDIO);
			break;
		default:
			break;
		}
	}

	fxTable->setDropAllowedIndices(list);
}

FxListWidgetItem *FxListWidget::findFxListWidgetItem(int row, int columnType)
{
	FxListWidgetItem *ret_item = 0;
	FxListWidgetItem *cur_item = 0;

	int col = 0;
	do {
		cur_item = qobject_cast<FxListWidgetItem *>(fxTable->cellWidget(row,col++));
		if (cur_item && cur_item->columnType == columnType)
			ret_item = cur_item;
	} while (ret_item == 0 && cur_item != 0);

	return ret_item;
}



FxListWidget *FxListWidget::findFxListWidget(PTableWidget *tableWidget)
{
	FxListWidget *wid = 0;
	globalFxListWidgetList.lock();
	QListIterator<FxListWidget*>it(globalFxListWidgetList);
	while (it.hasNext() && !wid) {
		FxListWidget *cur = it.next();
		if (cur->fxTable == tableWidget)
			wid = cur;
	}

	globalFxListWidgetList.unlock();
	return wid;
}

FxListWidget *FxListWidget::findFxListWidget(FxList *fxList)
{
	FxListWidget *wid = 0;
	globalFxListWidgetList.lock();
	QListIterator<FxListWidget*>it(globalFxListWidgetList);
	while (it.hasNext() && !wid) {
		FxListWidget *cur = it.next();
		if (cur->m_fxList == fxList)
			wid = cur;
	}

	globalFxListWidgetList.unlock();
	return wid;

}

/**
 * @brief Find a FxList instance in all FxListWidgets or create a new on
 * @param fxList Pointer to searched FxList instance
 * @param fxItem Pointer to fxItem that contains the list
 * @param created Maybe a Pointer to bool that indicates if the widget was found or new created
 * @return Pointer to FxListWidget containing the fxList
 */
FxListWidget *FxListWidget::getCreateFxListWidget(FxList *fxList, FxItem *fxItem, bool *created)
{
	// First Search for FxListWidget for a widget containing fxList
	FxListWidget *wid = 0;
	globalFxListWidgetList.lock();
	QListIterator<FxListWidget*>it(globalFxListWidgetList);
	while (it.hasNext() && !wid) {
		FxListWidget *cur = it.next();
		if (cur->m_fxList == fxList)
			wid = cur;
	}
	globalFxListWidgetList.unlock();

	// 2nd if we did not found the fxList we create a a new FxListWidget and assign the list to it
	if (!wid) {
		wid = new FxListWidget();
		wid->setOriginFx(fxItem);
		wid->setFxList(fxList);
		wid->setStandAlone(true);
		wid->setWindowTitle(fxItem->name());
		if (fxItem->fxType() == FX_AUDIO_PLAYLIST) {
			wid->setWindowIcon(QPixmap(":/gfx/icons/playlist.png"));
		}
		else if (fxItem->fxType() == FX_SEQUENCE) {
			wid->setWindowIcon(QPixmap(":/gfx/icons/sequence.png"));
		}

		if (created)
			*created = true;
	} else {
		if (created)
			*created = false;
	}

	// Now return the widget pointer
	return wid;
}

FxListWidget *FxListWidget::findParentFxListWidget(FxItem *fx)
{
	FxListWidget *wid = 0;
	if (fx->parentFxList()) {
		wid = findFxListWidget(fx->parentFxList());
	}
	return wid;
}

bool FxListWidget::destroyFxListWidget(FxListWidget *wid)
{
	for (int t=globalFxListWidgetList.size()-1; t>=0; t--) {
		if (wid == globalFxListWidgetList.at(t)) {
			if (wid->isStandAlone()) {
				wid->setAttribute(Qt::WA_DeleteOnClose);
				wid->close();
				globalFxListWidgetList.removeAt(t);
				return true;
			}
		}
	}
	return false;
}

void FxListWidget::destroyAllFxListWidgets()
{
	for (int t=globalFxListWidgetList.size()-1; t>=0; t--) {
		FxListWidget *wid = globalFxListWidgetList.at(t);
		if (wid->isStandAlone()) {
			wid->close();
			delete globalFxListWidgetList.takeAt(t);
		}
	}
}

void FxListWidget::selectFx(FxItem *fx)
{
	if (!fx) {
		unselectRows();
	}

	bool found = false;
	int row=0;
	while (fx && row < fxTable->rowCount() && !found) {
		FxListWidgetItem * item = (FxListWidgetItem*)fxTable->cellWidget(row,0);
		if (item->linkedFxItem == fx) {
			found = true;
			if (m_curSelectedFxItem != fx) {
				m_curSelectedFxItem = fx;
				setSingleRowSelected(item->myRow);
				emit fxItemSelected(fx);
			}
		}
		row++;
	}
	if (!found) {
		emit fxItemSelected(0);
	}
}

void FxListWidget::markFx(FxItem *fx)
{
	// qDebug("mark fx %s",fx?fx->name().toLocal8Bit().data():"empty");
	int row=0;
	while (row < fxTable->rowCount()) {
		FxListWidgetItem * item = (FxListWidgetItem*)fxTable->cellWidget(row,0);
		WidItemList items = getItemListForRow(row);
		bool mark = false;
		if (item->linkedFxItem == fx) {
			mark = true;
		}

		for (int i=0; i<items.size(); i++) {
			items.at(i)->setMarked(mark);
		}

		row++;
	}
}

void FxListWidget::setCurrentFx(FxItem *newfx, FxItem *oldfx)
{
	Q_UNUSED(oldfx);
	markFx(newfx);
}

void FxListWidget::initRowDrag(FxListWidgetItem *item)
{
	QDrag *drag = new QDrag(this);
	// Now we create a special MimeData Object with Information for the origin of the fxListWidgetItem
	ExtMimeData *mdata = new ExtMimeData();
	mdata->fxListWidgetItem = item;
	mdata->originFxListWidget = this;
	mdata->originFxList = fxList();
	mdata->originPTableWidget = fxTable;
	mdata->setText(item->linkedFxItem->name());
	mdata->tableRow = item->myRow;
	mdata->tableCol = item->myColumn;
	mdata->dragObject = drag;
	if (fxList()->isProtected())
		mdata->moveDisabled = true;

	QPixmap pixmap(size().width(), item->height());

	QList<FxListWidgetItem*>items = getItemListForRow(item->myRow);
	int w = 0;
	int hotspot_w = 0;
	if (items.size() < 3) {
		pixmap.fill(Qt::white);
		item->render(&pixmap);
	} else {
		pixmap.fill(QColor(0,0,0,0));
		for (int i=0; i<3; i++) {
			items.at(i)->render(&pixmap,QPoint(w,0));
			if (item == items.at(i)) {
				hotspot_w = w;
			}
			w += items.at(i)->width();
		}
	}

	QPainter p;
	p.begin(&pixmap);
	p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
	p.fillRect(pixmap.rect(), QColor(0, 0, 0, 140));
	p.end();

	drag->setMimeData(mdata);
	drag->setPixmap(pixmap);
	drag->setHotSpot(item->dragBeginPos() + QPoint(hotspot_w,0));

	fxTable->saveScrollPos();
	fxTable->removeRow(item->myRow);
	fxTable->setOldScrollPos();

	Qt::DropAction dropaction = drag->exec();
	// qDebug() << "InitRowDrag result: Dropaction:" << dropaction;
	if (dropaction != Qt::MoveAction) {
		refreshList();
	}
}

void FxListWidget::closeEvent(QCloseEvent *)
{
	if (m_originFxItem) {
		if (FxItem::exists(m_originFxItem)) {
			m_originFxItem->setWidgetPosition(QtStaticTools::qRectToString(geometry()));
		} else {
			qWarning() << Q_FUNC_INFO << "origin fxitem not existing, but pointer is not NULL";
		}
	}
}


FxListWidgetItem *FxListWidget::new_fxlistwidgetitem(FxItem *fx, const QString &text, int coltype)
{
	FxListWidgetItem * item = new FxListWidgetItem(fx,text,static_cast<FxListWidgetItem::ColumnType>(coltype));
	connect(item,SIGNAL(itemClicked(FxListWidgetItem*)),this,SLOT(if_fxitemwidget_clicked(FxListWidgetItem*)));
	connect(item,SIGNAL(itemDoubleClicked(FxListWidgetItem*)),this,SLOT(if_fxitemwidget_doubleclicked(FxListWidgetItem*)));
	connect(item,SIGNAL(itemTextEdited(FxListWidgetItem*,QString)),this,SLOT(if_fxitemwidget_edited(FxListWidgetItem*,QString)));
	connect(this,SIGNAL(editableChanged(bool)),item,SLOT(setEditable(bool)));
	connect(item,SIGNAL(draged(FxListWidgetItem*)),this,SLOT(initRowDrag(FxListWidgetItem*)),Qt::QueuedConnection);
	connect(item,SIGNAL(seekToPerMille(FxListWidgetItem*,int)),this,SLOT(if_fxitemwidget_seeked(FxListWidgetItem*,int)),Qt::QueuedConnection);
	connect(item,SIGNAL(tabPressedInEdit(FxListWidgetItem*)),this,SLOT(if_fxitemwidget_tab_pressed(FxListWidgetItem*)));
	connect(item,SIGNAL(enterPressedInEdit(FxListWidgetItem*)),this,SLOT(if_fxitemwidget_enter_pressed(FxListWidgetItem*)));

	item->setEditable(m_isEditable);
	return item;
}

void FxListWidget::create_fxlist_row(FxItem *fx, FxList *fxlist, int row)
{
	if (!fx)
		return;

	FxListWidgetItem *item;

	QFont key_font;
	key_font.setPointSize(14);
	key_font.setBold(true);

	ColorSettings *color = AppCentral::ref().colorSettings;

	int col = 0;

	if (fxlist->showColumnKeyFlag) {
		QString key;
		if (fx->keyCode() != Qt::Key_Space) {
			key = QtStaticTools::keyToString(fx->keyCode());
		}

		item = new_fxlistwidgetitem(fx,key,FxListWidgetItem::CT_KEY);
		item->itemLabel->hide();
		item->setTextColor(color->pKeyColumn);
		item->setTextCentered(true);
		item->itemEdit->setMinimized(true);
		item->itemEdit->setSingleKeyEditEnabled(true);
		item->itemEdit->setFont(key_font);
		item->setSizePolicy(QSizePolicy::Maximum,QSizePolicy::Preferred);
		item->myRow = row;
		item->myColumn = col;
		fxTable->setCellWidget(row,col++,item);
	}

	item = new_fxlistwidgetitem(fx,fx->name(),FxListWidgetItem::CT_NAME);
	item->myRow = row;
	item->myColumn = col;
	item->itemLabel->hide();
	fxTable->setCellWidget(row,col++,item);


	item = new_fxlistwidgetitem(fx,"",FxListWidgetItem::CT_FX_TYPE);
	item->setNeverEditable(true);
	item->itemLabel->setSizePolicy(QSizePolicy::Maximum,QSizePolicy::Preferred);
	item->itemEdit->hide();
	item->myRow = row;
	item->myColumn = col;
	fxTable->setCellWidget(row,col++,item);

	if (fxlist->showColumnIdFlag) {
		item = new_fxlistwidgetitem(fx,QString::number(fx->id()),FxListWidgetItem::CT_ID);
		item->setNeverEditable(true);
		item->itemEdit->setMinimized(true);
		item->myRow = row;
		item->myColumn = col;
		fxTable->setCellWidget(row,col++,item);
	}

	if (fxlist->showColumnPredelayFlag) {
		item = new_fxlistwidgetitem(fx,QString::number(fx->preDelay()),FxListWidgetItem::CT_PRE_DELAY);
		item->myRow = row;
		item->myColumn = col;
		item->itemEdit->setMinimized(true);
		item->itemLabel->hide();
		fxTable->setCellWidget(row,col++,item);
	}

	if (fxlist->showColumnFadeinFlag) {
		item = new_fxlistwidgetitem(fx,QString::number(fx->fadeInTime()),FxListWidgetItem::CT_FADEIN_TIME);
		item->myRow = row;
		item->myColumn = col;
		item->itemEdit->setMinimized(true);
		item->itemLabel->hide();
		fxTable->setCellWidget(row,col++,item);
	}

	if (fxlist->showColumnMoveFlag) {
		item = new_fxlistwidgetitem(fx,QString::number(fx->moveTime()),FxListWidgetItem::CT_MOVE_TIME);
		item->myRow = row;
		item->myColumn = col;
		item->itemEdit->setMinimized(true);
		item->itemLabel->hide();
		fxTable->setCellWidget(row,col++,item);
	}

	if (fxlist->showColumnHoldFlag) {
		item = new_fxlistwidgetitem(fx,QString::number(fx->holdTime()),FxListWidgetItem::CT_HOLD_TIME);
		item->myRow = row;
		item->myColumn = col;
		item->itemEdit->setMinimized(true);
		item->itemLabel->hide();
		fxTable->setCellWidget(row,col++,item);
	}

	if (fxlist->showColumnFadeoutFlag) {
		item = new_fxlistwidgetitem(fx,QString::number(fx->fadeOutTime()),FxListWidgetItem::CT_FADEOUT_TIME);
		item->myRow = row;
		item->myColumn = col;
		item->itemEdit->setMinimized(true);
		item->itemLabel->hide();
		fxTable->setCellWidget(row,col++,item);
	}

	if (fxlist->showColumnPostdelayFlag) {
		item = new_fxlistwidgetitem(fx,QString::number(fx->postDelay()),FxListWidgetItem::CT_POST_DELAY);
		item->myRow = row;
		item->myColumn = col;
		item->itemEdit->setMinimized(true);
		item->itemLabel->hide();
		fxTable->setCellWidget(row,col++,item);
	}
}

void FxListWidget::updateFxListRow(FxItem *fx, FxList *fxlist, int row)
{
	FxListWidgetItem *item;

	if (fxlist->showColumnKeyFlag) {
		QString key;
		if (fx->keyCode() != Qt::Key_Space) {
			key = QtStaticTools::keyToString(fx->keyCode());
		}

		item = findFxListWidgetItem(row, FxListWidgetItem::CT_KEY);
		if (item) {
			item->setText(key);
			item->setWarn(fx->isWarn());
		}
	}


	item = findFxListWidgetItem(row, FxListWidgetItem::CT_NAME);
	if (item) {
		item->setText(fx->name());
		item->setWarn(fx->isWarn());

		if (fx->loopValue() > 1) {
			item->itemExtra->setPixmap(QPixmap(":/gfx/icons/audio_repeat_22.png"));
			item->itemExtra->show();
		}
		else if (fx->preDelay() == -1) {
			item->itemExtra->setPixmap(QPixmap(":/gfx/icons/green_down_22.png"));
			item->itemExtra->show();
		}
		else {
			item->itemExtra->hide();
		}

		switch (fx->fxType()) {
		case FX_AUDIO:
			//			if (fxa->seekPosPerMille() > 0) {
			//				item->setActivationProgressA(fxa->seekPosPerMille());
			//				qDebug() << "seek pos" << fxa->seekPosPerMille();
			//			}
			break;
		case FX_SCENE:
			break;
		case FX_AUDIO_PLAYLIST:
			break;
		case FX_SEQUENCE:
			break;
		default:
			break;
		}
		item->update();
	}

	item = findFxListWidgetItem(row, FxListWidgetItem::CT_FX_TYPE);
	if (item) {
		switch (fx->fxType()) {
		case FX_AUDIO:
			if (reinterpret_cast<FxAudioItem*>(fx)->isPicClip) {
				item->itemLabel->setPixmap(QPixmap(":/gfx/icons/picclip.png"));
			}
			else if (reinterpret_cast<FxAudioItem*>(fx)->isFxClip) {
				item->itemLabel->setPixmap(QPixmap(":/gfx/icons/video.png"));
			}
			else {
				item->itemLabel->setPixmap(QPixmap(":/gfx/icons/audio_speaker_grey.png"));
			}
			break;
		case FX_SCENE:
			item->itemLabel->setPixmap(QPixmap(":/gfx/icons/scene_mixer.png"));
			break;
		case FX_AUDIO_PLAYLIST:
			item->itemLabel->setPixmap(QPixmap(":/gfx/icons/playlist.png"));
			break;
		case FX_SEQUENCE:
			item->itemLabel->setPixmap(QPixmap(":/gfx/icons/sequence.png"));
			break;
		case FX_SCRIPT:
			item->itemLabel->setPixmap(QPixmap(":/gfx/icons/script.png"));
			break;
		case FX_TIMELINE:
			item->itemLabel->setPixmap(QPixmap(":/gfx/icons/timeline_item.png"));
			break;
		default:
			break;
		}
		item->update();
	}

	if (fxlist->showColumnIdFlag) {
		item = findFxListWidgetItem(row, FxListWidgetItem::CT_ID);
		if (item) {
			item->setText(QString::number(fx->id()));
			item->update();
		}
	}

	if (fxlist->showColumnPredelayFlag) {
		item = findFxListWidgetItem(row, FxListWidgetItem::CT_PRE_DELAY);
		if (item) {
			item->setText(QString::number(fx->preDelay()));
			item->update();
		}
	}

	if (fxlist->showColumnFadeinFlag) {
		item = findFxListWidgetItem(row, FxListWidgetItem::CT_FADEIN_TIME);
		if (item) {
			item->setText(QString::number(fx->fadeInTime()));
			item->update();
		}
	}

	if (fxlist->showColumnMoveFlag) {
		item = findFxListWidgetItem(row, FxListWidgetItem::CT_MOVE_TIME);
		if (item) {
			item->setText(QString::number(fx->moveTime()));
			item->update();
		}
	}

	if (fxlist->showColumnHoldFlag) {
		item = findFxListWidgetItem(row, FxListWidgetItem::CT_HOLD_TIME);
		if (item) {
			item->setText(QString::number(fx->holdTime()));
			item->update();
		}
	}

	if (fxlist->showColumnFadeoutFlag) {
		item = findFxListWidgetItem(row, FxListWidgetItem::CT_FADEOUT_TIME);
		if (item) {
			item->setText(QString::number(fx->fadeOutTime()));
			item->update();
		}
	}

	if (fxlist->showColumnPostdelayFlag) {
		item = findFxListWidgetItem(row, FxListWidgetItem::CT_POST_DELAY);
		if (item) {
			item->setText(QString::number(fx->postDelay()));
			item->update();
		}
	}
}

void FxListWidget::moveItemToBin(FxListWidgetItem *item, bool noTableRefresh)
{
	if (!item || !fxList() || !item->linkedFxItem)
		return;

	FxItem *fx = item->linkedFxItem;

	// get or create BIN FxSeqItem which is the container
	FxSeqItem *fxseq = fxList()->findBinSeqItem();
	if (!fxseq) {
		fxseq = fxList()->addFxSequence();
		fxseq->setName("BIN");
		fxseq->setDescription("This is a container for Fx storage");
	}

	if (!fxseq) {
		LOGERROR("BIN Fx Sequence not available!");
		return;
	}

	// remove FxItem from this list
	fxList()->removeOne(fx);
	// and append it in the FxSeqItem beyond the list
	fxseq->fxList()->append(fx);

	if (!noTableRefresh)
		refreshList();
}

void FxListWidget::convertFxAudioToTimeline(FxListWidgetItem *item)
{
	if (!item || !fxList() || !item->linkedFxItem)
		return;

	FxAudioItem *fxa = dynamic_cast<FxAudioItem*>(item->linkedFxItem);
	if (!fxa || fxa->fxType() != FX_AUDIO)
		return;

	FxTimeLineItem *fxtl = fxList()->addFxTimeLine(item->myRow+1);
	if (fxtl->addFxAudioAndEnvelope(fxa, 0)) {
		int ret = QMessageBox::question(this,tr("Attention")
										,tr("Timeline FX successfully created.\n"
											"Do you want to move the audio FX to BIN now?")
										,QMessageBox::Yes | QMessageBox::No);

		if (ret == QMessageBox::Yes)
			moveItemToBin(item);
	}

	updateList();
}

void FxListWidget::refreshList(int sliderpos)
{
	// qDebug("FxListWidget refresh");
	if (m_fxList) {
		setFxList(m_fxList);
		if (sliderpos >= 0)
			fxTable->verticalScrollBar()->setSliderPosition(sliderpos);
	}
}

void FxListWidget::updateList()
{
	int curScrollPos = fxTable->verticalScrollBar()->sliderPosition();
	refreshList(curScrollPos);
}

void FxListWidget::refreshFxItem(FxItem *fx)
{
	if (!FxItem::exists(fx)) return;

	int fx_in_row = getRowThatContainsFxItem(fx);
	if (fx_in_row >= 0) {
		updateFxListRow(fx,fxList(),fx_in_row);
	}
}

void FxListWidget::setEditable(bool state)
{
	if (state != m_isEditable) {
		unselectRows();
		m_isEditable = state;
		emit editableChanged(state);
	}
	if (state != editButton->isChecked()) {
		editButton->setChecked(state);
	}
}

/**
 * @brief Set selection status of specified row
 * @param row The row number
 * @param state true: select, false: unselect
 */
void FxListWidget::setRowSelected(int row, bool state)
{
	if (state) {
		if (!m_selectedRows.contains(row)) {
			m_selectedRows.append(row);
			fxTable->setRangeSelected(QTableWidgetSelectionRange(row,0,row,1),true);
		}
	} else {
		fxTable->setRangeSelected(QTableWidgetSelectionRange(row,0,row,1),false);
		m_selectedRows.removeAll(row);
	}

	foreach(FxListWidgetItem* item, getItemListForRow(row)) {
		item->setSelected(state);			///ooo
	}
}

void FxListWidget::setSingleRowSelected(int row)
{
	bool not_selected_yet = true;

	for(int selrow : m_selectedRows) {
		if (selrow != row) {
			setRowSelected(selrow,false);
		} else {
			not_selected_yet = false;
		}
	}

	if (not_selected_yet)
		setRowSelected(row,true);
}

/**
 * @brief Unselect all rows
 */
void FxListWidget::unselectRows()
{
	while (m_selectedRows.size()) {
		setRowSelected(m_selectedRows.takeFirst(),false);
	}
	m_curSelectedFxItem = 0;
}

void FxListWidget::propagateSceneStatus(FxSceneItem *scene)
{
	Q_UNUSED(scene);
	//	int row = getRowThatContainsFxItem(scene);
	//	WidItemList widlist = getItemListForRow(row);
	//	if (widlist.size()) {
	//		FxListWidgetItem *item = widlist.at(1);
	//		if (scene->isActive()) {
	//			item->setActivationProgress(1,1);
	//		}
	//		else if (scene->isVisible()) {
	//			if (scene->isOnStageIntern())
	//				item->setActivationProgressA(1000);
	//			if (scene->isOnStageExtern())
	//				item->setActivationProgressB(1000);
	//		}
	//		else {
	//			item->setActivationProgress(0,0);
	//		}
	//	}

}

void FxListWidget::propagateSceneFadeProgress(FxSceneItem *scene, int perMilleA, int perMilleB)
{
	int row = getRowThatContainsFxItem(scene);
	WidItemList widlist = getItemListForRow(row);
	if (widlist.size()) {
		int column = 0;
		if (fxList()->showColumnKeyFlag)
			column = 1;
		FxListWidgetItem *item = widlist.at(column);
		if (scene->isActive()) {
			// qDebug("propagateSceneFadeProgress is active");
			item->setActivationProgress(perMilleA,perMilleB);
		}
		else if (scene->isVisible()) {
			// qDebug("propagateSceneFadeProgress is visible");
			item->setActivationProgress(perMilleA,perMilleB);
			if (scene->isOnStageIntern())
				item->setActivationProgressA(1000);
		}
		else {
			item->setActivationProgress(0,0);
		}
	}
}

void FxListWidget::propagateAudioStatus(const AUDIO::AudioCtrlMsg &msg)
{
	if (msg.ctrlCmd == CMD_STATUS_REPORT || msg.ctrlCmd == CMD_AUDIO_STATUS_CHANGED || msg.ctrlCmd == CMD_VIDEO_STATUS_CHANGED) {
		int row = getRowThatContainsFxItem(msg.fxAudio);
		WidItemList widlist = getItemListForRow(row);
		if (widlist.size()) {
			int column = 0;
			if (fxList()->showColumnKeyFlag)
				column = 1;
			FxListWidgetItem *item = widlist.at(column);

			switch (msg.currentAudioStatus) {
			case AUDIO_IDLE:
			case AUDIO_ERROR:
				item->setActivationProgressA(0);
				break;
			default:
				if (msg.progress >= 0) {
					item->setActivationProgressA(msg.progress);
				}
				break;
			}
		}
	}
}

void FxListWidget::cloneRowFromPTable(PTableWidget *srcPtable, int srcRow, int destRow, bool removeSrc)
{
	if (debug > 1) qDebug("%s clone row: %d to row: %d remove:%d",Q_FUNC_INFO,srcRow, destRow, removeSrc);

	FxListWidget *srcwidget = FxListWidget::findFxListWidget(srcPtable);
	if (srcwidget) {
		srcwidget->refreshList();

		FxItem *srcFx = srcwidget->fxList()->getFxByListIndex(srcRow);
		if (!FxItem::exists(srcFx)) return;

		if (!isFxItemPossibleHere(srcFx)) {
			MessageDialog *dialog = new MessageDialog(this);
			dialog->showInformation(tr("Destination not suitable for this FX")
									,tr("Copying or moving this FX is not allowed"));
			return;
		}

		FxItem *destFx;
		if (removeSrc) {
			destFx = srcFx;
		} else {
			destFx = FxItemTool::cloneFxItem(srcFx);
		}

		if (destRow >= 0 && destRow < fxList()->size()) {
			fxList()->insert(destRow,destFx);
		} else {
			fxList()->append(destFx);
		}
		refreshList();

		if (removeSrc) {
			srcwidget->fxList()->removeOne(srcFx);
			srcwidget->refreshList();
		}
	}

}



void FxListWidget::onFxItemSelectedInChildWidget(FxItem *fx)
{
	if (debug)
		qDebug("Selected FxItem in Child: %s",fx?fx->name().toLocal8Bit().data():"NULL");
	emit fxItemSelectedInChildFxListWidget(fx);
}

void FxListWidget::propagateStatusMsg(FxItem *fx, const QString &msg)
{
	qDebug() << "timeline status changed:" << msg << fx->name();

	int row = getRowThatContainsFxItem(fx);
	if (row < 0)
		return;

	WidItemList widlist = getItemListForRow(row);
	if (widlist.size()) {
		int column = 0;
		if (fxList()->showColumnKeyFlag)
			column = 1;
		FxListWidgetItem *item = widlist.at(column);
		item->setStatusText(msg);
	}
}

/**
 * @brief FxListWidget::on_fxTable_itemClicked
 * @param item
 */
void FxListWidget::on_fxTable_itemClicked(QTableWidgetItem *item)
{
	qDebug() << Q_FUNC_INFO << item << item->text();
	FxListWidgetItem *myitem = reinterpret_cast<FxListWidgetItem*>(item);
	if_fxitemwidget_clicked(myitem);
}

void FxListWidget::on_fxTable_itemDoubleClicked(QTableWidgetItem *item)
{
	FxListWidgetItem *myitem = reinterpret_cast<FxListWidgetItem*>(item);
	if_fxitemwidget_doubleclicked(myitem);
}

void FxListWidget::moveRowFromTo(int srcrow, int destrow)
{
	if (debug > 1)
		qDebug("FxListWidget::moveRowFromTo: %d to %d",srcrow,destrow);

	if (m_fxList) {
		FxItem *cur = 0;
		if (srcrow >= 0 && srcrow < m_fxList->size()) cur = m_fxList->at(srcrow);
		m_fxList->moveFromTo(srcrow,destrow);
		// setFxList(myfxlist);
		if (cur) {
			qDebug() << "select current:" << cur->name();
			m_curSelectedFxItem = cur;
			selectFx(cur);
		}
		emit listModified();
	}
}


void FxListWidget::on_autoProceedCheck_clicked(bool checked)
{
	if (m_fxList) {
		m_fxList->setAutoProceedSequence(checked);
	}
}

void FxListWidget::on_loopCheck_clicked(bool checked)
{
	if (m_fxList) {
		FxItem *parentfx = m_fxList->parentFx();
		m_fxList->setLoopList(checked);
		if (checked) {
			if (parentfx) {
				parentfx->setLoopValue(10000);
			} else {
				m_fxList->setLoopTimes(100000);
			}
			m_fxList->setLoopList(true);
		} else {
			if (parentfx) {
				parentfx->setLoopValue(1);
			} else {
				m_fxList->setLoopTimes(1);
			}
			m_fxList->setLoopList(false);
		}
	}
}

void FxListWidget::on_randomCheckBox_clicked(bool checked)
{
	if (m_fxList) {
		m_fxList->setRandomized(checked);
	}
}


void FxListWidget::on_fxTable_itemChanged(QTableWidgetItem *item)
{
	FxListWidgetItem *myitem = reinterpret_cast<FxListWidgetItem*>(item);
	FxItem *fx = myitem->linkedFxItem;
	switch (myitem->columnType) {
	case FxListWidgetItem::CT_NAME:
		fx->setName(myitem->itemText);
		emit listModified();
		break;
	case FxListWidgetItem::CT_KEY:
		{
			int old_code = fx->keyCode();
			int code = 0;
			QString text = myitem->text();
			if (text.size()) {
				code = QtStaticTools::stringToKey(text);
			}
			if (old_code != code) {
				fx->setKeyCode(code);
				emit listModified();
			}
			myitem->itemEdit->setText(QtStaticTools::keyToString(code));
		}
	default:
		break;
	}
}

void FxListWidget::if_fxitemwidget_clicked(FxListWidgetItem *listitem)
{
	if (!listitem) return;
	if (/*m_selectedRows.size() > 1 && */QApplication::mouseButtons() & Qt::RightButton) {
		m_curClickedFxListWidgetItem = listitem;
		return;
	}

	// qDebug("FxListWidget -> clicked -> coltype %d -> %s",listitem->columnType,listitem->text().toLocal8Bit().data());
	FxItem *fx = listitem->linkedFxItem;
	if (!FxItem::exists(fx)) return;

	switch (listitem->columnType) {
	case FxListWidgetItem::CT_KEY:
	case FxListWidgetItem::CT_NAME:
		if (m_selectedRows.isEmpty() || m_activeKeyModifiers == 0) {
			m_fxList->setNextFx(fx);
			m_fxList->setPrevFx(m_fxList->findSequenceForerunner(fx));
			if (m_curSelectedFxItem != fx) {
				m_curSelectedFxItem = fx;
				emit fxItemSelected(fx);
			}
			unselectRows();
		}
		setRowSelected(listitem->myRow,true);
		m_curSelectedFxItem = listitem->linkedFxItem;
		break;
	default:
		qDebug("Click on this column not implemented yet");

	}
	m_curClickedFxListWidgetItem = listitem;
}

void FxListWidget::column_name_double_clicked(FxItem *fx)
{
	if (!fx)
		return;

	LOGTEXT(tr("<font color=green>Double clicked:</font>: '<b><font color=orange>%1</font></b>'")
			.arg(fx->name()));

	switch (fx->fxType()) {
	case FX_SCENE:
		selectFx(fx);
		emit fxCmdActivated(fx, CMD_FX_START,0);
		break;
	case FX_AUDIO:
		selectFx(fx);
		emit fxCmdActivated(fx,CMD_FX_START,0);
		break;
	case FX_AUDIO_PLAYLIST:
		selectFx(fx);
		emit fxCmdActivated(fx, CMD_FX_START,0);
		break;
	case FX_SEQUENCE:
		selectFx(fx);
		emit fxCmdActivated(fx,CMD_FX_START,0);
		break;
	case FX_SCRIPT:
		selectFx(fx);
		emit fxCmdActivated(fx,CMD_FX_START,0);
		break;
	case FX_TIMELINE:
		selectFx(fx);
		emit fxCmdActivated(fx,CMD_FX_START,0);
		break;
	}
}

void FxListWidget::column_type_double_clicked(FxItem *fx)
{
	emit fxTypeColumnDoubleClicked(fx);
}

void FxListWidget::contextMenuEvent(QContextMenuEvent *event)
{
	if (m_selectedRows.size() > 1)
		return contextMultiItemClicked(event);

	FxListWidgetItem *item = getFxListItemAtPos(event->pos());
	if (item)
		return contextItemClicked(event, item);

	// int x = event->x();
	int y = event->y();
	if (y < upper_context_menu_split)
		return contextFxListClicked(event);

	FxList *fxl = fxList();
	if (!fxl) return;

	// No item is directly selected, but maybe it is marked (green) in list
	int curSelectedRow = getFxListRowFor(m_curSelectedFxItem);		// returns -2, if nothing is selected

	QMenu menu(this);

	// menu.addAction(tr("Sync / Create Partnumber"), this, [=](void) {
	// 	// lambda function here
	// });


	QAction *act;
	act = menu.addAction(tr("Add Audio Fx from disk"));
	act->setObjectName("1");

	act = menu.addAction(tr("New Audio Playlist"));
	act->setObjectName("2");

	act = menu.addAction(tr("New Scene"));
	act->setObjectName("3");

	act = menu.addAction(tr("New Sequence"));
	act->setObjectName("4");

	act = menu.addAction(tr("New Script"));
	act->setObjectName("5");

	act = menu.addAction(tr("New Timeline"));
	act->setObjectName("6");

	menu.addAction("--------------------");
	if (isEditable()) {
		act = menu.addAction(tr("Deactivate Edit Mode"));
	} else {
		act = menu.addAction(tr("Activate Edit Mode"));
	}
	act->setObjectName("10");

	act = menu.exec(event->globalPos());
	if (!act) return;

	switch (act->objectName().toInt()) {
	case 1:
		AppCentral::instance()->addFxAudioDialog(fxList(), this, curSelectedRow+1);
		refreshList();
		break;
	case 2:
		fxList()->addFxAudioPlayList(curSelectedRow);
		refreshList();
		break;
	case 3:
		AppCentral::instance()->addDefaultSceneToFxList(fxList(), curSelectedRow+1);
		refreshList();
		break;
	case 4:
		fxList()->addFxSequence(curSelectedRow+1);
		refreshList();
		break;
	case 5:
		fxList()->addFxScript(curSelectedRow+1);
		refreshList();
		break;
	case 6:
		fxList()->addFxTimeLine(curSelectedRow+1);
		refreshList();
		break;
	case 10:
		setEditable(!isEditable());
		break;

	default:
		break;
	}
}

void FxListWidget::contextItemClicked(QContextMenuEvent *event, FxListWidgetItem *item)
{
	if (!FxItem::exists(item->linkedFxItem))
		return;
	FxItem *fx = item->linkedFxItem;
	FxType fxtype = FxType(fx->fxType());

	int curScrollPos = fxTable->verticalScrollBar()->sliderPosition();

	QMenu menu(this);

	if (m_selectedRows.contains(item->myRow)) {
		menu.addAction(tr("Unselect"), this, [=](void) {
			setRowSelected(item->myRow,false);
			m_curClickedFxListWidgetItem = nullptr;
			m_curSelectedFxItem = nullptr;
		});
	}

	menu.addAction(tr("Edit Fx name"), this, [=](void) {
		QString newname = QInputDialog::getText(this, tr("Edit"), tr("Enter name label for Fx"),
												QLineEdit::Normal, fx->name());
		if (newname.size()) {
			fx->setName(newname);
			refreshList(curScrollPos);
		}
	});

	menu.addAction(tr("Open Fx properties"), this, [=](void) {
		FxItemPropertyWidget *editor = FxItemPropertyWidget::openFxPropertyEditor(item->linkedFxItem);
		if (editor)
			connect(editor,SIGNAL(modified(FxItem*)),this,SLOT(refreshFxItem(FxItem*)));
	});

	if (fxtype == FX_SCENE || fxtype == FX_AUDIO_PLAYLIST || fxtype == FX_SEQUENCE || fxtype == FX_TIMELINE) {
		menu.addAction(tr("Open Fx panel"), this, [=](void) {
			emit fxTypeColumnDoubleClicked(item->linkedFxItem);
		});
	}

	menu.addAction(tr("Execute default action"), this, [=](void) {
		column_name_double_clicked(item->linkedFxItem);
	});

	menu.addAction(tr("Move to BIN"), this, [=](void) {
		moveItemToBin(item);
	});

	menu.addAction(tr("------------"));
	menu.addAction(tr("Delete Fx"), this, [=](void) {
		if (item->linkedFxItem->isUsed()) {
			POPUPERRORMSG(tr("Cancel message"),
						  tr("FX item is used!\nIt's not allowed to delete an active FX."), this);
			return;
		} else {
			fxList()->deleteFx(item->linkedFxItem);
		}
	});

	if (fxtype == FX_SCENE) {
		menu.addAction(tr("Clone Fx Scene"), this, [=](void){
			fxList()->cloneSceneItem(fx);
			refreshList(curScrollPos);
		});
	}

	if (fxtype == FX_SEQUENCE) {
		menu.addAction(tr("Clone Fx Sequence"), this, [=]{
			fxList()->cloneSeqItem(fx);
			refreshList(curScrollPos);
		});
		if (AppCentral::instance()->execCenter->findExecuter(fx)) {
			menu.addAction(tr("Stop Sequence"), this, [=]{
				AppCentral::instance()->unitFx->stopFxSequence(reinterpret_cast<FxSeqItem*>(fx));
			});
			menu.addAction(tr("Stop and BLACK Sequence"), this, [=]{
				AppCentral::instance()->unitFx->stopFxSequence(reinterpret_cast<FxSeqItem*>(fx));
				AppCentral::instance()->unitLight->blackFxItem(fx,200);
			});
		}
	}
	if (fxtype == FX_TIMELINE) {
		menu.addAction(tr("Clone Fx Timeline"), this, [=](void){
			fxList()->cloneTimelineItem(fx);
			refreshList(curScrollPos);
		});
	}
	if (fxtype == FX_SCRIPT) {
		menu.addAction(tr("Clone Fx Script"), this, [=](void){
			fxList()->cloneScriptItem(fx);
			refreshList(curScrollPos);
		});
		menu.addAction(tr("Add Fx Script here"), this, [=](void) {
			fxList()->addFxScript(item->myRow + 1);
			refreshList(curScrollPos);
		});
	}
	if (fxtype == FX_AUDIO) {
		menu.addAction(tr("Start in external video player"), this, [=](void){
			AppCentral::instance()->unitVideo->startFxClip(reinterpret_cast<FxClipItem*>(fx));
		});

		menu.addAction(tr("Convert into Fx Timeline with Volume envelope"), this, [=](void){
			convertFxAudioToTimeline(item);
		});
		menu.addAction(tr("Add Fx Audio here"), this, [=](void) {
			AppCentral::instance()->addFxAudioDialog(fxList(), this, item->myRow + 1);
			refreshList(curScrollPos);
		});
	}

	menu.exec(event->globalPos());
}

void FxListWidget::contextMultiItemClicked(QContextMenuEvent *event)
{
	QMenu menu(this);

	menu.addAction(tr("Unselect all"), this, [=](void) {
		while (!m_selectedRows.isEmpty())
			setRowSelected(m_selectedRows.takeFirst(), false);
		m_curClickedFxListWidgetItem = nullptr;
		m_curSelectedFxItem = nullptr;
	});

	menu.addAction(tr("Move selected to BIN"), this, [=](void) {
		while (!m_selectedRows.isEmpty()) {
			int row = m_selectedRows.takeFirst();
			FxListWidgetItem *it = findFxListWidgetItem(row, FxListWidgetItem::CT_NAME);
			moveItemToBin(it, true);
		}
		refreshList();
	});

	menu.addAction(tr("Clone selected items"), this, [=](void) {
		fxList()->cloneSelectedRows(m_selectedRows);
		refreshList();
	});

	menu.addAction(tr("------------"));
	menu.addAction(tr("Delete all selected FX items"), this, [=](void) {
		int cnt = m_selectedRows.size();
		int ret = QMessageBox::question(this,tr("Attention")
										,tr("This will delete %1 FX items from list!\n"
											"Do you want to continue?").arg(cnt)
										,QMessageBox::Yes | QMessageBox::No);
		if (ret != QMessageBox::Yes)
			return;

		// create a list with FxItems.
		QList<FxItem *>fxlist;
		for (int row : m_selectedRows) {
			FxItem *fx = getFxItemAtRow(row);
			if (fx) {
				if (fx->isUsed()) {
					POPUPERRORMSG(tr("Cancel message"),
								  tr("FX item '%1' is used!\n"
									 "It's not allowed to delete an active FX.").arg(fx->name()),this);
					return;
				} else {
					fxlist.append(fx);
				}
			}
		}

		// now delete FxItems
		for (FxItem *fx : fxlist)
			fxList()->deleteFx(fx);
	});

	menu.exec(event->globalPos());
}

void FxListWidget::contextFxListClicked(QContextMenuEvent *event)
{
	FxList *fxl = fxList();
	if (!fxl) return;

	QMenu menu(this);
	QAction *act;

	int visibleCnt = 0;
	if (fxList()->showColumnIdFlag) {
		act = menu.addAction(tr("Hide ID Column"));
		visibleCnt++;
	} else {
		act = menu.addAction(tr("Show ID Column"));
	}
	act->setObjectName("1");
	if (fxList()->showColumnPredelayFlag) {
		visibleCnt++;
		act = menu.addAction(tr("Hide PreDelay Column"));
	} else {
		act = menu.addAction(tr("Show PreDelay Column"));
	}
	act->setObjectName("2");
	if (fxList()->showColumnFadeinFlag) {
		visibleCnt++;
		act = menu.addAction(tr("Hide FadeIN time column"));
	} else {
		act = menu.addAction(tr("Show FadeIN time column"));
	}
	act->setObjectName("3");
	if (fxList()->showColumnMoveFlag) {
		visibleCnt++;
		act = menu.addAction(tr("Hide Move time column"));
	} else {
		act = menu.addAction(tr("Show Move time column"));
	}
	act->setObjectName("4");
	if (fxList()->showColumnHoldFlag) {
		visibleCnt++;
		act = menu.addAction(tr("Hide Hold time Column"));
	} else {
		act = menu.addAction(tr("Show Hold time Column"));
	}
	act->setObjectName("5");
	if (fxList()->showColumnFadeoutFlag) {
		visibleCnt++;
		act = menu.addAction(tr("Hide FadeOut time column"));
	} else {
		act = menu.addAction(tr("Show FadeOut time column"));
	}
	act->setObjectName("6");
	if (fxList()->showColumnPostdelayFlag) {
		visibleCnt++;
		act = menu.addAction(tr("Hide PostDelay column"));
	} else {
		act = menu.addAction(tr("Show PostDelay column"));
	}
	act->setObjectName("7");

	menu.addAction(tr("------------"));
	if (visibleCnt < 7) {
		act = menu.addAction(tr("Show all columns"));
		act->setObjectName("10");
	}
	if (visibleCnt > 0) {
		act = menu.addAction(tr("Hide all columns"));
		act->setObjectName("11");
	}

	act = menu.exec(event->globalPos());
	if (!act) return;

	switch (act->objectName().toInt()) {
	case 1:
		fxl->showColumnIdFlag = !fxl->showColumnIdFlag;
		refreshList();
		break;
	case 2:
		fxl->showColumnPredelayFlag = !fxl->showColumnPredelayFlag;
		refreshList();
		break;
	case 3:
		fxl->showColumnFadeinFlag = !fxl->showColumnFadeinFlag;
		refreshList();
		break;
	case 4:
		fxl->showColumnHoldFlag = !fxl->showColumnHoldFlag;
		refreshList();
		break;
	case 5:
		fxl->showColumnFadeoutFlag = !fxl->showColumnFadeoutFlag;
		refreshList();
		break;
	case 6:
		fxl->showColumnPostdelayFlag = !fxl->showColumnPostdelayFlag;
		refreshList();
		break;
	case 7:
		fxl->showColumnMoveFlag = !fxl->showColumnMoveFlag;
		refreshList();
		break;
	case 10:
		fxl->setColumnFlag(0xfe, true);
		refreshList();
		break;
	case 11:
		fxl->setColumnFlag(0xfe, false);
		refreshList();
		break;

	}
}


void FxListWidget::if_fxitemwidget_doubleclicked(FxListWidgetItem *listitem)
{
	if (!listitem) return;

	FxItem *fx = listitem->linkedFxItem;
	// bool editmode = AppCentral::instance()->isEditMode();

	if (fx) {
		switch(listitem->columnType) {
		case FxListWidgetItem::CT_NAME:
			return column_name_double_clicked(fx);
		case FxListWidgetItem::CT_FX_TYPE:
			return column_type_double_clicked(fx);
		default:
			break;
		}
	}

}

void FxListWidget::if_fxitemwidget_tab_pressed(FxListWidgetItem *listitem)
{
	FxItem *fx = listitem->linkedFxItem;
	if (!FxItem::exists(fx)) return;

	int newcol = listitem->myColumn+1;
	int newrow = listitem->myRow;

	if (listitem->columnType == FxListWidgetItem::CT_NAME)
		newcol++;

	FxListWidgetItem *nextitem = static_cast<FxListWidgetItem*>(fxTable->cellWidget(newrow,newcol));
	if (nextitem) {
		nextitem->itemEdit->selectAll();
		nextitem->itemEdit->setFocus();
	}

}

void FxListWidget::if_fxitemwidget_enter_pressed(FxListWidgetItem *listitem)
{
	FxItem *fx = listitem->linkedFxItem;
	if (!FxItem::exists(fx)) return;

	qDebug("Enter pressed in fx: %s : coltype: %d"
		   ,fx->name().toLocal8Bit().data(),listitem->columnType);

	int newcol = listitem->myColumn;
	int newrow = listitem->myRow+1;

	FxListWidgetItem *nextitem = static_cast<FxListWidgetItem*>(fxTable->cellWidget(newrow,newcol));
	if (nextitem) {
		nextitem->itemEdit->selectAll();
		nextitem->itemEdit->setFocus();
	}

}

void FxListWidget::if_fxitemwidget_edited(FxListWidgetItem *listitem, const QString &text)
{
	FxItem *fx = listitem->linkedFxItem;
	if (!FxItem::exists(fx)) return;

	int keycode = 0;

	switch(listitem->columnType) {
	case FxListWidgetItem::CT_NAME:
		fx->setName(text);
		break;
	case FxListWidgetItem::CT_KEY:
		keycode = QtStaticTools::stringToKey(text);
		fx->setKeyCode(keycode);
		if (fx->keyCode() == 0)
			listitem->setText("");
		break;
	case FxListWidgetItem::CT_PRE_DELAY:
		fx->setPreDelay(QtStaticTools::timeStringToMS(text));
		break;
	case FxListWidgetItem::CT_POST_DELAY:
		fx->setPostDelay(QtStaticTools::timeStringToMS(text));
		break;
	case FxListWidgetItem::CT_FADEIN_TIME:
		fx->setFadeInTime(QtStaticTools::timeStringToMS(text));
		break;
	case FxListWidgetItem::CT_FADEOUT_TIME:
		fx->setFadeOutTime(QtStaticTools::timeStringToMS(text));
		break;
	case FxListWidgetItem::CT_HOLD_TIME:
		fx->setHoldTime(QtStaticTools::timeStringToMS(text));
		break;
	case FxListWidgetItem::CT_MOVE_TIME:
		fx->setMoveTime(QtStaticTools::timeStringToMS(text));
		break;

	default:
		break;
	}
}

void FxListWidget::if_fxitemwidget_seeked(FxListWidgetItem *listitem, int perMille)
{
	FxItem *fx = listitem->linkedFxItem;
	if (!FxItem::exists(fx)) return;

	switch(listitem->columnType) {
	case FxListWidgetItem::CT_NAME:
		if (fx->fxType() == FX_AUDIO) {
			/// @todo: Do this via AudioCmd Message
			AppCentral::instance()->unitAudio->seekPosPerMilleFxAudio(reinterpret_cast<FxAudioItem*>(fx),perMille);
		}
		break;
	case FxListWidgetItem::CT_KEY:
		break;
	case FxListWidgetItem::CT_PRE_DELAY:
		break;
	case FxListWidgetItem::CT_POST_DELAY:
		break;
	case FxListWidgetItem::CT_FADEIN_TIME:
		break;
	case FxListWidgetItem::CT_FADEOUT_TIME:
		break;
	case FxListWidgetItem::CT_HOLD_TIME:
		break;
	case FxListWidgetItem::CT_MOVE_TIME:
		break;

	default:
		break;
	}

}

void FxListWidget::drop_event_receiver(QString str, int row)
{
	Q_ASSERT(fxList());

	if (!str.startsWith("file://")) {
		DEBUGERROR("Add Drag'n'Drop File: %s not valid",str.toLatin1().data());
		return;
	} else {
		LOGTEXT(tr("Add Drag'n'Drop Fx: %1").arg(str));
	}

	QString path = str.mid(7);
	if (path.size()) {
		fxList()->addFxAudioSimple(path,row);
		refreshList();
	}
}


void FxListWidget::on_closeButton_clicked()
{
	FxListWidget::destroyFxListWidget(this);
}

void FxListWidget::on_editButton_clicked(bool checked)
{
	setEditable(checked);

	if (parentWidget() == nullptr) {
		setWindowFlag(Qt::WindowStaysOnTopHint);
		show();
	}
}


void FxListWidget::on_showRowNumCheck_clicked(bool checked)
{
	fxTable->verticalHeader()->setVisible(checked);
}

void FxListWidget::on_fadeToButton_clicked(bool checked)
{
	emit fadeToModeChanged(checked);
}

void FxListWidget::setActiveKeyModifiers(uint mods)
{
	m_activeKeyModifiers = mods;
}
