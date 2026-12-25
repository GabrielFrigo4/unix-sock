#include "auth.h"
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { SECRET_LEN = 32 };
enum { HASH_LEN = 32 };
enum { SALT_LEN = 16 };
enum { PBKDF2_ITERATIONS = 100000 };
enum { MAX_FUTURE_SKEW_SECS = 60 };

static unsigned char g_hmac_secret[SECRET_LEN];
static unsigned char g_pass_salt[SALT_LEN];
static unsigned char g_admin_pass_hash[HASH_LEN];
static char g_admin_user[AUTH_MAX_CREDENTIAL];
static bool g_initialized = false;

static int hex_digit_value(char c)
{
	if (c >= '0' && c <= '9')
	{
		return c - '0';
	}
	if (c >= 'a' && c <= 'f')
	{
		return 10 + (c - 'a');
	}
	if (c >= 'A' && c <= 'F')
	{
		return 10 + (c - 'A');
	}
	return -1;
}

static void bytes_to_hex(const unsigned char *bytes, size_t len, char *out)
{
	static const char HEX[] = "0123456789abcdef";
	for (size_t i = 0; i < len; i++)
	{
		out[i * 2] = HEX[(bytes[i] >> 4) & 0x0F];
		out[i * 2 + 1] = HEX[bytes[i] & 0x0F];
	}
	out[len * 2] = '\0';
}

static bool hex_to_bytes(const char *hex, unsigned char *out, size_t expected_bytes)
{
	if (strlen(hex) != expected_bytes * 2)
	{
		return false;
	}
	for (size_t i = 0; i < expected_bytes; i++)
	{
		const int hi = hex_digit_value(hex[i * 2]);
		const int lo = hex_digit_value(hex[i * 2 + 1]);
		if (hi < 0 || lo < 0)
		{
			return false;
		}
		out[i] = (unsigned char)((hi << 4) | lo);
	}
	return true;
}

static bool parse_hex_u64(const char *hex, size_t hex_len, uint64_t *out)
{
	uint64_t val = 0;
	for (size_t i = 0; i < hex_len; i++)
	{
		const int d = hex_digit_value(hex[i]);
		if (d < 0)
		{
			return false;
		}
		val = (val << 4) | (uint64_t)d;
	}
	*out = val;
	return true;
}

static bool derive_password_hash(const char *password, unsigned char out_hash[HASH_LEN])
{
	return PKCS5_PBKDF2_HMAC(
	           password,
	           (int)strlen(password),
	           g_pass_salt,
	           (int)SALT_LEN,
	           PBKDF2_ITERATIONS,
	           EVP_sha256(),
	           (int)HASH_LEN,
	           out_hash
	       ) == 1;
}

static bool compute_hmac(const char *payload, size_t payload_len, unsigned char out[HASH_LEN])
{
	unsigned int mac_len = 0;
	unsigned char *res = HMAC(
	    EVP_sha256(),
	    g_hmac_secret,
	    (int)SECRET_LEN,
	    (const unsigned char *)payload,
	    payload_len,
	    out,
	    &mac_len
	);
	return res != nullptr && mac_len == HASH_LEN;
}

bool auth_init(void)
{
	g_initialized = false;

	const char *env_user = getenv("ADMIN_USER");
	const char *env_pass = getenv("ADMIN_PASS");
	const char *allow_default = getenv("ALLOW_DEFAULT_ADMIN");

	if (env_user == nullptr || env_user[0] == '\0' || env_pass == nullptr || env_pass[0] == '\0')
	{
		if (allow_default != nullptr && strcmp(allow_default, "1") == 0)
		{
			env_user = "admin";
			env_pass = "admin";
		}
		else
		{
			fprintf(stderr, "ERRO: Defina ADMIN_USER e ADMIN_PASS antes de iniciar o servidor.\n");
			return false;
		}
	}

	if (strlen(env_user) >= AUTH_MAX_CREDENTIAL || strlen(env_pass) >= AUTH_MAX_CREDENTIAL)
	{
		fprintf(stderr, "ERRO: Credenciais excedem o limite máximo de %zu caracteres.\n", (size_t)(AUTH_MAX_CREDENTIAL - 1));
		return false;
	}

	if (RAND_bytes(g_hmac_secret, (int)SECRET_LEN) != 1 || RAND_bytes(g_pass_salt, (int)SALT_LEN) != 1)
	{
		fprintf(stderr, "ERRO: Falha ao gerar entropia criptográfica.\n");
		return false;
	}

	snprintf(g_admin_user, sizeof(g_admin_user), "%s", env_user);
	if (!derive_password_hash(env_pass, g_admin_pass_hash))
	{
		fprintf(stderr, "ERRO: Falha ao derivar hash de senha.\n");
		return false;
	}

	g_initialized = true;
	return true;
}

bool auth_login(const char *username, const char *password, char *out_token, size_t token_size)
{
	if (!g_initialized || username == nullptr || password == nullptr || out_token == nullptr ||
	    token_size < AUTH_TOKEN_SIZE)
	{
		return false;
	}

	const size_t ulen = strlen(username);
	const size_t expected_ulen = strlen(g_admin_user);
	const bool user_ok = (ulen == expected_ulen) &&
	                     (CRYPTO_memcmp(username, g_admin_user, expected_ulen) == 0);

	unsigned char candidate_hash[HASH_LEN];
	if (!derive_password_hash(password, candidate_hash))
	{
		return false;
	}
	const bool pass_ok = CRYPTO_memcmp(candidate_hash, g_admin_pass_hash, HASH_LEN) == 0;
	OPENSSL_cleanse(candidate_hash, sizeof(candidate_hash));

	if (!user_ok || !pass_ok)
	{
		return false;
	}

	const time_t now = time(nullptr);
	if (now < 0)
	{
		return false;
	}

	char ts_hex[17];
	snprintf(ts_hex, sizeof(ts_hex), "%016llx", (unsigned long long)(uint64_t)now);

	unsigned char mac[HASH_LEN];
	if (!compute_hmac(ts_hex, 16, mac))
	{
		return false;
	}

	char mac_hex[HASH_LEN * 2 + 1];
	bytes_to_hex(mac, HASH_LEN, mac_hex);
	snprintf(out_token, token_size, "%s.%s", ts_hex, mac_hex);
	return true;
}

bool auth_validate_token(const char *token)
{
	if (!g_initialized || token == nullptr || strlen(token) != (16 + 1 + HASH_LEN * 2))
	{
		return false;
	}
	if (token[16] != '.')
	{
		return false;
	}

	uint64_t ts_val = 0;
	if (!parse_hex_u64(token, 16, &ts_val))
	{
		return false;
	}

	unsigned char provided_mac[HASH_LEN];
	if (!hex_to_bytes(token + 17, provided_mac, HASH_LEN))
	{
		return false;
	}

	unsigned char expected_mac[HASH_LEN];
	if (!compute_hmac(token, 16, expected_mac))
	{
		return false;
	}

	if (CRYPTO_memcmp(provided_mac, expected_mac, HASH_LEN) != 0)
	{
		return false;
	}

	const time_t now_signed = time(nullptr);
	if (now_signed < 0)
	{
		return false;
	}
	const uint64_t now = (uint64_t)now_signed;
	if (ts_val > now + MAX_FUTURE_SKEW_SECS)
	{
		return false;
	}
	if (now > ts_val && (now - ts_val) > AUTH_TOKEN_TTL_SECS)
	{
		return false;
	}
	return true;
}
