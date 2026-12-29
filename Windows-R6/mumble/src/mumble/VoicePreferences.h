#pragma once
#include "Global.h"
#include <QSettings>
#include <QDesktopServices>
#include <QUrl>
#include <atomic>

namespace VoicePreferences {
inline std::atomic_bool captureEnabled{ false };
inline std::atomic_bool accessDenied{ false };
inline QString storePath() {
	return Global::get().qdBasePath.filePath(QStringLiteral("voice-options.ini"));
}
inline void setCapture(bool enable) {
	captureEnabled = enable;
	QSettings prefs(storePath(), QSettings::IniFormat);
	prefs.setValue(QStringLiteral("audio/capture"), enable);
}
inline bool openWindowsPrivacy() {
	return QDesktopServices::openUrl(QUrl(QStringLiteral("ms-settings:privacy-microphone")));
}
} // namespace VoicePreferences
