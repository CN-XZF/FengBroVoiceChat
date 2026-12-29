// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "ConfigDialog.h"
#include "AccountData.h"
#include "FengWindow.h"

#include "AudioInput.h"
#include "AudioOutput.h"
#include "Global.h"
#include "FengStyle.h"

#include <QMenu>
#include <QScrollArea>
#include <QVBoxLayout>
#include <QtCore/QMutexLocker>
#include <QtGui/QScreen>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPushButton>


// init static member fields
QMutex ConfigDialog::s_existingWidgetsMutex;
QHash< QString, ConfigWidget * > ConfigDialog::s_existingWidgets;

ConfigDialog::ConfigDialog(QWidget *p) : QDialog(p) {
	setupUi(this);
	setWindowTitle(tr("设置"));
	gridLayout->setContentsMargins(0, 0, 22, 0);
	gridLayout->setHorizontalSpacing(22);
	gridLayout->setVerticalSpacing(0);
	railLayout->setContentsMargins(10, 0, 10, 12);
	railLayout->setSpacing(0);
	horizontalLayout->setContentsMargins(0, 14, 0, 16);
	qlwIcons->setIconSize(QSize(20, 20));
	qlwIcons->setSpacing(2);
	qlwIcons->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	qlwIcons->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
	qlwIcons->setFrameShape(QFrame::NoFrame);
	dialogButtonBox->button(QDialogButtonBox::Ok)->setObjectName(QStringLiteral("saveSettings"));
	FengStyle::bind(this, QStringLiteral(R"FENG(
QDialog#ConfigDialog, QStackedWidget#qswPages, QScrollArea, QScrollArea > QWidget > QWidget {
	background: #f5f7fb; color: #20324b; border: none;
}
QFrame#settingsRail { background: #eaf0f8; border-right: 1px solid #dae3f0; }
QLabel, QCheckBox, QRadioButton { color: #31445f; background: transparent; }
QLabel#railTitle, QLabel#pageTitle { color: #1a2b43; font-size: 20px; font-weight: 600; padding: 19px 0 17px; }
QLabel#railTitle { padding-left: 14px; }
QListWidget#qlwIcons { background: transparent; border: none; outline: none; padding: 0; }
QListWidget#qlwIcons::item { color: #465974; padding: 9px 12px; border-radius: 8px; }
QListWidget#qlwIcons::item:hover { background: #e0e9f6; }
QListWidget#qlwIcons::item:selected { color: #155bbe; background: #d4e4fc; }
QTabBar#settingsTabs { background: transparent; }
QTabBar#settingsTabs::tab { padding: 8px 14px 10px; border: none; border-bottom: 2px solid #dce4ef; color: #506581; background: transparent; }
QTabBar#settingsTabs::tab:hover { color: #2565cc; }
QTabBar#settingsTabs::tab:selected { color: #145fbf; border-bottom-color: #347ee6; }
QGroupBox { background: white; color: #233958; border: 1px solid #e0e7f0; border-radius: 11px; margin: 0; padding: 36px 9px 9px; }
QGroupBox::title { subcontrol-origin: margin; subcontrol-position: top left; left: 9px; top: 9px; color: #203652; font-weight: 600; }
QGroupBox QGroupBox { background: #f5f8fc; padding-top: 28px; border-radius: 8px; }
QCheckBox, QRadioButton { spacing: 7px; min-height: 23px; }
QRadioButton::indicator { width: 14px; height: 14px; border-radius: 8px; background: transparent; border: 1px solid #899ab2; }
QRadioButton::indicator:checked { width: 6px; height: 6px; background: white; border: 5px solid #387be3; }
QRadioButton::indicator:disabled { border-color: #8994a5; }
QCheckBox::indicator { width: 14px; height: 14px; border: 1px solid #8494ab; border-radius: 4px; }
QCheckBox::indicator:checked { background: #387be3; border-color: #387be3; image: url(:/themes/Default/settings_check.svg); }
QCheckBox::indicator:indeterminate { background: #8093b2; }
QCheckBox::indicator:disabled:checked { background: #8592a6; border-color: #8592a6; }
QComboBox, QLineEdit, QAbstractSpinBox { background: #f6f8fc; border: 1px solid #dae4f1; border-radius: 6px; padding: 5px 8px; min-height: 19px; color: #1e3553; }
QAbstractSpinBox { padding-right: 18px; }
QAbstractSpinBox QLineEdit, QComboBox QLineEdit { border: none; padding: 0; min-height: 0; }
QComboBox:focus, QLineEdit:focus, QAbstractSpinBox:focus { border-color: #3786ed; }
QHeaderView, QHeaderView::section { background: #e9eff7; color: #334966; border: none; }
QHeaderView::section { padding: 7px 5px; }
QTreeWidget, QTableWidget { alternate-background-color: #f5f8fc; }
QTreeWidget, QTableWidget, QTextEdit { border: 1px solid #dce4f0; border-radius: 7px; background: white; color: #253950; selection-background-color: #377bda; selection-color: white; }
QSlider:horizontal { min-height: 22px; }
QSlider::groove:horizontal { height: 5px; border-radius: 2px; background: #dce4ef; }
QSlider::sub-page:horizontal { background: #377de5; border-radius: 2px; }
QSlider::handle:horizontal { background: white; border: 1px solid #8eabd2; width: 15px; margin: -6px 0; border-radius: 8px; }
QSlider::sub-page:horizontal:disabled { background: #aab7c8; }
QPushButton { padding: 6px 13px; border: 1px solid #d4deec; color: #294264; background: white; border-radius: 7px; }
QGroupBox#qgbPlugins QPushButton, QGroupBox#qgbMisc QPushButton { padding: 5px 6px; min-width: 0; font-size: 13px; }
QPushButton:hover { background: #e4efff; }
QPushButton:focus { border-color: #498cec; }
QDialogButtonBox QPushButton, QPushButton#resetMenu { min-width: 56px; min-height: 20px; }
QPushButton#resetMenu { padding-right: 22px; }
QPushButton#saveSettings:pressed { background: #164eae; }
QPushButton#saveSettings { color: white; background: #246cdb; border-color: #246cdb; }
QPushButton#saveSettings:hover { background: #155cc7; }
QPushButton:disabled, QLabel:disabled, QCheckBox:disabled, QRadioButton:disabled, QComboBox:disabled, QLineEdit:disabled { color: #8090a6; }
QScrollBar:vertical { width: 9px; background: transparent; }
QScrollBar::handle:vertical { background: #c2cfe0; border-radius: 4px; min-height: 32px; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
)FENG"),
					QStringLiteral(R"FENG(
QDialog#ConfigDialog, QStackedWidget#qswPages, QScrollArea, QScrollArea > QWidget > QWidget { background: #14161a; color: #e3e9f3; }
QFrame#settingsRail { background: #1a1d23; border-color: #30353e; }
QLabel, QCheckBox, QRadioButton { color: #d6deeb; }
QLabel#pageTitle, QLabel#railTitle { color: #f1f5fb; }
QListWidget#qlwIcons::item { color: #bcc6d6; }
QListWidget#qlwIcons::item:hover { background: #272c34; }
QListWidget#qlwIcons::item:selected { background: #303b50; color: #aacfff; }
QTabBar#settingsTabs::tab { color: #aab5c8; border-bottom-color: #30353f; }
QTabBar#settingsTabs::tab:hover, QTabBar#settingsTabs::tab:selected { color: #91bfff; }
QTabBar#settingsTabs::tab:selected { border-bottom-color: #72acff; }
QGroupBox { background: #1d2027; color: #e6edf8; border-color: #303641; }
QGroupBox::title { color: #f0f4fc; }
QGroupBox QGroupBox { background: #191c22; border-color: #343b45; }
QHeaderView, QHeaderView::section { background: #272d37; color: #dae4f3; }
QTreeWidget, QTableWidget { alternate-background-color: #1b1f26; }
QComboBox, QLineEdit, QAbstractSpinBox, QTextEdit, QTreeWidget, QTableWidget { background: #15181e; color: #e1e8f4; border-color: #383f4d; }
QSlider::groove:horizontal { background: #3c4452; }
QSlider::sub-page:horizontal { background: #649ffa; }
QSlider::sub-page:horizontal:disabled { background: #525e70; }
QSlider::handle:horizontal { background: #f0f5ff; border-color: #a8bcdb; }
QPushButton { background: #282d36; color: #e0e9f8; border-color: #3b4352; }
QPushButton:hover { background: #363f50; }
QPushButton:disabled, QLabel:disabled, QCheckBox:disabled, QRadioButton:disabled, QComboBox:disabled, QLineEdit:disabled { color: #8794a8; }
QScrollBar::handle:vertical { background: #474e5c; }
)FENG"));

	{
		QMutexLocker lock(&s_existingWidgetsMutex);
		s_existingWidgets.clear();
	}


	s = Global::get().s;

	unsigned int idx = 0;
	for (ConfigWidgetNew cwn : *ConfigRegistrar::c_qmNew) {
		ConfigWidget *cw = cwn(s);
		{
			QMutexLocker lock(&s_existingWidgetsMutex);
			s_existingWidgets.insert(cw->getName(), cw);
		}

		addPage(cw, ++idx);
	}

	accounts = new AccountData(s, this);
	addPage(accounts, ++idx);
	updateListView();

	QPushButton *okButton = dialogButtonBox->button(QDialogButtonBox::Ok);
	okButton->setToolTip(tr("Accept changes"));
	okButton->setWhatsThis(tr("This button will accept current settings and return to the application.<br />"
							  "The settings will be stored to disk when you leave the application."));

	QPushButton *cancelButton = dialogButtonBox->button(QDialogButtonBox::Cancel);
	cancelButton->setToolTip(tr("Reject changes"));
	cancelButton->setWhatsThis(tr("This button will reject all changes and return to the application.<br />"
								  "The settings will be reset to the previous positions."));

	QPushButton *applyButton = dialogButtonBox->button(QDialogButtonBox::Apply);
	applyButton->setToolTip(tr("Apply changes"));
	applyButton->setWhatsThis(tr("This button will immediately apply all changes."));

	auto *menu = new QMenu(resetMenu);
	resetMenu->setMenu(menu);
	menu->addAction(tr("撤销当前分类的修改"), this, [this]() {
		if (auto *page = qmIconWidgets.value(qlwIcons->currentItem()))
			page->load(Global::get().s);
	});
	menu->addAction(tr("恢复当前分类默认值"), this, [this]() {
		if (auto *page = qmIconWidgets.value(qlwIcons->currentItem()))
			page->load(Settings());
	});
	menu->addSeparator();
	menu->addAction(tr("全部恢复默认…"), this, [this]() {
		if (QMessageBox::question(this, tr("恢复默认设置"), tr("要将所有设置页恢复为默认值吗？"),
								  QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
			== QMessageBox::Yes) {
			const Settings defaults;
			for (ConfigWidget *page : qmWidgets)
				page->load(defaults);
		}
	});
	okButton->setText(tr("确定"));
	cancelButton->setText(tr("取消"));
	applyButton->setText(tr("应用"));
	updateTabOrder();
	qlwIcons->setFocus();
	FengWindow::decorate(this, true);
	const auto room = screen()->availableGeometry().size();
	resize(qMin(980, room.width() - 36), qMin(720, room.height() - 56));
}

void ConfigDialog::addPage(ConfigWidget *cw, unsigned int idx) {
	// Recompute the scroll range when a section or a conditional option changes.
	auto *area = new QScrollArea(qswPages);
	area->setFrameShape(QFrame::NoFrame);
	area->setWidgetResizable(true);
	area->setFocusPolicy(Qt::NoFocus);
	area->setWidget(cw);
	qhPages.insert(cw, area);
	qswPages->addWidget(area);
	qmWidgets.insert(idx, cw);
	if (auto *layout = cw->layout()) {
		layout->setContentsMargins(0, 0, 8, 4);
		layout->setSpacing(14);
		layout->setSizeConstraint(QLayout::SetMinimumSize);
	}
	cw->load(Global::get().s);
}

ConfigDialog::~ConfigDialog() {
	{
		QMutexLocker lock(&s_existingWidgetsMutex);
		s_existingWidgets.clear();
	}

	for (QWidget *qw : qhPages) {
		delete qw;
	}
}

ConfigWidget *ConfigDialog::getConfigWidget(const QString &name) {
	QMutexLocker lock(&s_existingWidgetsMutex);

	return s_existingWidgets.value(name, nullptr);
}

void ConfigDialog::on_dialogButtonBox_clicked(QAbstractButton *b) {
	switch (dialogButtonBox->standardButton(b)) {
		case QDialogButtonBox::Apply: {
			apply();
			break;
		}
		default:
			break;
	}
}

void ConfigDialog::on_qlwIcons_currentItemChanged(QListWidgetItem *current, QListWidgetItem *previous) {
	if (!current)
		current = previous;

	if (current) {
		pageTitle->setText(current->text());
		QWidget *w = qhPages.value(qmIconWidgets.value(current));
		if (w)
			qswPages->setCurrentWidget(w);
		if (previous) {
			updateTabOrder();
		}
	}
}

void ConfigDialog::updateTabOrder() {
	QPushButton *okButton         = dialogButtonBox->button(QDialogButtonBox::Ok);
	QPushButton *cancelButton     = dialogButtonBox->button(QDialogButtonBox::Cancel);
	QPushButton *applyButton      = dialogButtonBox->button(QDialogButtonBox::Apply);
	QWidget *content              = qmIconWidgets.value(qlwIcons->currentItem());
	if (!content)
		return;
	setTabOrder(cancelButton, okButton);
	setTabOrder(okButton, qlwIcons);
	setTabOrder(qlwIcons, content);
	setTabOrder(content, resetMenu);
	setTabOrder(resetMenu, applyButton);
	setTabOrder(applyButton, cancelButton);
}

void ConfigDialog::updateListView() {
	QWidget *ccw         = qmIconWidgets.value(qlwIcons->currentItem());
	QListWidgetItem *sel = nullptr;

	qmIconWidgets.clear();
	qlwIcons->clear();

	QFontMetrics qfm(qlwIcons->font());
	int configNavbarWidth = 0;

	for (ConfigWidget *cw : qmWidgets) {
		configNavbarWidth = qMax(configNavbarWidth, qfm.horizontalAdvance(cw->title()));

		QListWidgetItem *i = new QListWidgetItem(qlwIcons);
		i->setIcon(cw->icon());
		i->setText(cw->title());
		i->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);

		qmIconWidgets.insert(i, cw);
		if (cw == ccw)
			sel = i;
	}

	// Add space for icon and some padding.
	configNavbarWidth = qMax(172, configNavbarWidth + qlwIcons->iconSize().width() + 56);

	qlwIcons->setMinimumWidth(configNavbarWidth);
	qlwIcons->setMaximumWidth(configNavbarWidth);

	if (sel)
		qlwIcons->setCurrentItem(sel);
	else
		qlwIcons->setCurrentRow(0);
}

bool ConfigDialog::apply() {
	for (const auto *page : qmWidgets) {
		const QString error = page->validationError();
		if (!error.isEmpty()) {
			QMessageBox::warning(this, page->title(), error);
			return false;
		}
	}

	if (!accounts->prepare())
		return false;
	Audio::stop();

	for (ConfigWidget *cw : qmWidgets) {
		cw->save();
	}

	accounts->finish();
	Global::get().s = s;

	for (ConfigWidget *cw : qmWidgets) {
		cw->accept();
	}

	if (!Global::get().s.bAttenuateOthersOnTalk)
		Global::get().bAttenuateOthers = false;

	// They might have changed their keys.
	Global::get().iPushToTalk = 0;

	Audio::start();

	emit settingsAccepted();
	return true;
}

void ConfigDialog::accept() {
	if (!apply())
		return;

	// Save settings to disk
	Global::get().s.save();
	accounts->summary();

	QDialog::accept();
}
