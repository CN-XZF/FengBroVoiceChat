// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#ifndef MUMBLE_MUMBLE_LOOKCONFIG_H_
#define MUMBLE_MUMBLE_LOOKCONFIG_H_

#include <optional>

#include "ConfigDialog.h"

#include "ui_LookConfig.h"

class LookConfig : public ConfigWidget, Ui::LookConfig {
private:
	Q_OBJECT
	Q_DISABLE_COPY(LookConfig)
	std::optional< QColor > selectedBackgroundColor;

public:
	/// The unique name of this ConfigWidget
	static const QString name;
	LookConfig(Settings &st);
	virtual QString title() const Q_DECL_OVERRIDE;
	virtual const QString &getName() const Q_DECL_OVERRIDE;
	virtual QIcon icon() const Q_DECL_OVERRIDE;

public slots:
	void accept() const Q_DECL_OVERRIDE;
	void save() const Q_DECL_OVERRIDE;
	void load(const Settings &r) Q_DECL_OVERRIDE;
	void talkinguiBackgroundSet(QColor color);
	void talkinguiBackgroundCleared();
	void setStyleType(StyleType styleType) const;
	StyleType getStyleType() const;
	void on_qcbAbbreviateChannelNames_stateChanged(int state);
	void on_qcbUsersAlwaysVisible_stateChanged(int state);
	void qbBackgroundColor_clicked();
};

#endif
