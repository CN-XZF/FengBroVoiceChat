// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "AudioConfigDialog.h"
#include "MainWindow.h"
#include "VoiceLatency.h"
#include "VoiceSampleDialog.h"
#include "RoomCalibration.h"
#include "isolation/ComputeDevice.h"
#include <QThread>

#include "Accessibility.h"
#include "AudioInput.h"
#include "AudioOutput.h"
#include "AudioOutputSample.h"
#include "AudioOutputToken.h"
#include "NearFieldSpeech.h"
#include "NetworkConfig.h"
#include "Utils.h"
#include "VoicePreferences.h"
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QPushButton>
#include "Global.h"

#include <QSignalBlocker>

#include <cstdint>

const QString AudioOutputDialog::name = QLatin1String("AudioOutputWidget");
const QString AudioInputDialog::name  = QLatin1String("AudioInputWidget");


static ConfigWidget *AudioInputDialogNew(Settings &st) {
	return new AudioInputDialog(st);
}

static ConfigWidget *AudioOutputDialogNew(Settings &st) {
	return new AudioOutputDialog(st);
}

static ConfigRegistrar registrarAudioInputDialog(1000, AudioInputDialogNew);
static ConfigRegistrar registrarAudioOutputDialog(1010, AudioOutputDialogNew);

bool AudioInputDialog::eventFilter(QObject *object, QEvent *event) {
	if (object == abSpeech) {
		if (event->type() == QEvent::Show) {
			qtTick->start(20);
		} else if (event->type() == QEvent::Hide) {
			qtTick->stop();
		}
	}
	return ConfigWidget::eventFilter(object, event);
}

void AudioInputDialog::showEvent(QShowEvent *) {
	// In case the user has changed the audio output device and is now coming
	// back.
	updateEchoEnableState();
}

AudioInputDialog::AudioInputDialog(Settings &st) : ConfigWidget(st) {
	qtTick = new QTimer(this);
	qtTick->setObjectName(QLatin1String("Tick"));

	setupUi(this);
	qcbNearField->addItem(tr("自适应 · 近讲防串音 V2（低占用）"));
	qcbNearField->addItem(tr("双段校准 · 近讲防串音 V3（低占用）"));
	connect(qcbNearField, &QComboBox::currentIndexChanged, this, &AudioInputDialog::updateRoomControls);
	connect(roomMeasure, &QPushButton::clicked, this, [this] {
		if (!VoicePreferences::captureEnabled || !Global::get().ai) {
			QMessageBox::information(this, tr("双段校准"), tr("请先启用麦克风并应用输入设备设置。"));
			return;
		}
		QDialog dialog(this);
		const auto profile = RoomGate::measure(dialog, [](QDialog *window) { FengWindow::decorate(window); });
		if (profile) {
			m_roomProfile = *profile;
			updateRoomControls();
		}
	});
	connect(roomForget, &QPushButton::clicked, this, [this] {
		m_roomProfile = {};
		updateRoomControls();
	});
	updateRoomControls();
	qcbNearField->setToolTip(tr("语音激活时生效。固定档按音量开麦，停说保持最多 180 毫秒。"
								"自适应档结合背景声和近期说话音量调节门槛，停说保持最多 120 毫秒。"
								"V3 分别测量本人和邻座音量，未校准时使用 V2。自动增益上限为 18 dB。请将耳麦靠近嘴角，不能分离同时说话的人声。"));
	qcbIsolation->addItem(tr("PureVox V4  ·  环境降噪  ·  AI 占用较低"));
	qcbIsolation->addItem(tr("PureVox V4  ·  本人声纹  ·  AI 占用较低"));
#ifndef Q_OS_WIN
	qcbBackend->clear();
	qcbBackend->addItem(tr("CPU · 单线程"));
#else
	qcbBackend->setItemText(1, tr("GPU  ·  DirectML  ·  自动选择独立显存最大的设备"));
	qcbBackend->setItemData(1, -1);
	for (const auto &card : VoiceCompute::devices())
		qcbBackend->addItem(tr("GPU %1  ·  %2").arg(card.index).arg(card.name), card.index);
#endif
	auto *record = new QPushButton(tr("录制声纹"), qgbAudio);
	record->setObjectName(QStringLiteral("recordVoiceSample"));
	record->setAutoDefault(false);
	voiceSampleLayout->insertWidget(1, record);
	connect(record, &QPushButton::clicked, this, [this] {
		if (!VoicePreferences::captureEnabled || !Global::get().ai) {
			QMessageBox::information(this, tr("录制声纹"),
									 tr("请先切回常规降噪，到“设备与发言”启用麦克风并点“应用”，然后选择声纹模式。"));
			return;
		}
		auto path = recordVoiceSample(this, qcbIsolation->currentIndex());
		if (!path.isEmpty()) {
			m_reference = path;
			updateIsolation();
		}
	});
	qpbVoiceSample->setText(tr("导入 WAV"));
	qlVoiceSample->setMinimumWidth(60);
	qlVoiceSample->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	auto *probe = new QPushButton(tr("测试语音延迟"), qgbAudio);
	probe->setAutoDefault(false);
	probe->setToolTip(tr("对所选设置做一次本地测试，不采集或发送语音。测试期间会临时增加负载。"));
	voiceSampleLayout->addWidget(probe);
	connect(probe, &QPushButton::clicked, this, [this, probe] {
		auto error = validationError();
		if (!error.isEmpty()) {
			QMessageBox::warning(this, tr("语音延迟测试"), error);
			return;
		}
		int mode = qcbIsolation->currentIndex(), packet = qsFrames->value() == 1 ? 10 : 20 * (qsFrames->value() - 1),
			rate = qsQuality->value();
		bool gpu = mode && qcbBackend->currentIndex() > 0, low = qcbAllowLowDelay->isChecked();
		int adapter = qcbBackend->currentData().toInt();
		auto path   = m_reference;
		auto title = qcbIsolation->currentText().section(QStringLiteral("  ·  "), 0, 1)
					 + (mode ? (gpu ? QStringLiteral(" / DirectML") : QStringLiteral(" / CPU")) : QString());
		probe->setEnabled(false);
		probe->setText(tr("测试中…"));
		auto result = std::make_shared< QString >();
		auto *job   = QThread::create([=] { *result = testVoiceLatency(mode, path, gpu, packet, rate, low, adapter); });
		connect(
			job, &QThread::finished, probe,
			[this, probe, title, result] {
				probe->setEnabled(true);
				probe->setText(tr("测试语音延迟"));
				auto *main  = Global::get().mw;
				auto *label = main ? main->findChild< QLabel * >(QStringLiteral("networkLatency")) : nullptr;
				auto ping   = Global::get().uiSession && label ? label->text().simplified() : tr("未连接");
				QMessageBox::information(
					this, tr("语音延迟测试"),
					title + QStringLiteral("\n") + *result
						+ tr("\n\n服务器往返（最近一次）  %1\n使用本机模拟音频，预热后测 60 次。P95 表示 95% "
							 "的处理在此时间内完成。\n结果不含音频设备和对方播放缓冲，不能直接相加得出通话延迟。")
							  .arg(ping));
			},
			Qt::QueuedConnection);
		connect(job, &QThread::finished, job, &QObject::deleteLater);
		connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, job, [job] { job->wait(); });
		job->start();
	});
	connect(qcbBackend, &QComboBox::currentIndexChanged, this, [this] { updateIsolation(); });
	connect(qcbIsolation, &QComboBox::currentIndexChanged, this, [this] { updateIsolation(); });
	connect(qpbVoiceSample, &QPushButton::clicked, this, [this] {
		auto path =
			QFileDialog::getOpenFileName(this, tr("选择本人独声样本，取开头 3 秒"), QString(), tr("PCM 音频 (*.wav)"));
		if (path.isEmpty())
			return;
		auto error = Isolation::check(qcbIsolation->currentIndex(), path);
		if (!error.isEmpty()) {
			QMessageBox::warning(this, tr("人声隔离"), error);
			return;
		}
		m_reference = path;
		updateIsolation();
	});
	connect(qpbForgetSample, &QPushButton::clicked, this, [this] {
		m_reference.clear();
		qcbIsolation->setCurrentIndex(0);
		updateIsolation();
	});

	abSpeech->installEventFilter(this);
	abSpeech->setFixedHeight(10);
	setSections({ { tr("设备与发言"), { qgbInterfaces, qgbTransmission } },
				  { tr("降噪与音质"), { qgbAudio, qgbCompression } },
				  { tr("提示音与空闲"), { qgbMisc } } });
	qgbInterfaces->setTitle(tr("输入设备"));
	qliTransmit->setText(tr("发言模式"));
	qcbExclusive->setText(tr("独占设备"));
	qgbTransmission->setTitle(tr("发言方式"));
	qgbMisc->setTitle(tr("提示音与空闲行为"));
	qlAudioCue->setText(tr("发言提示音"));
	qlInputHelp->setVisible(false);
	auto *enable = new QCheckBox(tr("启用麦克风"), qgbInterfaces);
	enable->setObjectName(QStringLiteral("captureEnabled"));
	enable->setChecked(VoicePreferences::captureEnabled);
#ifdef Q_OS_WIN
	auto *privacy = new QPushButton(tr("Windows 麦克风设置"), qgbInterfaces);
	privacy->setAutoDefault(false);
#endif
	const int row = gridLayout->rowCount();
	auto *controls = new QHBoxLayout();
	controls->addWidget(enable);
	controls->addStretch();
#ifdef Q_OS_WIN
	controls->addWidget(privacy);
	connect(privacy, &QPushButton::clicked, this, [this] {
		if (!VoicePreferences::openWindowsPrivacy())
			QMessageBox::information(this, tr("麦克风设置"), tr("请打开 Windows 设置 → 隐私和安全性 → 麦克风。"));
	});

#endif
	gridLayout->addLayout(controls, row, 0, 1, 5);
	if (AudioInputRegistrar::qmNew) {
		QList< QString > keys = AudioInputRegistrar::qmNew->keys();
		for (const QString &key : keys) {
			qcbSystem->addItem(key);
		}
	}
	qcbSystem->setVisible(qcbSystem->count() > 1);
	qliSystem->setVisible(qcbSystem->count() > 1);
	qcbDevice->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

	qcbTransmit->addItem(tr("持续发言"), Settings::Continuous);
	qcbTransmit->addItem(tr("语音激活"), Settings::VAD);
	qcbTransmit->addItem(tr("按键发言"), Settings::PushToTalk);

	abSpeech->qcBelow  = QColor(116, 139, 173);
	abSpeech->qcInside = QColor(80, 148, 248);
	abSpeech->qcAbove  = QColor(47, 196, 151);
	// The high-contrast renderer looks up each pattern by its original color.
	abSpeech->qlReplacableColors = { abSpeech->qcInside, abSpeech->qcBelow, abSpeech->qcAbove, Qt::blue };

	qcbDevice->view()->setTextElideMode(Qt::ElideRight);

	on_qcbMuteCue_clicked(Global::get().s.bTxMuteCue);
	on_Tick_timeout();
	on_qcbIdleAction_currentIndexChanged(Global::get().s.iaeIdleAction);

	// Hide the slider by default
	showSpeexNoiseSuppressionSlider(false);

#ifndef USE_RNNOISE
	// Hide options related to RNNoise
	qrbNoiseSupRNNoise->setVisible(false);
	qrbNoiseSupBoth->setVisible(false);
#endif
}

QString AudioInputDialog::title() const {
	return tr("麦克风");
}

const QString &AudioInputDialog::getName() const {
	return AudioInputDialog::name;
}

QIcon AudioInputDialog::icon() const {
	return QIcon(QLatin1String("skin:exported/config_audio_input.svg"));
}

QString AudioInputDialog::validationError() const {
	return Isolation::check(qcbIsolation->currentIndex(), m_reference, qcbBackend->currentIndex() > 0);
}

void AudioInputDialog::updateRoomControls() {
	roomPanel->setVisible(qcbNearField->currentIndex() == RoomGate::mode);
	roomForget->setVisible(m_roomProfile.valid());
	roomMeasure->setText(m_roomProfile.valid() ? tr("重新校准") : tr("双段校准"));
	roomInfo->setText(m_roomProfile.valid()
		? tr("本人 %1 / 邻座 %2 dB · 门槛 %3 dB。仅语音激活生效。")
			.arg(m_roomProfile.local).arg(m_roomProfile.room).arg(qRound(m_roomProfile.open()))
		: tr("请分别测量本人和邻座，各 3 秒。未校准时使用 V2。"));
}

void AudioInputDialog::updateIsolation() {
	int mode = qcbIsolation->currentIndex();
	groupBox->setVisible(!mode);
	qlBackend->setVisible(mode != 0);
	qcbBackend->setVisible(mode != 0);
#ifndef Q_OS_WIN
	qcbBackend->setEnabled(false);
#endif
	qpbVoiceSample->setVisible(mode == 3 || mode == 5);
	findChild< QPushButton * >(QStringLiteral("recordVoiceSample"))->setVisible(mode == 3 || mode == 5);
	qlVoiceSample->setVisible(mode == 3 || mode == 5);
	qpbForgetSample->setVisible(!m_reference.isEmpty());
	qlVoiceSample->setText(m_reference.isEmpty() ? tr("未选样本") : QFileInfo(m_reference).fileName().left(24));
	qlVoiceSample->setToolTip(m_reference);
	QString msg;
	switch (mode) {
		case 1:
			msg = tr("减弱远处说话声，适合贴近耳麦。约增加 75 ms。");
			break;
		case 2:
			msg = tr("侧重保留近处人声，约增加 107 ms。");
			break;
		case 3:
			msg = tr("按声纹压低旁人声音，约增加 95 ms。");
			break;
		case 4:
			msg = tr("减弱环境噪声，无法指定说话人。约增加 30 ms。");
			break;
		case 5:
			msg = tr("用声纹保留本人声音，嘈杂时可能误压。约增加 30 ms。");
			break;
		default:
			msg = tr("常规模式不加载 AI，适合优先降低延迟。");
	}
	if (mode == 3 || mode == 5)
		msg += tr("仅本机读取前 3 秒，保存路径。");
	if (mode && qcbBackend->currentIndex() > 0)
		msg += tr("GPU 会占用显存，部分计算仍用 CPU。点击测试查看执行记录。");
	auto error = validationError();
	if (!error.isEmpty())
		msg += QStringLiteral("\n") + error;
	qlIsolationInfo->setText(msg);
}

void AudioInputDialog::load(const Settings &r) {
	groupBox->setMinimumHeight(70 + 3 * fontMetrics().height());
	// Echo choices are populated from the editable copy, including on Restore Defaults.
	s.echoOption = r.echoOption;
	if (auto *enable = findChild<QCheckBox *>(QStringLiteral("captureEnabled")))
		enable->setChecked(VoicePreferences::captureEnabled);
	QList< QString > keys;

	if (AudioInputRegistrar::qmNew)
		keys = AudioInputRegistrar::qmNew->keys();
	else
		keys.clear();

	const auto index = keys.indexOf(AudioInputRegistrar::current);
	if (index >= 0)
		loadComboBox(qcbSystem, static_cast< int >(index));

	if (qcbSystem->currentText() == QLatin1String("WASAPI")) {
		const int deviceIndex = qcbDevice->findData(r.qsWASAPIInput);
		if (deviceIndex >= 0)
			qcbDevice->setCurrentIndex(deviceIndex);
	}
	verifyMicrophonePermission();

	loadCheckBox(qcbExclusive, r.bExclusiveInput);

	qlePushClickPathOn->setText(r.qsTxAudioCueOn);
	qlePushClickPathOff->setText(r.qsTxAudioCueOff);
	qleMuteCuePath->setText(r.qsTxMuteCue);
	s.muteCueShown = r.muteCueShown;


	loadComboBox(qcbTransmit, r.atTransmit);
	loadSlider(qsTransmitHold, r.iVoiceHold);
	loadSlider(qsTransmitMin, static_cast< int >(r.fVADmin * 32767.0f + 0.5f));
	loadSlider(qsTransmitMax, static_cast< int >(r.fVADmax * 32767.0f + 0.5f));
	loadSlider(qsFrames, (r.iFramesPerPacket == 1) ? 1 : (r.iFramesPerPacket / 2 + 1));
	loadSlider(qsDoublePush, static_cast< int >(static_cast< float >(r.uiDoublePush) / 1000.f + 0.5f));
	loadSlider(qsPTTHold, static_cast< int >(r.pttHold));

	if (r.vsVAD == Settings::Amplitude)
		qrbAmplitude->setChecked(true);
	else
		qrbSNR->setChecked(true);

	loadCheckBox(qcbPushWindow, r.bShowPTTButtonWindow);
	loadCheckBox(qcbEnableCuePTT, r.audioCueEnabledPTT);
	loadCheckBox(qcbEnableCueVAD, r.audioCueEnabledVAD);
	updateAudioCueEnabled();
	loadCheckBox(qcbMuteCue, r.bTxMuteCue);
	loadSlider(qsQuality, r.iQuality);
	loadCheckBox(qcbAllowLowDelay, r.bAllowLowDelay);
	if (r.iSpeexNoiseCancelStrength != 0) {
		loadSlider(qsSpeexNoiseSupStrength, -r.iSpeexNoiseCancelStrength);
	} else {
		loadSlider(qsSpeexNoiseSupStrength, 14);
	}

	bool allowRNNoise = SAMPLE_RATE == 48000;

	if (!allowRNNoise) {
		const QString tooltip = QObject::tr("RNNoise is not available due to a sample rate mismatch.");
		qrbNoiseSupRNNoise->setEnabled(false);
		qrbNoiseSupRNNoise->setToolTip(tooltip);
		qrbNoiseSupBoth->setEnabled(false);
		qrbNoiseSupBoth->setToolTip(tooltip);
	}

	switch (r.noiseCancelMode) {
		case Settings::NoiseCancelOff:
			loadCheckBox(qrbNoiseSupDeactivated, true);
			break;
		case Settings::NoiseCancelSpeex:
			loadCheckBox(qrbNoiseSupSpeex, true);
			break;
		case Settings::NoiseCancelRNN:
#ifdef USE_RNNOISE
			if (allowRNNoise) {
				loadCheckBox(qrbNoiseSupRNNoise, true);
			} else {
				// We have to switch to speex as a fallback
				loadCheckBox(qrbNoiseSupSpeex, true);
			}
#else
			// We have to switch to speex as a fallback
			loadCheckBox(qrbNoiseSupSpeex, true);
#endif
			break;
		case Settings::NoiseCancelBoth:
#ifdef USE_RNNOISE
			if (allowRNNoise) {
				loadCheckBox(qrbNoiseSupBoth, true);
			} else {
				// We have to switch to speex as a fallback
				loadCheckBox(qrbNoiseSupSpeex, true);
			}
#else
			// We have to switch to speex as a fallback
			loadCheckBox(qrbNoiseSupSpeex, true);
#endif
			break;
	}

	loadSlider(qsAmp, 20000 - r.iMinLoudness);
	m_reference = r.qsIsolationReference;
#ifdef Q_OS_WIN
	const int selected = QSettings(VoicePreferences::storePath(), QSettings::IniFormat)
							 .value(QStringLiteral("audio/dmlIndex"), -1)
							 .toInt();
	loadComboBox(qcbBackend, r.bIsolationGpu ? qMax(1, qcbBackend->findData(selected)) : 0);
#else
	loadComboBox(qcbBackend, 0);
#endif
	loadComboBox(qcbIsolation, r.iIsolationMode >= 1 && r.iIsolationMode <= 5 ? r.iIsolationMode : 0);
	updateIsolation();
	m_roomProfile = { r.iRoomLocalDb, r.iRoomOtherDb };
	loadComboBox(qcbNearField, NearFieldSpeech::mode(r.iNearFieldMode));
	updateRoomControls();
	loadCheckBox(qcbSpeechPresence, r.bSpeechPresence);

	// Idle auto actions
	qsbIdle->setValue(static_cast< int >(r.iIdleTime) / 60);
	loadComboBox(qcbIdleAction, r.iaeIdleAction);
	loadCheckBox(qcbUndoIdleAction, r.bUndoIdleActionUponActivity);

	updateEchoEnableState();
}

void AudioInputDialog::verifyMicrophonePermission() {
	if (!AudioInputRegistrar::qmNew) {
		return;
	}

	AudioInputRegistrar *air = AudioInputRegistrar::qmNew->value(qcbSystem->currentText());
	if (air && air->isMicrophoneAccessDeniedByOS()) {
		qcbDevice->setEnabled(false);
		if (air->name == QLatin1String("CoreAudio")) {
			qlInputHelp->setVisible(true);
			qlInputHelp->setText(
				tr("Access to the microphone was denied. Please allow Mumble to use the microphone "
				   "by changing the settings in System Settings -> Privacy & Security -> Microphone."));
		} else if (air->name == QLatin1String("WASAPI")) {
			qlInputHelp->setVisible(true);
			qlInputHelp->setText(tr("Access to the microphone was denied. Please check that your operating system's "
									"microphone settings allow Mumble to use the microphone."));
		}
	} else {
		qcbDevice->setEnabled(true);
		qlInputHelp->setVisible(false);
		qlInputHelp->setText("");
	}
}

void AudioInputDialog::save() const {
	if (auto *enable = findChild<QCheckBox *>(QStringLiteral("captureEnabled")))
		VoicePreferences::setCapture(enable->isChecked());
	s.iQuality                  = qsQuality->value();
	s.bAllowLowDelay            = qcbAllowLowDelay->isChecked();
	s.iSpeexNoiseCancelStrength = (qsSpeexNoiseSupStrength->value() == 14) ? 0 : -qsSpeexNoiseSupStrength->value();

	if (qrbNoiseSupDeactivated->isChecked()) {
		s.noiseCancelMode = Settings::NoiseCancelOff;
	} else if (qrbNoiseSupBoth->isChecked()) {
		s.noiseCancelMode = Settings::NoiseCancelBoth;
	} else if (qrbNoiseSupRNNoise->isChecked()) {
		s.noiseCancelMode = Settings::NoiseCancelRNN;
	} else {
		s.noiseCancelMode = Settings::NoiseCancelSpeex;
	}

	s.iIsolationMode       = qcbIsolation->currentIndex();
	s.bIsolationGpu        = qcbBackend->currentIndex() > 0;
	if (s.bIsolationGpu)
		QSettings(VoicePreferences::storePath(), QSettings::IniFormat)
			.setValue(QStringLiteral("audio/dmlIndex"), qcbBackend->currentData());
	s.qsIsolationReference = m_reference;
	s.iNearFieldMode       = qcbNearField->currentIndex();
	s.iRoomLocalDb         = m_roomProfile.valid() ? m_roomProfile.local : 0;
	s.iRoomOtherDb         = m_roomProfile.valid() ? m_roomProfile.room : 0;
	s.bSpeechPresence  = qcbSpeechPresence->isChecked();
	s.iMinLoudness     = 18000 - qsAmp->value() + 2000;
	s.iVoiceHold       = qsTransmitHold->value();
	s.fVADmin          = static_cast< float >(qsTransmitMin->value()) / 32767.0f;
	s.fVADmax          = static_cast< float >(qsTransmitMax->value()) / 32767.0f;
	s.vsVAD            = qrbSNR->isChecked() ? Settings::SignalToNoise : Settings::Amplitude;
	s.iFramesPerPacket = qsFrames->value();
	s.iFramesPerPacket = (s.iFramesPerPacket == 1) ? 1 : ((s.iFramesPerPacket - 1) * 2);
	s.uiDoublePush     = static_cast< unsigned int >(qsDoublePush->value() * 1000);
	s.pttHold          = static_cast< quint64 >(qsPTTHold->value());
	s.atTransmit       = static_cast< Settings::AudioTransmit >(qcbTransmit->currentIndex());

	// Idle auto actions
	s.iIdleTime                   = static_cast< unsigned int >(qsbIdle->value() * 60);
	s.iaeIdleAction               = static_cast< Settings::IdleAction >(qcbIdleAction->currentIndex());
	s.bUndoIdleActionUponActivity = qcbUndoIdleAction->isChecked();

	s.bShowPTTButtonWindow = qcbPushWindow->isChecked();
	s.audioCueEnabledPTT   = qcbEnableCuePTT->isChecked();
	s.audioCueEnabledVAD   = qcbEnableCueVAD->isChecked();
	s.qsTxAudioCueOn       = qlePushClickPathOn->text();
	s.qsTxAudioCueOff      = qlePushClickPathOff->text();

	s.bTxMuteCue  = qcbMuteCue->isChecked();
	s.qsTxMuteCue = qleMuteCuePath->text();

	s.qsAudioInput    = qcbSystem->currentText();
	s.echoOption      = static_cast< EchoCancelOptionID >(qcbEcho->currentData().toInt());
	s.bExclusiveInput = qcbExclusive->isChecked();

	if (AudioInputRegistrar::qmNew) {
		AudioInputRegistrar *air = AudioInputRegistrar::qmNew->value(qcbSystem->currentText());
		int idx                  = qcbDevice->currentIndex();
		if (idx > -1) {
			air->setDeviceChoice(qcbDevice->itemData(idx), s);
		}
	}
}

void AudioInputDialog::on_qsFrames_valueChanged(int v) {
	int val = (v == 1) ? 10 : (v - 1) * 20;
	qlFrames->setText(tr("%1 ms").arg(val));
	updateBitrate();

	Mumble::Accessibility::setSliderSemanticValue(qsFrames, QString("%1 %2").arg(val).arg(tr("milliseconds")));
}

void AudioInputDialog::on_qsDoublePush_valueChanged(int v) {
	if (v == 0) {
		qlDoublePush->setText(tr("Off"));
		Mumble::Accessibility::setSliderSemanticValue(qsDoublePush, tr("Off"));
	} else {
		qlDoublePush->setText(tr("%1 ms").arg(v));
		Mumble::Accessibility::setSliderSemanticValue(qsDoublePush, QString("%1 %2").arg(v).arg(tr("milliseconds")));
	}
}

void AudioInputDialog::on_qsPTTHold_valueChanged(int v) {
	if (v == 0) {
		qlPTTHold->setText(tr("Off"));
		Mumble::Accessibility::setSliderSemanticValue(qsPTTHold, tr("Off"));
	} else {
		qlPTTHold->setText(tr("%1 ms").arg(v));
		Mumble::Accessibility::setSliderSemanticValue(qsPTTHold, QString("%1 %2").arg(v).arg(tr("milliseconds")));
	}
}

void AudioInputDialog::on_qsTransmitHold_valueChanged(int v) {
	float val = static_cast< float >(v * 10);
	val       = val / 1000.0f;
	qlTransmitHold->setText(tr("%1 s").arg(val, 0, 'f', 2));
	Mumble::Accessibility::setSliderSemanticValue(qsTransmitHold,
												  QString("%1 %2").arg(val, 0, 'f', 2).arg(tr("seconds")));
}

void AudioInputDialog::on_qsQuality_valueChanged(int v) {
	qlQuality->setText(QStringLiteral("%1 kb/s").arg(static_cast< float >(v) / 1000.0f, 0, 'f', 1));
	updateBitrate();

	Mumble::Accessibility::setSliderSemanticValue(
		qsQuality, QString("%1 %2").arg(static_cast< float >(v) / 1000.0f, 0, 'f', 1).arg(tr("kilobits per second")));
}

void AudioInputDialog::on_qsSpeexNoiseSupStrength_valueChanged(int v) {
	QPalette pal;

	if (v < 15) {
		qlSpeexNoiseSupStrength->setText(tr("Off"));
		pal.setColor(qlSpeexNoiseSupStrength->foregroundRole(), Qt::red);
		Mumble::Accessibility::setSliderSemanticValue(qsSpeexNoiseSupStrength, tr("Off"));
	} else {
		qlSpeexNoiseSupStrength->setText(tr("-%1 dB").arg(v));
		Mumble::Accessibility::setSliderSemanticValue(qsSpeexNoiseSupStrength,
													  QString("-%1 %2").arg(v).arg(tr("decibels")));
	}
	qlSpeexNoiseSupStrength->setPalette(pal);
}

void AudioInputDialog::on_qsAmp_valueChanged(int v) {
	v       = 18000 - v + 2000;
	float d = 20000.0f / static_cast< float >(v);
	qlAmp->setText(QString::fromLatin1("%1").arg(d, 0, 'f', 2));

	Mumble::Accessibility::setSliderSemanticValue(qsAmp, QString("%1").arg(d, 0, 'f', 2));
}

void AudioInputDialog::on_qsTransmitMin_valueChanged() {
	Mumble::Accessibility::setSliderSemanticValue(qsTransmitMin, Mumble::Accessibility::SliderMode::READ_PERCENT, "%");
}

void AudioInputDialog::on_qsTransmitMax_valueChanged() {
	Mumble::Accessibility::setSliderSemanticValue(qsTransmitMax, Mumble::Accessibility::SliderMode::READ_PERCENT, "%");
}

void AudioInputDialog::updateBitrate() {
	if (!qsQuality || !qsFrames || !qlBitrate)
		return;
	int q = qsQuality->value();
	int p = qsFrames->value();

	int audiorate, overhead, posrate;

	audiorate = q;

	// 50 packets, in bits, IP + UDP + Crypt + type + seq + frameheader
	overhead = 100 * 8 * (20 + 8 + 4 + 1 + 2 + p);

	// TCP is 12 more bytes than UDP
	if (NetworkConfig::TcpModeEnabled())
		overhead += 100 * 8 * 12;

	if (Global::get().s.bTransmitPosition)
		posrate = 12;
	else
		posrate = 0;

	posrate = posrate * 100 * 8;

	overhead = overhead / p;
	posrate  = posrate / p;

	int total = audiorate + overhead + posrate;

	QPalette pal;

	if (Global::get().uiSession && (total > Global::get().iMaxBandwidth)) {
		pal.setColor(qlBitrate->foregroundRole(), Qt::red);
	}

	qlBitrate->setPalette(pal);

	QString v = tr("%1 kbit/s (Audio %2, Position %4, Overhead %3)")
					.arg(total / 1000.0, 0, 'f', 1)
					.arg(audiorate / 1000.0, 0, 'f', 1)
					.arg(overhead / 1000.0, 0, 'f', 1)
					.arg(posrate / 1000.0, 0, 'f', 1);

	qlBitrate->setText(v);

	qsQuality->setMinimum(8000);

	qsQuality->setAccessibleDescription(v);
	qsFrames->setAccessibleDescription(v);
}

void AudioInputDialog::on_qcbEnableCuePTT_clicked() {
	updateAudioCueEnabled();
}

void AudioInputDialog::on_qcbEnableCueVAD_clicked() {
	updateAudioCueEnabled();
}

void AudioInputDialog::updateAudioCueEnabled() {
	bool enabled = qcbEnableCuePTT->isChecked() || qcbEnableCueVAD->isChecked();

	qpbPushClickBrowseOn->setEnabled(enabled);
	qpbPushClickBrowseOff->setEnabled(enabled);
	qpbPushClickPreview->setEnabled(enabled);
	qpbPushClickReset->setEnabled(enabled);
	qlePushClickPathOn->setEnabled(enabled);
	qlePushClickPathOff->setEnabled(enabled);
	qlPushClickOn->setEnabled(enabled);
	qlPushClickOff->setEnabled(enabled);
}

void AudioInputDialog::on_qpbPushClickBrowseOn_clicked() {
	QString defaultpath(qlePushClickPathOn->text());
	QString qsnew = AudioOutputSample::browseForSndfile(defaultpath);
	if (!qsnew.isEmpty())
		qlePushClickPathOn->setText(qsnew);
}

void AudioInputDialog::on_qpbPushClickBrowseOff_clicked() {
	QString defaultpath(qlePushClickPathOff->text());
	QString qsnew = AudioOutputSample::browseForSndfile(defaultpath);
	if (!qsnew.isEmpty())
		qlePushClickPathOff->setText(qsnew);
}

void AudioInputDialog::on_qpbPushClickPreview_clicked() {
	AudioOutputPtr ao = Global::get().ao;
	if (ao) {
		AudioOutputToken sample = ao->playSample(qlePushClickPathOn->text(), Global::get().s.cueVolume);
		if (sample) {
			sample.connect< AudioOutputSample >(&AudioOutputSample::playbackFinished, *this,
												&AudioInputDialog::continuePlayback);
		} else {
			// If we fail to playback the first play on play at least off
			ao->playSample(qlePushClickPathOff->text(), Global::get().s.cueVolume);
		}
	}
}

void AudioInputDialog::on_qcbMuteCue_clicked(bool b) {
	qleMuteCuePath->setEnabled(b);
	qpbMuteCueBrowse->setEnabled(b);
	qpbMuteCuePreview->setEnabled(b);
	s.muteCueShown = true;
}

void AudioInputDialog::on_qpbMuteCueBrowse_clicked() {
	QString defaultpath(qleMuteCuePath->text());
	QString qsnew = AudioOutputSample::browseForSndfile(defaultpath);
	if (!qsnew.isEmpty())
		qleMuteCuePath->setText(qsnew);
}


void AudioInputDialog::on_qpbMuteCuePreview_clicked() {
	AudioOutputPtr ao = Global::get().ao;
	if (ao) {
		ao->playSample(qleMuteCuePath->text(), Global::get().s.cueVolume);
	}
}

void AudioInputDialog::continuePlayback() {
	AudioOutputPtr ao = Global::get().ao;
	if (ao) {
		ao->playSample(qlePushClickPathOff->text(), Global::get().s.cueVolume);
	}
}

void AudioInputDialog::on_qpbPushClickReset_clicked() {
	qlePushClickPathOn->setText(Settings::cqsDefaultPushClickOn);
	qlePushClickPathOff->setText(Settings::cqsDefaultPushClickOff);
}

void AudioInputDialog::on_qcbTransmit_currentIndexChanged(int v) {
	qswTransmit->setVisible(v != 0);
	switch (v) {
		case 0:
			qswTransmit->setCurrentWidget(qwContinuous);
			break;
		case 1:
			qswTransmit->setCurrentWidget(qwVAD);
			break;
		case 2:
			qswTransmit->setCurrentWidget(qwPTT);
			break;
	}
}

void AudioInputDialog::on_qcbSystem_currentIndexChanged(int) {
	qcbDevice->clear();

	QList< audioDevice > choices;

	if (AudioInputRegistrar::qmNew) {
		auto air         = AudioInputRegistrar::qmNew->value(qcbSystem->currentText());
		QVariant current = air->getDeviceChoice();
		choices          = air->getDeviceChoices();

		for (int i = 0; i < choices.size(); ++i) {
			auto &choice = choices.at(i);
			qcbDevice->addItem(choice.first, choice.second);
			qcbDevice->setItemData(i, choice.first.toHtmlEscaped(), Qt::ToolTipRole);

			if (choice.second == current) {
				qcbDevice->setCurrentIndex(i);
			}
		}

		updateEchoEnableState();

		qcbExclusive->setEnabled(air->canExclusive());
	}

	qcbDevice->setEnabled(!choices.isEmpty());
	verifyMicrophonePermission();
}

void AudioInputDialog::updateEchoEnableState() {
	AudioInputRegistrar *air = AudioInputRegistrar::qmNew->value(qcbSystem->currentText());

	AudioOutputDialog *outputWidget =
		static_cast< AudioOutputDialog * >(ConfigDialog::getConfigWidget(AudioOutputDialog::name));
	QString outputInterface;
	if (outputWidget) {
		outputInterface = outputWidget->getCurrentlySelectedOutputInterfaceName();
	} else {
		// Fallback for when the outputWIdget is not (yet) available -> use the value from the current settings
		outputInterface = s.qsAudioOutput;
	}

	qcbEcho->clear();
	qcbEcho->setToolTip(QObject::tr("If enabled this tries to cancel out echo from the audio stream."));
	qcbEcho->setCurrentIndex(0);

	bool hasUsableEchoOption = false;

	qcbEcho->insertItem(0, tr("Disabled"), "disabled");
	qcbEcho->setItemData(0, tr("Disable echo cancellation."), Qt::ToolTipRole);

	int i = 0;
	for (EchoCancelOptionID echoid : air->echoOptions) {
		if (air->canEcho(echoid, outputInterface)) {
			++i;
			hasUsableEchoOption                = true;
			const EchoCancelOption &echoOption = EchoCancelOption::getOptions()[static_cast< std::size_t >(echoid)];
			qcbEcho->insertItem(i, echoOption.description, static_cast< int >(echoid));
			qcbEcho->setItemData(i, echoOption.explanation, Qt::ToolTipRole);
			if (s.echoOption == echoid) {
				qcbEcho->setCurrentIndex(i);
			}
		}
	}

	if (hasUsableEchoOption) {
		qcbEcho->setEnabled(true);
	} else {
		qcbEcho->setCurrentIndex(0);
		qcbEcho->setEnabled(false);
		qcbEcho->setToolTip(QObject::tr("Echo cancellation is not supported for the interface "
										"combination \"%1\" (in) and \"%2\" (out).")
								.arg(air->name)
								.arg(outputInterface));
	}
}

void AudioInputDialog::showSpeexNoiseSuppressionSlider(bool show) {
	qlSpeexNoiseSup->setVisible(show);
	qsSpeexNoiseSupStrength->setVisible(show);
	qlSpeexNoiseSupStrength->setVisible(show);
}

void AudioInputDialog::on_Tick_timeout() {
	AudioInputPtr ai = Global::get().ai;

	if (!ai.get() || !ai->m_preprocessor)
		return;

	abSpeech->iBelow = qsTransmitMin->value();
	abSpeech->iAbove = qsTransmitMax->value();

	const int strength = qcbNearField->currentIndex();
	const bool calibrated = strength == RoomGate::mode && m_roomProfile.valid();
	const bool adaptive = strength == NearFieldSpeech::adaptiveMode || strength == RoomGate::mode;
	const float open = calibrated ? m_roomProfile.open() : adaptive ? ai->adaptiveThreshold() : 0.f;
	if (adaptive && Global::get().s.iNearFieldMode == strength && Global::get().s.atTransmit == Settings::VAD) {
		const int db = qRound(open);
		if (qlNearField->property("gateDb").toInt() != db) {
			qlNearField->setProperty("gateDb", db);
			qlNearField->setText(tr("近讲门槛 %1 dB").arg(db));
		}
	} else if (qlNearField->property("gateDb").isValid()) {
		qlNearField->setProperty("gateDb", QVariant());
		qlNearField->setText(tr("寝室防串音"));
	}
	if (qrbAmplitude->isChecked()) {
		if (strength > 0) {
			const auto mark = [strength, adaptive, open, calibrated](bool speaking) {
				const float db = adaptive ? open - (speaking ? (calibrated ? 7.f : 6.f) : 0.f) : NearFieldSpeech::threshold(strength, speaking);
				return static_cast< int >((32767.f / 96.f) * (96.f + db));
			};
			abSpeech->iAbove = qMax(abSpeech->iAbove, mark(false));
			abSpeech->iBelow = qMax(abSpeech->iBelow, mark(true));
		}
		abSpeech->iValue = static_cast< int >((32767.f / 96.0f) * (96.0f + ai->dPeakCleanMic) + 0.5f);
	} else {
		abSpeech->iValue = static_cast< int >(ai->fSpeechProb * 32767.0f + 0.5f);
	}
	abSpeech->update();
}


void AudioInputDialog::on_qcbIdleAction_currentIndexChanged(int v) {
	const Settings::IdleAction action = static_cast< Settings::IdleAction >(v);

	const bool enabled = (action != Settings::Nothing);

	qlIdle->setEnabled(enabled);
	qlIdle2->setEnabled(enabled);
	qsbIdle->setEnabled(enabled);
	qcbUndoIdleAction->setEnabled(enabled);
}

void AudioInputDialog::on_qrbNoiseSupSpeex_toggled(bool checked) {
	showSpeexNoiseSuppressionSlider(checked);
}

void AudioInputDialog::on_qrbNoiseSupBoth_toggled(bool checked) {
	showSpeexNoiseSuppressionSlider(checked);
}

void AudioOutputDialog::enablePulseAudioAttenuationOptionsFor(const QString &outputName) {
	if (outputName == QLatin1String("PulseAudio")) {
		qcbOnlyAttenuateSameOutput->show();
		qcbAttenuateLoopbacks->show();
	} else {
		qcbOnlyAttenuateSameOutput->hide();
		qcbAttenuateLoopbacks->hide();
	}
}

AudioOutputDialog::AudioOutputDialog(Settings &st) : ConfigWidget(st) {
	setupUi(this);

	setSections({ { tr("设备与音量"), { qgbInterfaces, qgbOutput } },
				  { tr("音量衰减"), { qgbAttenuation } },
				  { tr("空间音频"), { qgbPositionalAudio } },
				  { tr("回环测试"), { qgbLoopback } } });
	qgbInterfaces->setTitle(tr("播放设备"));
	auto *overlap = new QComboBox(qgbOutput);
	overlap->setObjectName(QStringLiteral("channelOverlap"));
	overlap->addItem(tr("关闭 · 无额外计算"));
	overlap->addItem(tr("CPU · 占用低（推荐）"));
#ifdef Q_OS_WIN
	overlap->addItem(tr("GPU · DirectX 11（实验）"));
#endif
	auto *label = new QLabel(tr("同频道去重 V3"), qgbOutput);
	label->setBuddy(overlap);
	auto *hint = new QLabel(qgbOutput);
	hint->setWordWrap(true);
	const auto refresh = [hint](int mode) {
		if (mode == 2)
			hint->setText(tr("异步比对同频道重复声，不等待显卡。预计 GPU 占用低，额外使用显存，忙时回退 CPU。"));
		else if (mode == 1)
			hint->setText(tr("2–8 路语音同时播放时，压低较弱的重复声。其他人插话时保留匹配记录。预计 CPU 占用低。"));
		else
			hint->setText(tr("仅减少本机听到的重复人声，不改变麦克风发送。"));
	};
	connect(overlap, &QComboBox::currentIndexChanged, this, refresh);
	refresh(0);
	overlap->setToolTip(tr("仅影响本机播放。尝试压低晚到 200 毫秒以内的较弱重复声。占用等级为估计，GPU 不一定更快。"));
	const int row = gridLayout->rowCount();
	gridLayout->addWidget(label, row, 0);
	gridLayout->addWidget(overlap, row, 1, 1, gridLayout->columnCount() - 1);
	gridLayout->addWidget(hint, row + 1, 0, 1, gridLayout->columnCount());
	if (AudioOutputRegistrar::qmNew) {
		QList< QString > keys = AudioOutputRegistrar::qmNew->keys();
		for (const QString &key : keys) {
			qcbSystem->addItem(key);
		}
	}
	qcbSystem->setVisible(qcbSystem->count() > 1);
	qliSystem->setVisible(qcbSystem->count() > 1);
	qcbDevice->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

	qcbLoopback->addItem(tr("None"), Settings::None);
	qcbLoopback->addItem(tr("Local"), Settings::Local);
	qcbLoopback->addItem(tr("Server"), Settings::Server);

	qcbDevice->view()->setTextElideMode(Qt::ElideRight);

	// Distance in cm
	qsMinDistance->setRange(0, 200);
	// Distance in m
	qsbMinimumDistance->setRange(0.0, 1000.0);
	// Distance in cm
	qsMaxDistance->setRange(10, 2000);
	// Distance in m
	qsbMaximumDistance->setRange(1.0, 10000.0);
	qsMinimumVolume->setRange(0, 100);
	qsbMinimumVolume->setRange(qsMinimumVolume->minimum(), qsMinimumVolume->maximum());
	qsBloom->setRange(0, 75);
	qsbBloom->setRange(qsBloom->minimum(), qsBloom->maximum());

	QString minDistanceTooltip = tr("Distance at which audio volume from another player starts decreasing");
	QString maxDistanceTooltip = tr("Distance at which a player's audio volume has reached its minimum value");
	QString minVolumeTooltip =
		tr("The minimum volume a player's audio will fade out to with increasing distance. Set to 0% for it to fade "
		   "into complete silence for a realistic maximum hearing distance.");
	QString bloomTooltip = tr("If an audio source is close enough, blooming will cause the audio to be played on all "
							  "speakers more or less regardless of their position (albeit with lower volume)");

	qlMinDistance->setToolTip(minDistanceTooltip);
	qsMinDistance->setToolTip(minDistanceTooltip);
	qsbMinimumDistance->setToolTip(minDistanceTooltip);
	qlMaxDistance->setToolTip(maxDistanceTooltip);
	qsMaxDistance->setToolTip(maxDistanceTooltip);
	qsbMaximumDistance->setToolTip(maxDistanceTooltip);
	qlMinimumVolume->setToolTip(minVolumeTooltip);
	qsMinimumVolume->setToolTip(minVolumeTooltip);
	qsbMinimumVolume->setToolTip(minVolumeTooltip);
	qlBloom->setToolTip(bloomTooltip);
	qsBloom->setToolTip(bloomTooltip);
	qsbBloom->setToolTip(bloomTooltip);
}

QString AudioOutputDialog::title() const {
	return tr("扬声器");
}

const QString &AudioOutputDialog::getName() const {
	return AudioOutputDialog::name;
}

QIcon AudioOutputDialog::icon() const {
	return QIcon(QLatin1String("skin:exported/config_audio_output.svg"));
}

QString AudioOutputDialog::getCurrentlySelectedOutputInterfaceName() const {
	if (qcbSystem) {
		return qcbSystem->currentText();
	}

	return QString();
}

void AudioOutputDialog::load(const Settings &r) {
	if (auto *box = findChild< QComboBox * >(QStringLiteral("channelOverlap"))) {
		QSettings prefs(VoicePreferences::storePath(), QSettings::IniFormat);
		int mode = prefs.value(QStringLiteral("audio/channelOverlap"), false).toBool() ? 1 : 0;
		if (mode && box->count() > 2 && prefs.value(QStringLiteral("audio/channelOverlapGpu"), false).toBool())
			mode = 2;
		box->setCurrentIndex(mode);
	}
	QList< QString > keys;

	if (AudioOutputRegistrar::qmNew)
		keys = AudioOutputRegistrar::qmNew->keys();
	else
		keys.clear();

	const auto index = keys.indexOf(AudioOutputRegistrar::current);
	if (index >= 0)
		loadComboBox(qcbSystem, static_cast< int >(index));

	loadCheckBox(qcbExclusive, r.bExclusiveOutput);
	loadSlider(qsDelay, r.iOutputDelay);
	loadSlider(qsVolume, static_cast< int >(r.fVolume * 100.0f + 0.5f));
	loadSlider(qsOtherVolume, static_cast< int >((1.0f - r.fOtherVolume) * 100.0f + 0.5f));
	loadSlider(qsListenerAttenuation, static_cast< int >((1.0f - r.listenerAttenuationFactor) * 100.0f + 0.5f));
	loadCheckBox(qcbAttenuateOthersOnTalk, r.bAttenuateOthersOnTalk);
	loadCheckBox(qcbAttenuateOthers, r.bAttenuateOthers);
	loadCheckBox(qcbAttenuateUsersOnPrioritySpeak, r.bAttenuateUsersOnPrioritySpeak);
	loadCheckBox(qcbOnlyAttenuateSameOutput, r.bOnlyAttenuateSameOutput);
	loadCheckBox(qcbAttenuateLoopbacks, r.bAttenuateLoopbacks);

	if (r.alwaysAttenuateListeners) {
		qrbAttenuateListenerAlways->setChecked(true);
	} else {
		qrbAttenuateListenerWhileTalk->setChecked(true);
	}

	const bool attenuationActive = r.bAttenuateOthers || r.bAttenuateOthersOnTalk;
	qcbOnlyAttenuateSameOutput->setEnabled(attenuationActive);
	qcbAttenuateLoopbacks->setEnabled(attenuationActive && r.bOnlyAttenuateSameOutput);

	enablePulseAudioAttenuationOptionsFor(AudioOutputRegistrar::current);

	loadSlider(qsJitter, r.iJitterBufferSize);
	loadComboBox(qcbLoopback, r.lmLoopMode);
	loadSlider(qsPacketDelay, static_cast< int >(r.dMaxPacketDelay));
	loadSlider(qsPacketLoss, static_cast< int >(r.dPacketLoss * 100.0f + 0.5f));
	qsbMinimumDistance->setValue(r.fAudioMinDistance);
	qsbMaximumDistance->setValue(r.fAudioMaxDistance);
	qsbMinimumVolume->setValue(static_cast< int >(r.fAudioMaxDistVolume * 100));
	qsbBloom->setValue(static_cast< int >(r.fAudioBloom * 100));
	loadCheckBox(qcbHeadphones, r.bPositionalHeadphone);
	loadCheckBox(qcbPositional, r.bPositionalAudio);

	qsOtherVolume->setEnabled(r.bAttenuateOthersOnTalk || r.bAttenuateOthers);
	qlOtherVolume->setEnabled(r.bAttenuateOthersOnTalk || r.bAttenuateOthers);
	qcbAttenuateLoopbacks->setEnabled(r.bOnlyAttenuateSameOutput);
}

void AudioOutputDialog::save() const {
	if (auto *box = findChild< QComboBox * >(QStringLiteral("channelOverlap"))) {
		QSettings prefs(VoicePreferences::storePath(), QSettings::IniFormat);
		prefs.setValue(QStringLiteral("audio/channelOverlap"), box->currentIndex() != 0);
		prefs.setValue(QStringLiteral("audio/channelOverlapGpu"), box->currentIndex() == 2);
	}
	s.iOutputDelay                   = qsDelay->value();
	s.fVolume                        = static_cast< float >(qsVolume->value()) / 100.0f;
	s.fOtherVolume                   = 1.0f - (static_cast< float >(qsOtherVolume->value()) / 100.0f);
	s.listenerAttenuationFactor      = 1.0f - static_cast< float >(qsListenerAttenuation->value()) / 100.0f;
	s.alwaysAttenuateListeners       = qrbAttenuateListenerAlways->isChecked();
	s.bAttenuateOthersOnTalk         = qcbAttenuateOthersOnTalk->isChecked();
	s.bAttenuateOthers               = qcbAttenuateOthers->isChecked();
	s.bOnlyAttenuateSameOutput       = qcbOnlyAttenuateSameOutput->isChecked();
	s.bAttenuateLoopbacks            = qcbAttenuateLoopbacks->isChecked();
	s.bAttenuateUsersOnPrioritySpeak = qcbAttenuateUsersOnPrioritySpeak->isChecked();
	s.iJitterBufferSize              = qsJitter->value();
	s.qsAudioOutput                  = qcbSystem->currentText();
	s.lmLoopMode                     = static_cast< Settings::LoopMode >(qcbLoopback->currentIndex());
	s.dMaxPacketDelay                = static_cast< float >(qsPacketDelay->value());
	s.dPacketLoss                    = static_cast< float >(qsPacketLoss->value()) / 100.0f;
	s.fAudioMinDistance              = static_cast< float >(qsbMinimumDistance->value());
	s.fAudioMaxDistance              = static_cast< float >(qsbMaximumDistance->value());
	s.fAudioMaxDistVolume            = static_cast< float >(qsbMinimumVolume->value()) / 100.0f;
	s.fAudioBloom                    = static_cast< float >(qsbBloom->value()) / 100.0f;
	s.bPositionalAudio               = qcbPositional->isChecked();
	s.bPositionalHeadphone           = qcbHeadphones->isChecked();
	s.bExclusiveOutput               = qcbExclusive->isChecked();


	if (AudioOutputRegistrar::qmNew) {
		AudioOutputRegistrar *aor = AudioOutputRegistrar::qmNew->value(qcbSystem->currentText());
		int idx                   = qcbDevice->currentIndex();
		if (idx > -1) {
			aor->setDeviceChoice(qcbDevice->itemData(idx), s);
		}
	}
}

void AudioOutputDialog::on_qcbSystem_currentIndexChanged(int) {
	qcbDevice->clear();

	QList< audioDevice > choices;

	if (AudioOutputRegistrar::qmNew) {
		auto aor         = AudioOutputRegistrar::qmNew->value(qcbSystem->currentText());
		QVariant current = aor->getDeviceChoice();
		choices          = aor->getDeviceChoices();

		for (int i = 0; i < choices.size(); ++i) {
			auto &choice = choices.at(i);
			qcbDevice->addItem(choice.first, choice.second);
			qcbDevice->setItemData(i, choice.first.toHtmlEscaped(), Qt::ToolTipRole);

			if (choice.second == current) {
				qcbDevice->setCurrentIndex(i);
			}
		}

		bool canmute = aor->canMuteOthers();
		qsOtherVolume->setEnabled(canmute);
		qcbAttenuateOthersOnTalk->setEnabled(canmute);

		enablePulseAudioAttenuationOptionsFor(aor->name);

		qcbAttenuateOthers->setEnabled(canmute);
		qlOtherVolume->setEnabled(canmute);

		bool usesdelay = aor->usesOutputDelay();
		qsDelay->setEnabled(usesdelay);
		qlDelay->setEnabled(usesdelay);

		qcbExclusive->setEnabled(aor->canExclusive());
	}

	qcbDevice->setEnabled(!choices.isEmpty());
}

void AudioOutputDialog::on_qsJitter_valueChanged(int v) {
	qlJitter->setText(tr("%1 ms").arg(v * 10));
	Mumble::Accessibility::setSliderSemanticValue(qsJitter, QString("%1 %2").arg(v * 10).arg(tr("milliseconds")));
}

void AudioOutputDialog::on_qsVolume_valueChanged(int v) {
	QPalette pal;

	if (v > 100) {
		pal.setColor(qlVolume->foregroundRole(), Qt::red);
	}
	qlVolume->setPalette(pal);

	qlVolume->setText(tr("%1 %").arg(v));
	Mumble::Accessibility::setSliderSemanticValue(qsVolume, Mumble::Accessibility::SliderMode::READ_PERCENT, "%");
}

void AudioOutputDialog::on_qsOtherVolume_valueChanged(int v) {
	qlOtherVolume->setText(tr("%1 %").arg(v));
	Mumble::Accessibility::setSliderSemanticValue(qsOtherVolume, Mumble::Accessibility::SliderMode::READ_PERCENT, "%");
}

void AudioOutputDialog::on_qsListenerAttenuation_valueChanged(int v) {
	qlListenerAttenuation->setText(tr("%1 %").arg(v));
	Mumble::Accessibility::setSliderSemanticValue(qsListenerAttenuation,
												  Mumble::Accessibility::SliderMode::READ_PERCENT, "%");
}

void AudioOutputDialog::on_qsPacketDelay_valueChanged(int v) {
	qlPacketDelay->setText(tr("%1 ms").arg(v));
	Mumble::Accessibility::setSliderSemanticValue(qsPacketDelay, QString("%1 %2").arg(v).arg(tr("milliseconds")));
}

void AudioOutputDialog::on_qsPacketLoss_valueChanged(int v) {
	qlPacketLoss->setText(tr("%1 %").arg(v));
	Mumble::Accessibility::setSliderSemanticValue(qsPacketLoss, Mumble::Accessibility::SliderMode::READ_PERCENT, "%");
}

void AudioOutputDialog::on_qsDelay_valueChanged(int v) {
	qlDelay->setText(tr("%1 ms").arg(v * 10));
	Mumble::Accessibility::setSliderSemanticValue(qsDelay, QString("%1 %2").arg(v * 10).arg(tr("milliseconds")));
}

void AudioOutputDialog::on_qcbLoopback_currentIndexChanged(int v) {
	const bool local = v == Settings::Local;
	qliPacketDelay->setVisible(local);
	qsPacketDelay->setVisible(local);
	qlPacketDelay->setVisible(local);
	qliPacketLoss->setVisible(local);
	qsPacketLoss->setVisible(local);
	qlPacketLoss->setVisible(local);
}

void AudioOutputDialog::on_qsMinDistance_valueChanged(int value) {
	QSignalBlocker blocker(qsbMinimumDistance);
	qsbMinimumDistance->setValue(value / 10.0);

	// Ensure that max distance is always a least 1m larger than min distance
	qsbMaximumDistance->setValue(std::max(qsbMaximumDistance->value(), (value / 10.0) + 1));
}

void AudioOutputDialog::on_qsbMinimumDistance_valueChanged(double value) {
	QSignalBlocker blocker(qsMinDistance);
	qsMinDistance->setValue(static_cast< int >(value * 10));
	Mumble::Accessibility::setSliderSemanticValue(qsMinDistance, QString("%1 %2").arg(value * 10).arg(tr("meters")));

	// Ensure that max distance is always a least 1m larger than min distance
	qsMaxDistance->setValue(std::max(qsMaxDistance->value(), static_cast< int >(value * 10) + 10));
}

void AudioOutputDialog::on_qsMaxDistance_valueChanged(int value) {
	QSignalBlocker blocker(qsbMaximumDistance);
	qsbMaximumDistance->setValue(value / 10.0);

	// Ensure that min distance is always a least 1m less than max distance
	qsbMinimumDistance->setValue(std::min(qsbMinimumDistance->value(), (value / 10.0) - 1));
}
void AudioOutputDialog::on_qsbMaximumDistance_valueChanged(double value) {
	QSignalBlocker blocker(qsMaxDistance);
	qsMaxDistance->setValue(static_cast< int >(value * 10));
	Mumble::Accessibility::setSliderSemanticValue(qsMaxDistance, QString("%1 %2").arg(value * 10).arg(tr("meters")));

	// Ensure that min distance is always a least 1m less than max distance
	qsMinDistance->setValue(std::min(qsMinDistance->value(), static_cast< int >(value * 10) - 10));
}

void AudioOutputDialog::on_qsMinimumVolume_valueChanged(int value) {
	QSignalBlocker blocker(qsbMinimumVolume);
	qsbMinimumVolume->setValue(value);
	Mumble::Accessibility::setSliderSemanticValue(qsMinimumVolume, Mumble::Accessibility::SliderMode::READ_PERCENT,
												  "%");
}

void AudioOutputDialog::on_qsbMinimumVolume_valueChanged(int value) {
	QSignalBlocker blocker(qsMinimumVolume);
	qsMinimumVolume->setValue(value);
}

void AudioOutputDialog::on_qsBloom_valueChanged(int value) {
	QSignalBlocker blocker(qsbBloom);
	qsbBloom->setValue(value);
	Mumble::Accessibility::setSliderSemanticValue(qsBloom, Mumble::Accessibility::SliderMode::READ_PERCENT, "%");
}

void AudioOutputDialog::on_qsbBloom_valueChanged(int value) {
	QSignalBlocker blocker(qsBloom);
	qsBloom->setValue(value);
}

void AudioOutputDialog::on_qcbAttenuateOthersOnTalk_clicked(bool checked) {
	bool b = qcbAttenuateOthers->isChecked() || checked;
	qsOtherVolume->setEnabled(b);
	qlOtherVolume->setEnabled(b);

	qcbOnlyAttenuateSameOutput->setEnabled(b);
	qcbAttenuateLoopbacks->setEnabled(b && qcbOnlyAttenuateSameOutput->isChecked());
}

void AudioOutputDialog::on_qcbAttenuateOthers_clicked(bool checked) {
	bool b = qcbAttenuateOthersOnTalk->isChecked() || checked;
	qsOtherVolume->setEnabled(b);
	qlOtherVolume->setEnabled(b);

	qcbOnlyAttenuateSameOutput->setEnabled(b);
	qcbAttenuateLoopbacks->setEnabled(b && qcbOnlyAttenuateSameOutput->isChecked());
}

void AudioOutputDialog::on_qcbOnlyAttenuateSameOutput_clicked(bool checked) {
	qcbAttenuateLoopbacks->setEnabled(checked);
}
