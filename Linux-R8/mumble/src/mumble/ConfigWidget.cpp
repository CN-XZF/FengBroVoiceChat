// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "ConfigWidget.h"

#include "MumbleApplication.h"

#include <QtCore/QMap>
#include <QtGui/QIcon>
#include <QtWidgets/QAbstractButton>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QSlider>
#include <QtWidgets/QTabBar>
#include <QtWidgets/QVBoxLayout>

QMap< int, ConfigWidgetNew > *ConfigRegistrar::c_qmNew;

ConfigRegistrar::ConfigRegistrar(int priority, ConfigWidgetNew n) {
	if (!c_qmNew)
		c_qmNew = new QMap< int, ConfigWidgetNew >();
	iPriority = priority;
	c_qmNew->insert(priority, n);
}

ConfigRegistrar::~ConfigRegistrar() {
	c_qmNew->remove(iPriority);
	if (c_qmNew->isEmpty()) {
		delete c_qmNew;
		c_qmNew = nullptr;
	}
}

ConfigWidget::ConfigWidget(Settings &st) : s(st) {
}

QIcon ConfigWidget::icon() const {
	return qApp->windowIcon();
}

void ConfigWidget::accept() const {
}

void ConfigWidget::loadSlider(QSlider *slider, int v) {
	if (v != slider->value()) {
		slider->setValue(v);
	} else {
		connect(this, SIGNAL(intSignal(int)), slider, SIGNAL(valueChanged(int)));
		emit intSignal(v);
		disconnect(SIGNAL(intSignal(int)));
	}
}

void ConfigWidget::loadCheckBox(QAbstractButton *c, bool v) {
	if (v != c->isChecked()) {
		c->setChecked(v);
	} else {
		connect(this, SIGNAL(intSignal(int)), c, SIGNAL(stateChanged(int)));
		emit intSignal(v ? 1 : 0);
		disconnect(SIGNAL(intSignal(int)));
	}
}

void ConfigWidget::loadComboBox(QComboBox *c, int v) {
	if (c->currentIndex() != v) {
		c->setCurrentIndex(v);
	} else {
		connect(this, SIGNAL(intSignal(int)), c, SIGNAL(currentIndexChanged(int)));
		emit intSignal(v);
		disconnect(SIGNAL(intSignal(int)));
	}
}

void ConfigWidget::setSections(const QList< Section > &sections) {
	auto *column = qobject_cast< QVBoxLayout * >(layout());
	Q_ASSERT(column);
	auto *tabs = new QTabBar(this);
	tabs->setObjectName(QStringLiteral("settingsTabs"));
	tabs->setDrawBase(false);
	tabs->setExpanding(false);
	column->insertWidget(0, tabs);
	column->setSpacing(14);

	// Keep the original widgets and signal connections. Only the visible groups
	// contribute to the scroll area's minimum size.
	for (const Section &section : sections) {
		const int index = tabs->addTab(section.title);
		for (QWidget *group : section.groups) {
			if (!group)
				continue;
			column->removeWidget(group);
			column->addWidget(group);
			group->setVisible(index == 0);
			connect(tabs, &QTabBar::currentChanged, group,
					[group, index](int current) { group->setVisible(index == current); });
		}
	}
	column->addStretch();
}
