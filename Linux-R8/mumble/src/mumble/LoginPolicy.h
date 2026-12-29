#pragma once
#include <QString>

namespace LoginPolicy {
// Empty by default, including links and new handlers. A certificate is never
// selected implicitly by the absence of a password.
inline bool useCertificate(const QString &explicitName, const QString &requested, const QString &password,
                           bool suppressed) {
	return !suppressed && !requested.isEmpty() && explicitName == requested && password.isEmpty();
}
inline bool acceptIdentity(const QString &requested, const QString &actual, bool registered,
                           bool hasPassword, bool certificate) {
	// The server can canonicalize case, but may not switch accounts or
	// promote a guest to a registered identity without explicit credentials.
	return !requested.isEmpty() && requested.compare(actual, Qt::CaseInsensitive) == 0
		   && (!registered || hasPassword || certificate);
}
inline bool canAutoLogin(bool requested, bool remembered, const QString &password) {
	return requested && remembered && !password.isEmpty();
}
} // namespace LoginPolicy
