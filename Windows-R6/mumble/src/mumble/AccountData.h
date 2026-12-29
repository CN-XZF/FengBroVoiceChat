#pragma once
#include "ConfigWidget.h"
#include "LoginVault.h"
#include "MumbleImport.h"
#include "Net.h"
#include <QCheckBox>
#include <QDialog>
#include <QFileDialog>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>
#include <memory>

class AccountData final : public ConfigWidget {
	QLineEdit *location;
	QCheckBox *autoLogin;
	QCheckBox *options[MumbleImport::Count]{};
	std::unique_ptr< MumbleImport::Plan > pending;

public:
	QString title() const override { return tr("账户与数据"); }
	const QString &getName() const override {
		static const QString id = QStringLiteral("FengAccountData");
		return id;
	}
	void load(const Settings &value) override {
		auto target = LoginVault::key(QStringLiteral("localhost"), DEFAULT_MUMBLE_PORT, value.qsUsername);
		bool saved = !value.qsUsername.isEmpty() && !LoginVault::read(target).isEmpty();
		autoLogin->setEnabled(saved);
		autoLogin->setChecked(saved && value.bAutoConnect);
	}
	void save() const override { s.bAutoConnect = autoLogin->isChecked(); }
	explicit AccountData(Settings &prefs, QDialog *owner) : ConfigWidget(prefs) {
		auto *layout = new QVBoxLayout(this);
		auto *login  = new QGroupBox(tr("登录设置"));
		layout->addWidget(login);
		auto *line = new QHBoxLayout(login);
		autoLogin  = new QCheckBox(tr("启动时自动登录（需记住密码）"));
		line->addWidget(autoLogin);
		line->addStretch();
		auto *forget = new QPushButton(tr("忘记当前账号密码"));
		line->addWidget(forget);
		connect(forget, &QPushButton::clicked, this, [this] {
			const auto &prefs = Global::get().s;
			auto target       = LoginVault::key(QStringLiteral("localhost"), DEFAULT_MUMBLE_PORT, prefs.qsUsername);
			if (LoginVault::read(target).isEmpty()) {
				QMessageBox::information(this, title(), tr("当前账号没有保存密码。"));
				return;
			}
			if (QMessageBox::question(this, title(), tr("立即删除当前账号在 Windows 凭据管理器中保存的密码？"),
									  QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
				!= QMessageBox::Yes)
				return;
			if (LoginVault::store(target, prefs.qsUsername, {})) {
				autoLogin->setChecked(false);
				autoLogin->setEnabled(false);
				Global::get().s.bAutoConnect = false;
			} else
				QMessageBox::warning(this, title(), tr("无法删除凭据。"));
		});
		auto *group = new QGroupBox(tr("导入原版 Mumble 数据"));
		layout->addWidget(group);
		auto *column = new QVBoxLayout(group);
		column->setSpacing(12);
		auto *row = new QHBoxLayout;
		location  = new QLineEdit;
		location->setPlaceholderText(tr("请选择含 mumble_settings.json 或 mumble.sqlite 的目录"));
		auto *detect = new QPushButton(tr("自动检测")), *browse = new QPushButton(tr("浏览…"));
		row->addWidget(location, 1);
		row->addWidget(detect);
		row->addWidget(browse);
		column->addLayout(row);
		connect(detect, &QPushButton::clicked, this, [this] {
			auto found = MumbleImport::discover();
			if (found.isEmpty())
				QMessageBox::information(this, title(), tr("没有找到原版配置，请手动选择数据目录。"));
			else
				location->setText(found);
		});
		connect(browse, &QPushButton::clicked, this, [this] {
			QString path = QFileDialog::getExistingDirectory(this, tr("选择原版 Mumble 数据目录"), location->text());
			if (!path.isEmpty())
				location->setText(path);
		});
		auto *grid = new QGridLayout;
		QStringList labels = { tr("用户证书与注册身份"), tr("昵称"),         tr("收藏服务器"), tr("好友列表"),
							   tr("访问令牌"),           tr("基础音频参数"), tr("通用快捷键") };
		for (int i = 0; i < MumbleImport::Count; i++) {
			options[i] = new QCheckBox(labels.at(i));
			options[i]->setChecked(i < MumbleImport::Audio);
			grid->addWidget(options[i], i / 2, i % 2);
		}
		column->addLayout(grid);
		auto *note = new QLabel(tr("只读原版配置，导入前备份本机设置和数据库。保留已有收藏、好友、令牌和冲突的快捷键，"
								   "不复制服务器密码。\n选中的证书、昵称和音频参数会替换当前值。证书切换在下次连接时生"
								   "效，服务器决定注册权限。收藏导入不改变固定登录地址。"));
		note->setWordWrap(true);
		column->addWidget(note);
		auto *button = new QPushButton(tr("预览并导入"));
		button->setProperty("primary", true);
		column->addWidget(button, 0, Qt::AlignRight);
		layout->addStretch();
		for (auto *b : findChildren< QPushButton * >())
			b->setAutoDefault(false);
		connect(button, &QPushButton::clicked, this, [this, owner, labels] {
			try {
				auto plan = std::make_unique< MumbleImport::Plan >();
				QStringList selected;
				for (int i = 0; i < MumbleImport::Count; i++) {
					plan->take[i] = options[i]->isChecked();
					if (plan->take[i])
						selected << labels.at(i);
				}
				if (selected.isEmpty() || location->text().trimmed().isEmpty()) {
					QMessageBox::information(this, title(), tr("请先选择目录和导入项目。"));
					return;
				}
				plan->read(QDir(location->text().trimmed()));
				int count = 0;
				for (const auto &table : plan->tables)
					count += int(table.rows.size());
				QString info =
					tr("选中 %1\n数据库候选记录 %2 "
					   "条。将同时保存当前设置页的修改。备份可能包含私钥和令牌，请妥善保管。\n是否备份并导入？")
						.arg(selected.join(QStringLiteral("、")))
						.arg(count);
				if (QMessageBox::question(this, title(), info, QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
					!= QMessageBox::Yes)
					return;
				pending = std::move(plan);
				owner->accept();
				pending.reset();
			} catch (const std::exception &e) {
				QMessageBox::warning(this, title(), QString::fromUtf8(e.what()));
			}
		});
	}
	bool prepare() {
		if (!pending)
			return true;
		try {
			pending->commit();
			return true;
		} catch (const std::exception &e) {
			QMessageBox::warning(this, title(), QString::fromUtf8(e.what()));
			return false;
		}
	}
	void finish() {
		if (pending)
			pending->merge(s);
	}
	void summary() {
		if (pending)
			QMessageBox::information(this, title(),
									 tr("已导入 %1 项，跳过 %2 项。\n备份目录\n%3")
										 .arg(pending->added)
										 .arg(pending->skipped)
										 .arg(pending->backup));
	}
};
