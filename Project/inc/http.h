#ifndef HTTP_H
#define HTTP_H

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
	RES_MODE_FILE
} response_mode_t;

typedef struct http_response
{
	int status_code;
	const char *content_type;
	response_mode_t mode;
	const char *body;
	size_t body_len;
	const char *file_path;
	bool keep_alive;
} http_response_t;

[[nodiscard]] const char *http_get_header(const http_request_t *req, const char *key);
bool http_send_response(int client_socket, const http_response_t *res);
bool http_send_status(int client_socket, int status_code, bool keep_alive);
void http_handle_client(int client_socket);

#endif
