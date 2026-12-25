#ifndef AUTH_H
#define AUTH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { AUTH_TOKEN_SIZE = 82 };
enum { AUTH_MAX_CREDENTIAL = 64 };
enum { AUTH_TOKEN_TTL_SECS = 3600 };

[[nodiscard]] bool auth_init(void);

[[nodiscard]] bool auth_login(
    const char *username, const char *password, char *out_token, size_t token_size
);

[[nodiscard]] bool auth_validate_token(const char *token);

#endif
