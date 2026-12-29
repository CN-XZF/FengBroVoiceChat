#pragma once
#include "VoiceEnrollment.h"
#include <QDialog>
#include <QElapsedTimer>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <optional>

namespace RoomGate {
// Decorate only after the layout exists. Reuse the recorder's exclusive
// privacy guard so neither the network nor voice enrollment gets these frames.
inline std::optional<Profile> measure(QDialog &dlg, void (*decorate)(QDialog *) = nullptr) {
	if (VoiceEnrollment::privateMode.exchange(true))
		return {};
	struct Scope {
		~Scope() {
			VoiceEnrollment::reset();
			VoiceEnrollment::privateMode = false;
		}
	} scope;
	VoiceEnrollment::reset();
	dlg.setWindowTitle(QStringLiteral("双段校准 · 近讲防串音 V3"));
	dlg.setMinimumWidth(460);
	auto *layout = new QVBoxLayout(&dlg);
	layout->setContentsMargins(24, 24, 24, 24);
	layout->setSpacing(14);
	auto *step = new QLabel(QStringLiteral("1 / 2    测量你的声音"));
	step->setStyleSheet(QStringLiteral("font-size:17px;font-weight:600;"));
	auto *hint = new QLabel(QStringLiteral("请用平时的音量连续说话 3 秒，让邻座先保持安静。"));
	auto *privacy = new QLabel(QStringLiteral("使用已应用的麦克风。即使通话静音，点击测量后仍会采集音量。"
		"窗口打开期间暂停语音发送。仅保存两个音量值，不保存录音。更换麦克风或增益后请重新校准。"));
	hint->setWordWrap(true);
	privacy->setWordWrap(true);
	auto *progress = new QProgressBar;
	progress->setRange(0, frames);
	progress->setValue(0);
	layout->addWidget(step);
	layout->addWidget(hint);
	layout->addWidget(progress);
	layout->addWidget(privacy);
	auto *row = new QHBoxLayout;
	auto *cancel = new QPushButton(QStringLiteral("取消"));
	auto *retry = new QPushButton(QStringLiteral("重测"));
	auto *next = new QPushButton(QStringLiteral("测量本人"));
	for (auto *button : {cancel, retry, next}) {
		button->setAutoDefault(false);
		row->addWidget(button);
	}
	retry->hide();
	next->setProperty("primary", true);
	layout->addLayout(row);
	QTimer timer;
	QElapsedTimer elapsed;
	Levels local{};
	std::optional<Profile> result;
	bool second = false;
	QObject::connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
	QObject::connect(retry, &QPushButton::clicked, &dlg, [&] {
		second = false;
		result.reset();
		local.fill(0.f);
		step->setText(QStringLiteral("1 / 2    测量你的声音"));
		hint->setText(QStringLiteral("靠近麦克风，保持日常音量连续说话。"));
		progress->setValue(0);
		retry->hide();
		next->setText(QStringLiteral("测量本人"));
		next->setEnabled(true);
	});
	QObject::connect(next, &QPushButton::clicked, &timer, [&] {
		if (result) {
			dlg.accept();
			return;
		}
		next->setEnabled(false);
		retry->hide();
		progress->setValue(0);
		hint->setText(QStringLiteral("准备，1 秒后开始测量…"));
		QTimer::singleShot(1000, &timer, [&] {
			VoiceEnrollment::beginLevels();
			elapsed.start();
			hint->setText(second ? QStringLiteral("请保持安静，让邻座继续说话…") : QStringLiteral("请继续正常说话…"));
			timer.start(60);
		});
	});
	QObject::connect(&timer, &QTimer::timeout, &timer, [&] {
		const int count = VoiceEnrollment::progress();
		progress->setValue(count);
		if (count < frames && elapsed.elapsed() < 6000)
			return;
		timer.stop();
		auto values = VoiceEnrollment::takeLevels();
		retry->show();
		if (count < frames || !usable(values)) {
			hint->setText(count < frames ? QStringLiteral("未收到足够的音频帧。请检查麦克风权限和输入设备。")
				: QStringLiteral("未得到稳定的人声音量。请避免静音、爆音和敲击，连续说话后再试。"));
			return;
		}
		if (!second) {
			local = values;
			second = true;
			step->setText(QStringLiteral("2 / 2    测量邻座的声音"));
			hint->setText(QStringLiteral("请你保持安静，征得邻座同意后，让对方在平时的位置说话 3 秒。"));
			next->setText(QStringLiteral("测量邻座"));
			next->setEnabled(true);
			return;
		}
		const Profile p = calibrate(local, values);
		if (!p.valid()) {
			step->setText(QStringLiteral("未采用这次校准"));
			hint->setText(QStringLiteral("本人 %1 dB，邻座 %2 dB。两者需相差至少 6 dB，本人电平应在 −36 至 −6 dB。"
				"请将麦克风移近嘴角后重测，或取消并使用 V2。").arg(p.local).arg(p.room));
			return;
		}
		result = p;
		step->setText(QStringLiteral("校准完成    ·    开麦门槛 %1 dB").arg(qRound(p.open())));
		hint->setText(QStringLiteral("本人 %1 dB，邻座 %2 dB。返回设置后点击“应用”生效。"
			"多人同时说话仍可能串音。").arg(p.local).arg(p.room));
		next->setText(QStringLiteral("采用校准"));
		next->setEnabled(true);
	});
	if (decorate)
		decorate(&dlg);
	if (dlg.exec() == QDialog::Accepted)
		return result;
	return {};
}
}
