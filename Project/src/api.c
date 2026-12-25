#include "api.h"
#include "auth.h"
#include "game.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <openssl/rand.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

static const char ROUTE_ROOMS[] = "/api/rooms";
static const char ROUTE_ROOMS_SLASH[] = "/api/rooms/";
static const char ROUTE_AUTH_LOGIN[] = "/api/auth/login";
static const char ROUTE_DATA_PREFIX[] = "/api/data/";
static const char ROUTE_FILES[] = "/api/files";
static const char DATA_DIR[] = "./data";

static bool send_json(int client_socket, int status, const char *body)
{
	const http_response_t res = {
	    .status_code = status,
	    .content_type = "application/json; charset=utf-8",
	    .mode = RES_MODE_MEMORY,
	    .body = body,
	    .body_len = strlen(body),
	    .keep_alive = true,
	};
	return http_send_response(client_socket, &res);
}

static bool send_json_error(int client_socket, int status, const char *msg)
{
	char buf[512];
	size_t off = 0;
	const char prefix[] = "{\"error\":\"";
	memcpy(buf, prefix, sizeof(prefix) - 1);
	off = sizeof(prefix) - 1;
	if (!game_json_append_escaped(buf, sizeof(buf) - 4, &off, msg))
	{
		return send_json(client_socket, status, "{\"error\":\"Erro interno\"}");
	}
	buf[off++] = '"';
	buf[off++] = '}';
	buf[off] = '\0';
	return send_json(client_socket, status, buf);
}

static const char *find_body_value(const char *body, const char *key)
{
	if (body == nullptr)
	{
		return nullptr;
	}
	char pattern[64];
	const int n = snprintf(pattern, sizeof(pattern), "\"%s\"", key);
	if (n <= 0 || (size_t)n >= sizeof(pattern))
	{
		return nullptr;
	}
	const char *pos = strstr(body, pattern);
	if (pos == nullptr)
	{
		return nullptr;
	}
	pos += (size_t)n;
	while (*pos == ' ' || *pos == '\t' || *pos == '\n' || *pos == '\r')
	{
		pos++;
	}
	if (*pos != ':')
	{
		return nullptr;
	}
	pos++;
	while (*pos == ' ' || *pos == '\t' || *pos == '\n' || *pos == '\r')
	{
		pos++;
	}
	return pos;
}

static bool body_extract_string(const char *body, const char *key, char *out, size_t out_size)
{
	const char *pos = find_body_value(body, key);
	if (pos == nullptr || *pos != '"' || out == nullptr || out_size == 0)
	{
		return false;
	}
	pos++;
	size_t i = 0;
	while (*pos != '\0' && *pos != '"')
	{
		char ch = *pos++;
		if (ch == '\\')
		{
			if (*pos == '\0')
			{
				return false;
			}
			const char esc = *pos++;
			switch (esc)
			{
			case '"':
			case '\\':
			case '/':
				ch = esc;
				break;
			case 'n':
				ch = '\n';
				break;
			case 'r':
				ch = '\r';
				break;
			case 't':
				ch = '\t';
				break;
			default:
				ch = esc;
				break;
			}
		}
		if (i + 1 < out_size)
		{
			out[i++] = ch;
		}
	}
	if (*pos != '"')
	{
		return false;
	}
	out[i] = '\0';
	return true;
}

static bool body_extract_int(const char *body, const char *key, int *out)
{
	const char *pos = find_body_value(body, key);
	if (pos == nullptr)
	{
		return false;
	}
	if (!isdigit((unsigned char)*pos) && *pos != '-')
	{
		return false;
	}
	errno = 0;
	char *end = nullptr;
	const long val = strtol(pos, &end, 10);
	if (errno != 0 || end == pos)
	{
		return false;
	}
	while (*end == ' ' || *end == '\t' || *end == '\n' || *end == '\r')
	{
		end++;
	}
	if (*end != ',' && *end != '}' && *end != '\0')
	{
		return false;
	}
	*out = (int)val;
	return true;
}

static bool is_safe_filename(const char *name)
{
	if (name == nullptr || name[0] == '\0' || strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
	{
		return false;
	}
	if (name[0] == '.')
	{
		return false;
	}
	for (const unsigned char *p = (const unsigned char *)name; *p != '\0'; p++)
	{
		if (*p == '/' || *p == '\\' || *p < 0x20 || *p == 0x7F)
		{
			return false;
		}
	}
	return strlen(name) <= 128;
}

static bool generate_room_id(char out[ROOM_ID_SIZE])
{
	static const char ALPHABET[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
	enum { ALPHA_LEN = 36 };
	const unsigned char MAX_VALID = (unsigned char)(256 - (256 % ALPHA_LEN));

	size_t i = 0;
	while (i < ROOM_ID_SIZE - 1)
	{
		unsigned char b = 0;
		if (RAND_bytes(&b, 1) != 1)
		{
			return false;
		}
		if (b < MAX_VALID)
		{
			out[i++] = ALPHABET[b % ALPHA_LEN];
		}
	}
	out[ROOM_ID_SIZE - 1] = '\0';
	return true;
}

static int game_error_to_http_status(game_error_t err)
{
	switch (err)
	{
	case GAME_OK:
		return HTTP_STATUS_OK;
	case GAME_ERR_ROOM_NOT_FOUND:
		return HTTP_STATUS_NOT_FOUND;
	case GAME_ERR_ROOM_FULL:
	case GAME_ERR_CELL_OCCUPIED:
	case GAME_ERR_GAME_OVER:
	case GAME_ERR_NOT_YOUR_TURN:
		return HTTP_STATUS_CONFLICT;
	case GAME_ERR_MAX_ROOMS:
		return HTTP_STATUS_TOO_MANY;
	case GAME_ERR_INVALID_CELL:
	case GAME_ERR_INVALID_SYMBOL:
	case GAME_ERR_PARSE:
		return HTTP_STATUS_BAD_REQUEST;
	case GAME_ERR_IO:
		return HTTP_STATUS_INTERNAL_SERVER_ERROR;
	}
	return HTTP_STATUS_INTERNAL_SERVER_ERROR;
}

static bool check_admin_auth(int client_socket, const http_request_t *req)
{
	const char *auth_hdr = http_get_header(req, "Authorization");
	if (auth_hdr == nullptr || strncmp(auth_hdr, "Bearer ", 7) != 0)
	{
		send_json_error(client_socket, HTTP_STATUS_UNAUTHORIZED, "Autenticação necessária.");
		return false;
	}
	if (!auth_validate_token(auth_hdr + 7))
	{
		send_json_error(client_socket, HTTP_STATUS_UNAUTHORIZED, "Token inválido ou expirado.");
		return false;
	}
	return true;
}

static void handle_create_room(int client_socket, const http_request_t *req)
{
	char player[MAX_PLAYER_NAME] = {0};
	if (!body_extract_string(req->body, "player", player, sizeof(player)) || player[0] == '\0')
	{
		send_json_error(client_socket, HTTP_STATUS_BAD_REQUEST, "Campo 'player' obrigatório.");
		return;
	}

	char room_id[ROOM_ID_SIZE];
	if (!generate_room_id(room_id))
	{
		send_json_error(client_socket, HTTP_STATUS_INTERNAL_SERVER_ERROR, "Falha ao gerar ID da sala.");
		return;
	}

	char state_json[GAME_JSON_BUFFER];
	const game_error_t err = game_create_room(room_id, player, state_json, sizeof(state_json));
	if (err != GAME_OK)
	{
		send_json_error(client_socket, game_error_to_http_status(err), game_error_message(err));
		return;
	}

	char resp[GAME_JSON_BUFFER + 128];
	snprintf(
	    resp,
	    sizeof(resp),
	    "{\"room_id\":\"%s\",\"symbol\":\"X\",\"state\":%s}",
	    room_id,
	    state_json
	);
	send_json(client_socket, HTTP_STATUS_OK, resp);
}

static void handle_list_rooms(int client_socket)
{
	char list_json[GAME_LIST_BUFFER];
	game_list_rooms(list_json, sizeof(list_json));
	send_json(client_socket, HTTP_STATUS_OK, list_json);
}

static void handle_room_action(int client_socket, const http_request_t *req)
{
	const char *rest = req->path + strlen(ROUTE_ROOMS_SLASH);
	char room_id[ROOM_ID_SIZE] = {0};
	const char *slash = strchr(rest, '/');
	const size_t id_len = (slash != nullptr) ? (size_t)(slash - rest) : strlen(rest);

	if (id_len != ROOM_ID_SIZE - 1)
	{
		send_json_error(client_socket, HTTP_STATUS_BAD_REQUEST, "ID de sala inválido.");
		return;
	}
	memcpy(room_id, rest, ROOM_ID_SIZE - 1);
	room_id[ROOM_ID_SIZE - 1] = '\0';
	if (!game_is_valid_room_id(room_id))
	{
		send_json_error(client_socket, HTTP_STATUS_BAD_REQUEST, "ID de sala inválido.");
		return;
	}

	if (slash == nullptr)
	{
		if (req->method != HTTP_GET)
		{
			http_send_status(client_socket, HTTP_STATUS_NOT_ALLOWED, true);
			return;
		}
		char state_json[GAME_JSON_BUFFER];
		const game_error_t err = game_get_state(room_id, state_json, sizeof(state_json));
		if (err != GAME_OK)
		{
			send_json_error(client_socket, game_error_to_http_status(err), game_error_message(err));
			return;
		}
		send_json(client_socket, HTTP_STATUS_OK, state_json);
		return;
	}

	if (strcmp(slash, "/join") == 0 && req->method == HTTP_POST)
	{
		char player[MAX_PLAYER_NAME] = {0};
		if (!body_extract_string(req->body, "player", player, sizeof(player)) || player[0] == '\0')
		{
			send_json_error(client_socket, HTTP_STATUS_BAD_REQUEST, "Campo 'player' obrigatório.");
			return;
		}
		game_symbol_t sym = SYMBOL_NONE;
		char state_json[GAME_JSON_BUFFER];
		const game_error_t err = game_join_room(room_id, player, &sym, state_json, sizeof(state_json));
		if (err != GAME_OK)
		{
			send_json_error(client_socket, game_error_to_http_status(err), game_error_message(err));
			return;
		}
		char resp[GAME_JSON_BUFFER + 128];
		snprintf(
		    resp,
		    sizeof(resp),
		    "{\"room_id\":\"%s\",\"symbol\":\"%c\",\"state\":%s}",
		    room_id,
		    (sym == SYMBOL_X) ? 'X' : 'O',
		    state_json
		);
		send_json(client_socket, HTTP_STATUS_OK, resp);
		return;
	}

	if (strcmp(slash, "/move") == 0 && req->method == HTTP_POST)
	{
		char player[MAX_PLAYER_NAME] = {0};
		char sym_str[8] = {0};
		int cell = -1;
		if (!body_extract_string(req->body, "player", player, sizeof(player)) ||
		    !body_extract_string(req->body, "symbol", sym_str, sizeof(sym_str)) ||
		    !body_extract_int(req->body, "cell", &cell))
		{
			send_json_error(client_socket, HTTP_STATUS_BAD_REQUEST, "Campos 'player', 'symbol' e 'cell' obrigatórios.");
			return;
		}
		if (sym_str[1] != '\0' || (sym_str[0] != 'X' && sym_str[0] != 'O'))
		{
			send_json_error(client_socket, HTTP_STATUS_BAD_REQUEST, "Símbolo deve ser 'X' ou 'O'.");
			return;
		}
		if (cell < 0 || cell >= (int)BOARD_SIZE)
		{
			send_json_error(client_socket, HTTP_STATUS_BAD_REQUEST, game_error_message(GAME_ERR_INVALID_CELL));
			return;
		}

		const game_symbol_t sym = (sym_str[0] == 'X') ? SYMBOL_X : SYMBOL_O;
		char state_json[GAME_JSON_BUFFER];
		const game_error_t err = game_make_move(
		    room_id, player, sym, (size_t)cell, state_json, sizeof(state_json)
		);
		if (err != GAME_OK)
		{
			send_json_error(client_socket, game_error_to_http_status(err), game_error_message(err));
			return;
		}
		send_json(client_socket, HTTP_STATUS_OK, state_json);
		return;
	}

	http_send_status(client_socket, HTTP_STATUS_NOT_FOUND, true);
}

static void handle_auth_login(int client_socket, const http_request_t *req)
{
	char user[AUTH_MAX_CREDENTIAL] = {0};
	char pass[AUTH_MAX_CREDENTIAL] = {0};
	if (!body_extract_string(req->body, "username", user, sizeof(user)) ||
	    !body_extract_string(req->body, "password", pass, sizeof(pass)))
	{
		send_json_error(client_socket, HTTP_STATUS_BAD_REQUEST, "Credenciais ausentes.");
		return;
	}

	char token[AUTH_TOKEN_SIZE];
	if (!auth_login(user, pass, token, sizeof(token)))
	{
		const struct timespec delay = {.tv_sec = 0, .tv_nsec = 150000000L};
		nanosleep(&delay, nullptr);
		send_json_error(client_socket, HTTP_STATUS_UNAUTHORIZED, "Usuário ou senha inválidos.");
		return;
	}

	char resp[128];
	snprintf(resp, sizeof(resp), "{\"token\":\"%s\"}", token);
	send_json(client_socket, HTTP_STATUS_OK, resp);
}

static void handle_admin_list_files(int client_socket)
{
	(void)game_ensure_data_dir();
	DIR *dir = opendir(DATA_DIR);
	if (dir == nullptr)
	{
		send_json_error(client_socket, HTTP_STATUS_INTERNAL_SERVER_ERROR, "Falha ao abrir diretório de dados.");
		return;
	}

	char out[GAME_LIST_BUFFER];
	size_t off = 0;
	out[off++] = '[';
	size_t count = 0;

	const struct dirent *ent;
	while ((ent = readdir(dir)) != nullptr)
	{
		if (!is_safe_filename(ent->d_name))
		{
			continue;
		}
		const size_t saved = off;
		bool ok = true;
		if (count > 0)
		{
			if (off + 1 < sizeof(out))
			{
				out[off++] = ',';
			}
			else
			{
				ok = false;
			}
		}
		if (ok && off + 1 < sizeof(out))
		{
			out[off++] = '"';
		}
		else
		{
			ok = false;
		}
		ok = ok && game_json_append_escaped(out, sizeof(out) - 3, &off, ent->d_name);
		if (ok && off + 2 < sizeof(out))
		{
			out[off++] = '"';
		}
		else
		{
			ok = false;
		}

		if (!ok)
		{
			off = saved;
			break;
		}
		count++;
	}
	closedir(dir);

	out[off++] = ']';
	out[off] = '\0';
	send_json(client_socket, HTTP_STATUS_OK, out);
}

static void handle_admin_file(int client_socket, const http_request_t *req)
{
	const char *filename = req->path + strlen(ROUTE_DATA_PREFIX);
	if (!is_safe_filename(filename))
	{
		send_json_error(client_socket, HTTP_STATUS_FORBIDDEN, "Nome de arquivo proibido.");
		return;
	}

	char filepath[256];
	snprintf(filepath, sizeof(filepath), "%s/%s", DATA_DIR, filename);

	if (req->method == HTTP_GET)
	{
		struct stat st;
		if (stat(filepath, &st) != 0 || !S_ISREG(st.st_mode))
		{
			send_json_error(client_socket, HTTP_STATUS_NOT_FOUND, "Arquivo não encontrado.");
			return;
		}
		const http_response_t res = {
		    .status_code = HTTP_STATUS_OK,
		    .content_type = "text/plain; charset=utf-8",
		    .mode = RES_MODE_FILE,
		    .file_path = filepath,
		    .keep_alive = true,
		};
		http_send_response(client_socket, &res);
		return;
	}

	if (req->method == HTTP_POST || req->method == HTTP_PUT)
	{
		(void)game_ensure_data_dir();
		FILE *f = fopen(filepath, "wb");
		if (f == nullptr)
		{
			send_json_error(client_socket, HTTP_STATUS_INTERNAL_SERVER_ERROR, "Falha ao salvar arquivo.");
			return;
		}
		bool ok = true;
		if (req->body != nullptr && req->body_len > 0)
		{
			ok = fwrite(req->body, 1, req->body_len, f) == req->body_len;
		}
		if (fclose(f) != 0)
		{
			ok = false;
		}
		if (!ok)
		{
			send_json_error(client_socket, HTTP_STATUS_INTERNAL_SERVER_ERROR, "Erro de escrita em disco.");
			return;
		}
		send_json(client_socket, HTTP_STATUS_OK, "{\"status\":\"saved\"}");
		return;
	}

	if (req->method == HTTP_DELETE)
	{
		if (remove(filepath) != 0)
		{
			send_json_error(client_socket, HTTP_STATUS_NOT_FOUND, "Arquivo não encontrado.");
			return;
		}
		send_json(client_socket, HTTP_STATUS_OK, "{\"status\":\"deleted\"}");
		return;
	}

	http_send_status(client_socket, HTTP_STATUS_NOT_ALLOWED, true);
}

bool api_init(void)
{
	if (!game_ensure_data_dir())
	{
		return false;
	}
	return auth_init();
}

bool api_handle_request(int client_socket, http_request_t *req)
{
	if (strncmp(req->path, "/api/", 5) != 0)
	{
		return false;
	}

	if (strcmp(req->path, ROUTE_ROOMS) == 0)
	{
		if (req->method == HTTP_POST)
		{
			handle_create_room(client_socket, req);
			return true;
		}
		if (req->method == HTTP_GET)
		{
			handle_list_rooms(client_socket);
			return true;
		}
		http_send_status(client_socket, HTTP_STATUS_NOT_ALLOWED, true);
		return true;
	}

	if (strncmp(req->path, ROUTE_ROOMS_SLASH, strlen(ROUTE_ROOMS_SLASH)) == 0)
	{
		handle_room_action(client_socket, req);
		return true;
	}

	if (strcmp(req->path, ROUTE_AUTH_LOGIN) == 0)
	{
		if (req->method == HTTP_POST)
		{
			handle_auth_login(client_socket, req);
			return true;
		}
		http_send_status(client_socket, HTTP_STATUS_NOT_ALLOWED, true);
		return true;
	}

	if (strcmp(req->path, ROUTE_FILES) == 0 ||
	    strncmp(req->path, ROUTE_DATA_PREFIX, strlen(ROUTE_DATA_PREFIX)) == 0)
	{
		if (!check_admin_auth(client_socket, req))
		{
			return true;
		}
		if (strcmp(req->path, ROUTE_FILES) == 0)
		{
			if (req->method == HTTP_GET)
			{
				handle_admin_list_files(client_socket);
				return true;
			}
			http_send_status(client_socket, HTTP_STATUS_NOT_ALLOWED, true);
			return true;
		}
		handle_admin_file(client_socket, req);
		return true;
	}

	http_send_status(client_socket, HTTP_STATUS_NOT_FOUND, true);
	return true;
}
