// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "widgets/FailedConnectionDialog.h"
#include "Database.h"
#include "FengWindow.h"
#include "LoginVault.h"
#include "MainWindow.h"
#include "Net.h"
#include "ServerHandler.h"
#include <QCheckBox>
#include "Global.h"

#include <QAction>
#include <QFont>
#include <QLineEdit>
#include <QObject>
#include <QPushButton>

FailedConnectionDialog::FailedConnectionDialog(ConnectDetails details, ConnectionFailType type, QWidget *parent)
	: QDialog(parent), m_details(std::move(details)) {
	setupUi(this);
	setWindowTitle(tr("连接失败"));
	reconnectButton->setProperty("primary", true);
	reconnectButton->setText(tr("重新连接"));
	cancelButton->setText(tr("取消"));
	invalidUsernameMsg->setText(tr("这个用户名不符合服务器要求，请换个名字。"));
	usernameAlreadyUsedMsg->setText(tr("这个用户名已被使用，请换个名字。"));
	usernameAlreadyUsedMsg->setWordWrap(true);
	FengWindow::decorate(this);

	invalidUserNameInput->setText(m_details.username);
	usedUsernameInput->setText(m_details.username);

	userPasswordInput->setText(m_details.password);
	serverPasswordInput->setText(m_details.password);

	setAttribute(Qt::WA_DeleteOnClose);
	setWindowModality(Qt::WindowModal);
	bool secret =
		type == ConnectionFailType::AuthenticationFailure || type == ConnectionFailType::InvalidServerPassword;
	auto *automatic = new QCheckBox(tr("自动登录"), this);
	automatic->setObjectName(QStringLiteral("autoLogin"));
	bool direct  = m_details.host == QStringLiteral("localhost") && m_details.port == DEFAULT_MUMBLE_PORT;
	auto handler = Global::get().sh;
	bool edited  = handler && !handler->property("fengLoginTarget").toString().isEmpty();
	automatic->setChecked(edited ? handler->property("fengAutomatic").toBool() : Global::get().s.bAutoConnect);
	automatic->setVisible(direct && secret);
	savePasswordLayout->insertWidget(1, automatic);
	qcbSavePassword->setText(tr("记住密码"));
	qcbSavePassword->setChecked(edited && handler->property("fengRemember").toBool());
	qcbSavePassword->setVisible(secret && direct);
#if !defined(Q_OS_WIN) && !defined(Q_OS_LINUX)
	qcbSavePassword->hide();
#endif
	qlSavePasswordNotice->hide();
	if (direct && edited) {
		Global::get().s.bAutoConnect = false;
		if (secret) {
			auto target = LoginVault::key(m_details.host, m_details.port, m_details.username);
			if (!m_details.password.isEmpty() && LoginVault::read(target) == m_details.password)
				LoginVault::store(target, m_details.username, {});
		}
	}
	connectSignals();
	const auto updateLogin = [this, automatic, secret] {
		const bool allowed = secret && !qcbSavePassword->isHidden() && qcbSavePassword->isChecked()
							 && !m_details.password.isEmpty();
		automatic->setEnabled(allowed);
		if (!allowed)
			automatic->setChecked(false);
	};
	connect(qcbSavePassword, &QCheckBox::toggled, this, updateLogin);
	connect(userPasswordInput, &QLineEdit::textChanged, this, updateLogin);
	connect(serverPasswordInput, &QLineEdit::textChanged, this, updateLogin);
	updateLogin();
	auto clearIdentity = [this, automatic] {
		m_details.password.clear();
		userPasswordInput->clear();
		serverPasswordInput->clear();
		qcbSavePassword->setChecked(false);
		automatic->setChecked(false);
	};
	connect(usedUsernameInput, &QLineEdit::textChanged, this, clearIdentity);
	connect(invalidUserNameInput, &QLineEdit::textChanged, this, clearIdentity);
	authenticationFailedMsg->setText(tr("这个用户名已注册，请输入对应账号的密码。"));
	wrongPasswordMsg->setText(tr("密码未通过验证，请重新输入。"));
	wrongCertificateMsg->setText(tr("如需证书登录，请返回登录页，勾选“本机证书”并填写绑定的用户名。"));

	switch (type) {
		case ConnectionFailType::AuthenticationFailure:
			pageStack->setCurrentWidget(authenticationFailed);
			wrongPasswordMsg->setVisible(!m_details.password.isEmpty());
			wrongCertificateMsg->setVisible(m_details.password.isEmpty());
			break;
		case ConnectionFailType::InvalidServerPassword:
			pageStack->setCurrentWidget(wrongServerPassword);
			break;
		case ConnectionFailType::InvalidUsername:
			pageStack->setCurrentWidget(invalidUsername);
			usernameAlreadyUsedMsg->setVisible(false);
			break;
		case ConnectionFailType::UsernameAlreadyInUse:
			pageStack->setCurrentWidget(invalidUsername);
			invalidUsernameMsg->setVisible(false);
			break;
	}
	// Inactive password pages should not leave an empty panel under the username.
	for (int i = pageStack->count() - 1; i >= 0; --i) {
		if (i != pageStack->currentIndex())
			pageStack->removeWidget(pageStack->widget(i));
	}
	setMinimumWidth(420);
	adjustSize();
}

void FailedConnectionDialog::connectSignals() {
	QObject::connect(reconnectButton, &QPushButton::clicked, this, &FailedConnectionDialog::initiateReconnect);

	auto validate = [this](const QString &name) {
		reconnectButton->setEnabled(!name.trimmed().isEmpty());
	};
	connect(invalidUserNameInput, &QLineEdit::textChanged, this, validate);
	connect(usedUsernameInput, &QLineEdit::textChanged, this, validate);
	validate(m_details.username);
	QObject::connect(cancelButton, &QPushButton::clicked, this, &QDialog::close);

	// auth failure page
	QObject::connect(usedUsernameInput, &QLineEdit::textChanged,
					 [this](QString name) { m_details.username = std::move(name); });
	QObject::connect(userPasswordInput, &QLineEdit::textChanged,
					 [this](QString pw) { m_details.password = std::move(pw); });
	QObject::connect(changeCertButton, &QPushButton::clicked, Global::get().mw->qaConfigCert, &QAction::triggered);

	// invalid server password page
	QObject::connect(serverPasswordInput, &QLineEdit::textChanged,
					 [this](QString pw) { m_details.password = std::move(pw); });

	// invalid username page
	QObject::connect(invalidUserNameInput, &QLineEdit::textChanged,
					 [this](QString name) { m_details.username = std::move(name); });
}

void FailedConnectionDialog::initiateReconnect() {
	m_details.username = m_details.username.trimmed();
	if (m_details.username.isEmpty() || !Global::get().sh || Global::get().sh->isRunning())
		return;

	if (m_details.host == QStringLiteral("localhost") && m_details.port == DEFAULT_MUMBLE_PORT)
		LoginVault::stage(Global::get().sh.get(), LoginVault::key(m_details.host, m_details.port, m_details.username),
						  !qcbSavePassword->isHidden() && qcbSavePassword->isChecked(),
						  findChild< QCheckBox * >(QStringLiteral("autoLogin"))->isChecked());
	Global::get().sh->setConnectionInfo(m_details.host, m_details.port, m_details.username, m_details.password);

	// Reuse logic implemented for automatic reconnect attempts to actually perform the connection
	Global::get().mw->on_Reconnect_timeout();
	accept();
}
