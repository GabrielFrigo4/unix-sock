#ifndef HTTP_H
#define HTTP_H

#include "game.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { HTTP_STATUS_OK = 200 };
enum { HTTP_STATUS_BAD_REQUEST = 400 };
enum { HTTP_STATUS_UNAUTHORIZED = 401 };
enum { HTTP_STATUS_FORBIDDEN = 403 };
enum { HTTP_STATUS_NOT_FOUND = 404 };
enum { HTTP_STATUS_NOT_ALLOWED = 405 };
enum { HTTP_STATUS_CONFLICT = 409 };
enum { HTTP_STATUS_PAYLOAD_TOO_LARGE = 413 };
enum { HTTP_STATUS_URI_TOO_LONG = 414 };
enum { HTTP_STATUS_TOO_MANY = 429 };
enum { HTTP_STATUS_INTERNAL_SERVER_ERROR = 500 };
enum { HTTP_STATUS_SERVICE_UNAVAILABLE = 503 };

enum { MAX_HTTP_HEADERS = 32 };
enum { MAX_PAYLOAD_SIZE = 1048576 };
enum { HTTP_HEADER_READ_BUFFER = 8192 };
enum { HTTP_MAX_PATH_LEN = 256 };

typedef enum http_method
{
	HTTP_GET,
	HTTP_POST,
	HTTP_PUT,
	HTTP_PATCH,
	HTTP_DELETE,
	HTTP_UNKNOWN
} http_method_t;

typedef struct http_header
{
	const char *key;
	const char *value;
} http_header_t;

typedef struct http_request
{
	http_method_t method;
	const char *path;
	const char *version;
	size_t header_count;
	http_header_t headers[MAX_HTTP_HEADERS];
	size_t body_len;
	char *body;
} http_request_t;

typedef enum response_mode
{
	RES_MODE_MEMORY,
	RES_MODE_FILE,
	RES_MODE_SSE
} response_mode_t;

typedef struct http_reply
{
	int status_code;
	const char *content_type;
	response_mode_t mode;
	char *body;
	size_t body_len;
	char file_path[512];
	bool keep_alive;
	char sse_room_id[ROOM_ID_SIZE];
	bool has_sse_broadcast;
	char sse_broadcast_room[ROOM_ID_SIZE];
	char *sse_broadcast_json;
} http_reply_t;

[[nodiscard]] const char *http_get_header(const http_request_t *req, const char *key);
[[nodiscard]] const char *http_status_text(int code);
[[nodiscard]] const char *http_mime_type(const char *path);
[[nodiscard]] http_method_t http_parse_method(const char *s);
[[nodiscard]] bool http_parse_content_length(const char *val, size_t *out);
[[nodiscard]] bool http_should_keep_alive(const http_request_t *req);

void http_reply_init(http_reply_t *reply);
void http_reply_free(http_reply_t *reply);
void http_reply_set_memory(
    http_reply_t *reply, int status_code, const char *content_type, const char *body, size_t len, bool keep_alive
);
void http_reply_set_status(http_reply_t *reply, int status_code, bool keep_alive);
void http_reply_set_file(
    http_reply_t *reply, int status_code, const char *content_type, const char *path, bool keep_alive
);
void http_reply_set_sse(
    http_reply_t *reply, const char *room_id, const char *initial_state_json
);
void http_reply_set_sse_broadcast(
    http_reply_t *reply, const char *room_id, const char *state_json
);

void http_build_response_headers(
    const http_reply_t *reply, size_t content_len, char *out_buf, size_t out_cap, size_t *out_len
);
void http_dispatch_request(const http_request_t *req, bool keep_alive, http_reply_t *reply);

#endif
