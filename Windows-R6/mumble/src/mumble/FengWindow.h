// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once

class QMainWindow;
class QWidget;
class QString;

namespace FengWindow {
void watchCorners(QWidget *window);
bool askMicrophone(bool (*openSettings)());
void installMainBar(QMainWindow *window);
void decorate(QWidget *window, bool keepStyle = false);

enum class ExitChoice { Cancel, Minimize, Quit };
ExitChoice confirmExit(QWidget *parent, bool &remember);
bool confirmRegistration(QWidget *parent, const QString &username, const QString &server);
} // namespace FengWindow
