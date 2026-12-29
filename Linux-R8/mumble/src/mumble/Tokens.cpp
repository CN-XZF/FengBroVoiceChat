// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "Tokens.h"
#include "FengWindow.h"

#include "Database.h"
#include "ServerHandler.h"
#include "Global.h"

#include <QPushButton>

Tokens::Tokens(QWidget *p) : QDialog(p) {
	setupUi(this);
	setWindowTitle(tr("访问令牌"));
	qbbButtons->button(QDialogButtonBox::Ok)->setText(tr("保存"));
	qbbButtons->button(QDialogButtonBox::Cancel)->setText(tr("取消"));
	FengWindow::decorate(this);
	resize(450, 380);

	qbaDigest          = Global::get().sh->qbaDigest;
	QStringList tokens = Global::get().db->getTokens(qbaDigest);
	tokens.sort();
	for (const QString &qs : tokens) {
		QListWidgetItem *qlwi = new QListWidgetItem(qs);
		qlwi->setFlags(qlwi->flags() | Qt::ItemIsEditable);
		qlwTokens->addItem(qlwi);
	}
}

void Tokens::accept() {
	QStringList qsl;

	QList< QListWidgetItem * > items = qlwTokens->findItems(QString(), Qt::MatchStartsWith);
	for (QListWidgetItem *qlwi : items) {
		const QString &text = qlwi->text().trimmed();
		if (!text.isEmpty())
			qsl << text;
	}
	Global::get().db->setTokens(qbaDigest, qsl);
	Global::get().sh->setTokens(qsl);
	QDialog::accept();
}

void Tokens::on_qpbAdd_clicked() {
	QListWidgetItem *qlwi = new QListWidgetItem(tr("Empty Token"));
	qlwi->setFlags(qlwi->flags() | Qt::ItemIsEditable);

	qlwTokens->addItem(qlwi);
	qlwTokens->editItem(qlwi);
}

void Tokens::on_qpbRemove_clicked() {
	for (QListWidgetItem *qlwi : qlwTokens->selectedItems())
		delete qlwi;
}
