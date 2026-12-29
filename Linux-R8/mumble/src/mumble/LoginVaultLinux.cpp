// Linux Secret Service backend. The password never enters a process argument,
// application setting or fallback file. Attributes are scoped by LoginVault::key.
#include <libsecret/secret.h>
#include "LoginVault.h"

namespace LoginVault {
static const SecretSchema schema = [] {
	SecretSchema value{};
	value.name = "org.fengbro.VoiceChat.Login";
	value.attributes[0] = { "target", SECRET_SCHEMA_ATTRIBUTE_STRING };
	return value;
}();

QString readLinux(const QString &target) {
	GError *error = nullptr;
	auto *value = secret_password_lookup_sync(&schema, nullptr, &error, "target", target.toUtf8().constData(), nullptr);
	g_clear_error(&error);
	if (!value)
		return {};
	const auto result = QString::fromUtf8(value);
	secret_password_free(value);
	return result;
}

bool storeLinux(const QString &target, const QString &password) {
	GError *error = nullptr;
	const QByteArray id = target.toUtf8();
	bool ok = false;
	if (password.isEmpty()) {
		secret_password_clear_sync(&schema, nullptr, &error, "target", id.constData(), nullptr);
		ok = error == nullptr;
	} else {
		QByteArray bytes = password.toUtf8();
		ok = secret_password_store_sync(&schema, SECRET_COLLECTION_DEFAULT, "Feng Bro Voice Chat",
				bytes.constData(), nullptr, &error, "target", id.constData(), nullptr);
		bytes.fill(0);
	}
	g_clear_error(&error);
	return ok;
}
} // namespace LoginVault
