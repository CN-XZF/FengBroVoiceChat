#pragma once
#include "Global.h"
#include "Themes.h"
#include <QWidget>

namespace FengStyle {
inline bool dark() {
	const auto mode = Global::get().s.styleType;
	return mode == StyleType::Dark || (mode == StyleType::Auto && Themes::detectSystemDarkTheme());
}

inline void refresh(QWidget *window) {
	const auto base = window->property("fengLight").toString();
	if (base.isEmpty())
		return;
	const auto css = dark() ? base + window->property("fengDark").toString() : base;
	if (window->styleSheet() != css)
		window->setStyleSheet(css);
	window->update();
}

inline void bind(QWidget *window, const QString &base, const QString &darkOverrides) {
	window->setProperty("fengLight", base);
	window->setProperty("fengDark", darkOverrides);
	refresh(window);
}
}
