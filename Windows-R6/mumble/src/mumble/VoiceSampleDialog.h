#pragma once
#include "AudioOutputToken.h"
#include "FengWindow.h"
#include "VoiceEnrollment.h"
#include "VoicePreferences.h"
#include "isolation/Isolation.h"
#include <QDialog>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSaveFile>
#include <QTemporaryFile>
#include <QTimer>
#include <QVBoxLayout>
#include "Global.h"

inline QString recordVoiceSample(QWidget *parent, int mode) {
	using namespace VoiceEnrollment;
	if (!VoicePreferences::captureEnabled || !Global::get().ai) {
		QMessageBox::information(parent, QStringLiteral("录制本人声纹"),
								 QStringLiteral("请到“设备与发言”启用麦克风，选择输入设备并点“应用”，再来录制。"));
		return {};
	}
	if (privateMode.exchange(true))
		return {};
	struct PrivacyScope {
		~PrivacyScope() {
			VoiceEnrollment::reset();
			VoiceEnrollment::privateMode = false;
		}
	} scope;
	QDialog dlg(parent);
	dlg.setWindowTitle(QStringLiteral("录制本人声纹"));
	dlg.setMinimumWidth(460);
	auto *layout = new QVBoxLayout(&dlg);
	layout->setSpacing(14);
	layout->setContentsMargins(22, 20, 22, 22);
	auto *intro = new QLabel(QStringLiteral("请独自连续朗读 3 "
											"秒，尽量靠近麦克风。\n录制使用当前已应用的麦克风，即使通话静音也会采集。\n"
											"此窗口打开期间暂停向频道发送麦克风声音。"));
	intro->setWordWrap(true);
	layout->addWidget(intro);
	auto *phrase = new QLabel(QStringLiteral("“今天的天气很好，我们一起进入语音频道。”"));
	phrase->setStyleSheet(QStringLiteral("font-weight:600;font-size:16px;padding:10px 0;"));
	layout->addWidget(phrase);
	auto *tip = new QLabel(QStringLiteral("点击开始后准备 1 秒。试听使用本地临时文件。"));
	tip->setWordWrap(true);
	layout->addWidget(tip);
	auto *bar = new QProgressBar;
	bar->setRange(0, frames);
	bar->setValue(0);
	layout->addWidget(bar);
	auto *buttons = new QHBoxLayout;
	layout->addLayout(buttons);
	auto add = [&](QString text) {
		auto *b = new QPushButton(text);
		b->setAutoDefault(false);
		buttons->addWidget(b);
		return b;
	};
	auto *start = add(QStringLiteral("开始录制")), *listen = add(QStringLiteral("试听")),
		 *save = add(QStringLiteral("保存并使用")), *cancel = add(QStringLiteral("取消"));
	save->setProperty("primary", true);
	listen->setEnabled(false);
	save->setEnabled(false);
	QTemporaryFile temp(QDir::tempPath() + QStringLiteral("/FengBro-XXXXXX.wav"));
	QTimer timer;
	QElapsedTimer clock;
	QString chosen;
	AudioOutputToken token;
	auto stop = [&] {
		auto ao = Global::get().ao;
		if (token && ao)
			ao->invalidateToken(token);
		token = {};
	};
	QObject::connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
	QObject::connect(start, &QPushButton::clicked, &dlg, [&] {
		stop();
		reset();
		start->setEnabled(false);
		listen->setEnabled(false);
		save->setEnabled(false);
		bar->setValue(0);
		tip->setText(QStringLiteral("准备好，1 秒后开始…"));
		QTimer::singleShot(1000, &dlg, [&] {
			begin();
			clock.start();
			tip->setText(QStringLiteral("正在录制，请朗读上方文字…"));
			timer.start(80);
		});
	});
	QObject::connect(&timer, &QTimer::timeout, &dlg, [&] {
		int count = progress();
		bar->setValue(count);
		if (count < frames && clock.elapsed() < 5200)
			return;
		timer.stop();
		auto data = wav();
		reset();
		start->setEnabled(true);
		start->setText(QStringLiteral("重新录制"));
		if (data.isEmpty()) {
			tip->setText(QStringLiteral("未收到完整音频，请检查麦克风和系统权限。"));
			return;
		}
		if (!temp.open() || !temp.resize(0) || !temp.seek(0) || temp.write(data) != data.size() || !temp.flush()) {
			temp.close();
			tip->setText(QStringLiteral("无法写入临时音频，请检查磁盘空间。"));
			return;
		}
		temp.close();
		if (!Isolation::check(mode, temp.fileName()).isEmpty()) {
			tip->setText(QStringLiteral("录音太轻或没有声音，请靠近麦克风重录。"));
			return;
		}
		tip->setText(QStringLiteral("录制完成，请试听确认。保存后点“应用”生效。"));
		listen->setEnabled(true);
		save->setEnabled(true);
	});
	QObject::connect(listen, &QPushButton::clicked, &dlg, [&] {
		stop();
		auto ao = Global::get().ao;
		if (ao)
			token = ao->playSample(temp.fileName(), 1.f);
		if (!token)
			tip->setText(QStringLiteral("无法试听，请检查扬声器设备。"));
	});
	QObject::connect(save, &QPushButton::clicked, &dlg, [&] {
		stop();
		QString path = QFileDialog::getSaveFileName(&dlg, QStringLiteral("仅保存到本机，请妥善保护声纹样本"),
													QStringLiteral("FengBro-Voice.wav"), QStringLiteral("WAV (*.wav)"));
		if (path.isEmpty())
			return;
		if (!path.endsWith(QStringLiteral(".wav"), Qt::CaseInsensitive)) {
			tip->setText(QStringLiteral("请使用 .wav 文件名。"));
			return;
		}
		QFile f(temp.fileName());
		QSaveFile out(path);
		if (!f.open(QIODevice::ReadOnly) || !out.open(QIODevice::WriteOnly)) {
			tip->setText(QStringLiteral("无法保存，请另选位置。"));
			return;
		}
		auto data = f.readAll();
		out.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
		if (data.size() != 44 + frames * bytes || out.write(data) != data.size() || !out.commit()) {
			tip->setText(QStringLiteral("保存失败。"));
			return;
		}
		chosen = path;
		dlg.accept();
	});
	FengWindow::decorate(&dlg);
	dlg.exec();
	timer.stop();
	stop();
	return chosen;
}
