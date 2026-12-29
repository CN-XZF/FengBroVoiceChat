#pragma once
#include <QCryptographicHash>
#include <QObject>
#include <QString>
#include <QVariant>
#ifdef Q_OS_WIN
#	include <windows.h>
#	include <wincred.h>
#	ifdef _MSC_VER
#		pragma comment(lib, "advapi32.lib")
#	endif
#endif

// Credentials belong to this Windows user, endpoint and exact login name.
namespace LoginVault {
#ifdef Q_OS_LINUX
QString readLinux(const QString &target);
bool storeLinux(const QString &target, const QString &password);
#endif
inline QString key(const QString &host, unsigned short port, const QString &user) {
	const QByteArray bytes = host.toLower().toUtf8() + '\0' + QByteArray::number(port) + '\0' + user.toUtf8();
	return QStringLiteral("FengBroVoiceChat/")
		   + QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}
inline QString read(const QString &target) {
#ifdef Q_OS_WIN
	PCREDENTIALW item = nullptr;
	if (CredReadW(target.toStdWString().c_str(), CRED_TYPE_GENERIC, 0, &item)) {
		QString pw =
			QString::fromUtf8(reinterpret_cast< const char * >(item->CredentialBlob), item->CredentialBlobSize);
		CredFree(item);
		return pw;
	}
#elif defined(Q_OS_LINUX)
	return readLinux(target);
#else
	Q_UNUSED(target)
#endif
	return {};
}
inline bool store(const QString &target, const QString &user, const QString &password) {
#ifdef Q_OS_WIN
	auto name = target.toStdWString();
	if (password.isEmpty())
		return CredDeleteW(name.c_str(), CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
	auto login       = user.toStdWString();
	QByteArray bytes = password.toUtf8();
	if (bytes.size() > CRED_MAX_CREDENTIAL_BLOB_SIZE)
		return false;
	CREDENTIALW item{};
	item.Type               = CRED_TYPE_GENERIC;
	item.Persist            = CRED_PERSIST_LOCAL_MACHINE;
	item.TargetName         = name.data();
	item.UserName           = login.data();
	item.CredentialBlob     = reinterpret_cast< LPBYTE >(bytes.data());
	item.CredentialBlobSize = static_cast< DWORD >(bytes.size());
	bool ok                 = CredWriteW(&item, 0) != FALSE;
	SecureZeroMemory(bytes.data(), size_t(bytes.size()));
	return ok;
#elif defined(Q_OS_LINUX)
	Q_UNUSED(user)
	return storeLinux(target, password);
#else
	Q_UNUSED(target)
	Q_UNUSED(user)
	return password.isEmpty();
#endif
}
// Defer all writes until this handler receives ServerSync.
inline void stage(QObject *handler, const QString &target, bool remember, bool automatic) {
	handler->setProperty("fengLoginTarget", target);
	handler->setProperty("fengRemember", remember);
	handler->setProperty("fengAutomatic", automatic);
}
} // namespace LoginVault
