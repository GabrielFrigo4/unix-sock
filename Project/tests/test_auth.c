#include "auth.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void)
{
	unsetenv("ADMIN_USER");
	unsetenv("ADMIN_PASS");
	unsetenv("ALLOW_DEFAULT_ADMIN");
	assert(!auth_init());

	setenv("ADMIN_USER", "operator", 1);
	setenv("ADMIN_PASS", "s3cr3t-pass!", 1);
	assert(auth_init());

	char token[AUTH_TOKEN_SIZE];
	assert(!auth_login("operator", "wrong", token, sizeof(token)));
	assert(auth_login("operator", "s3cr3t-pass!", token, sizeof(token)));
	assert(auth_validate_token(token));

	char tampered[AUTH_TOKEN_SIZE];
	memcpy(tampered, token, sizeof(tampered));
	tampered[20] = (tampered[20] == 'a') ? 'b' : 'a';
	assert(!auth_validate_token(tampered));

	/* Malformed hex & overflow timestamp */
	assert(!auth_validate_token("ffffffffffffffff.0000000000000000000000000000000000000000000000000000000000000000"));
	assert(!auth_validate_token("000000000000000x.0000000000000000000000000000000000000000000000000000000000000000"));

	printf("test_auth: ALL PASSED\n");
	return 0;
}
