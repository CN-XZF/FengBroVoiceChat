#include "LoginPolicy.h"
#include <cassert>
#include <cstdio>
int main() {
	using namespace LoginPolicy;
	assert(!useCertificate("", "1", "", false));
	assert(!useCertificate("admin78", "1", "", false));
	assert(!useCertificate("admin78", "admin78", "password", false));
	assert(!useCertificate("admin78", "admin78", "", true));
	assert(useCertificate("admin78", "admin78", "", false));
	assert(!acceptIdentity("1", "admin78", true, false, false));
	assert(!acceptIdentity("1", "admin78", true, false, true));
	assert(!acceptIdentity("1", "admin78", true, true, false));
	assert(!acceptIdentity("admin78", "admin78", true, false, false));
	assert(acceptIdentity("1", "1", false, false, false));
	assert(acceptIdentity("admin78", "Admin78", true, true, false));
	assert(acceptIdentity("admin78", "admin78", true, false, true));
	assert(!canAutoLogin(true, false, "password"));
	assert(!canAutoLogin(true, true, ""));
	assert(!canAutoLogin(false, true, "password"));
	assert(canAutoLogin(true, true, "password"));
	puts("16 login policy checks passed");
}
