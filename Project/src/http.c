#include "http.h"
#include "api.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

__attribute__((format(printf, 4, 5)))
static bool append_fmt(char *buf, size_t cap, size_t *off, const char *fmt, ...)
{
	if (*off >= cap)
	{
		return false;
	}
	va_list ap;
	va_start(ap, fmt);
	const int n = vsnprintf(buf + *off, cap - *off, fmt, ap);
	va_end(ap);
	if (n < 0 || (size_t)n >= cap - *off)
	{
		return false;
	}
	*off += (size_t)n;
	return true;
}

const char *http_status_text(int code)
{
	switch (code)
	{
	case HTTP_STATUS_OK:
		return "OK";
	case HTTP_STATUS_BAD_REQUEST:
		return "Bad Request";
	case HTTP_STATUS_UNAUTHORIZED:
		return "Unauthorized";
	case HTTP_STATUS_FORBIDDEN:
		return "Forbidden";
	case HTTP_STATUS_NOT_FOUND:
		return "Not Found";
	case HTTP_STATUS_NOT_ALLOWED:
		return "Method Not Allowed";
	case HTTP_STATUS_CONFLICT:
		return "Conflict";
	case HTTP_STATUS_PAYLOAD_TOO_LARGE:
		return "Payload Too Large";
	case HTTP_STATUS_URI_TOO_LONG:
		return "URI Too Long";
	case HTTP_STATUS_TOO_MANY:
		return "Too Many Requests";
	case HTTP_STATUS_SERVICE_UNAVAILABLE:
		return "Service Unavailable";
	default:
		return "Internal Server Error";
	}
}

const char *http_mime_type(const char *path)
{
	const char *ext = strrchr(path, '.');
	if (ext == nullptr)
	{
		return "application/octet-stream";
	}
	if (strcasecmp(ext, ".html") == 0)
	{
		return "text/html; charset=utf-8";
	}
	if (strcasecmp(ext, ".css") == 0)
	{
		return "text/css; charset=utf-8";
	}
	if (strcasecmp(ext, ".js") == 0)
	{
		return "application/javascript; charset=utf-8";
	}
	if (strcasecmp(ext, ".json") == 0)
	{
		return "application/json; charset=utf-8";
	}
	if (strcasecmp(ext, ".png") == 0)
	{
		return "image/png";
	}
	if (strcasecmp(ext, ".svg") == 0)
	{
		return "image/svg+xml";
	}
	if (strcasecmp(ext, ".ico") == 0)
	{
		return "image/x-icon";
	}
	if (strcasecmp(ext, ".txt") == 0)
	{
		return "text/plain; charset=utf-8";
	}
	return "application/octet-stream";
}

const char *http_get_header(const http_request_t *req, const char *key)
{
	for (size_t i = 0; i < req->header_count; i++)
	{
		if (strcasecmp(req->headers[i].key, key) == 0)
		{
			return req->headers[i].value;
		}
	}
	return nullptr;
}

http_method_t http_parse_method(const char *s)
{
	if (strcmp(s, "GET") == 0)
	{
		return HTTP_GET;
	}
	if (strcmp(s, "POST") == 0)
	{
		return HTTP_POST;
	}
	if (strcmp(s, "PUT") == 0)
	{
		return HTTP_PUT;
	}
	if (strcmp(s, "PATCH") == 0)
	{
		return HTTP_PATCH;
	}
	if (strcmp(s, "DELETE") == 0)
	{
		return HTTP_DELETE;
	}
	return HTTP_UNKNOWN;
}

bool http_parse_content_length(const char *val, size_t *out)
{
	if (val == nullptr || val[0] == '\0')
	{
		return false;
	}
	size_t result = 0;
	for (const char *p = val; *p != '\0'; p++)
	{
		if (!isdigit((unsigned char)*p))
		{
			return false;
		}
		const size_t digit = (size_t)(*p - '0');
		if (result > (SIZE_MAX - digit) / 10)
		{
			return false;
		}
		result = result * 10 + digit;
	}
	*out = result;
	return true;
}

bool http_should_keep_alive(const http_request_t *req)
{
	const char *conn = http_get_header(req, "Connection");
	if (req->version != nullptr && strcmp(req->version, "HTTP/1.0") == 0)
	{
		return conn != nullptr && strcasecmp(conn, "keep-alive") == 0;
	}
	if (conn != nullptr && strcasecmp(conn, "close") == 0)
	{
		return false;
	}
	return true;
}

void http_reply_init(http_reply_t *reply)
{
	memset(reply, 0, sizeof(*reply));
	reply->status_code = HTTP_STATUS_OK;
	reply->content_type = "text/plain; charset=utf-8";
	reply->mode = RES_MODE_MEMORY;
}

void http_reply_free(http_reply_t *reply)
{
	free(reply->body);
	free(reply->sse_broadcast_json);
	reply->body = nullptr;
	reply->body_len = 0;
	reply->sse_broadcast_json = nullptr;
	reply->has_sse_broadcast = false;
}

static char *dup_bytes(const char *src, size_t len)
{
	char *copy = malloc(len + 1);
	if (copy == nullptr)
	{
		return nullptr;
	}
	if (len > 0 && src != nullptr)
	{
		memcpy(copy, src, len);
	}
	copy[len] = '\0';
	return copy;
}

void http_reply_set_memory(
    http_reply_t *reply, int status_code, const char *content_type, const char *body, size_t len, bool keep_alive
)
{
	free(reply->body);
	reply->status_code = status_code;
	reply->content_type = (content_type != nullptr) ? content_type : "text/plain; charset=utf-8";
	reply->mode = RES_MODE_MEMORY;
	reply->keep_alive = keep_alive;
	if (body != nullptr && len > 0)
	{
		reply->body = dup_bytes(body, len);
		reply->body_len = (reply->body != nullptr) ? len : 0;
	}
	else
	{
		reply->body = nullptr;
		reply->body_len = 0;
	}
}

void http_reply_set_status(http_reply_t *reply, int status_code, bool keep_alive)
{
	char body[128];
	const int len = snprintf(body, sizeof(body), "%d %s\n", status_code, http_status_text(status_code));
	http_reply_set_memory(
	    reply, status_code, "text/plain; charset=utf-8", body, (len > 0) ? (size_t)len : 0, keep_alive
	);
}

void http_reply_set_file(
    http_reply_t *reply, int status_code, const char *content_type, const char *path, bool keep_alive
)
{
	free(reply->body);
	reply->body = nullptr;
	reply->body_len = 0;
	reply->status_code = status_code;
	reply->content_type = (content_type != nullptr) ? content_type : "application/octet-stream";
	reply->mode = RES_MODE_FILE;
	reply->keep_alive = keep_alive;
	snprintf(reply->file_path, sizeof(reply->file_path), "%s", (path != nullptr) ? path : "");
}

void http_reply_set_sse(
    http_reply_t *reply, const char *room_id, const char *initial_state_json
)
{
	free(reply->body);
	reply->status_code = HTTP_STATUS_OK;
	reply->content_type = "text/event-stream; charset=utf-8";
	reply->mode = RES_MODE_SSE;
	reply->keep_alive = true;
	snprintf(reply->sse_room_id, sizeof(reply->sse_room_id), "%s", (room_id != nullptr) ? room_id : "");

	if (initial_state_json != nullptr && initial_state_json[0] != '\0')
	{
		const size_t cap = strlen(initial_state_json) + 64;
		char *buf = malloc(cap);
		if (buf != nullptr)
		{
			const int n = snprintf(buf, cap, "retry: 2000\n\ndata: %s\n\n", initial_state_json);
			reply->body = buf;
			reply->body_len = (n > 0) ? (size_t)n : 0;
			return;
		}
	}
	static const char RETRY_MSG[] = "retry: 2000\n\n";
	reply->body = dup_bytes(RETRY_MSG, sizeof(RETRY_MSG) - 1);
	reply->body_len = (reply->body != nullptr) ? (sizeof(RETRY_MSG) - 1) : 0;
}

void http_reply_set_sse_broadcast(
    http_reply_t *reply, const char *room_id, const char *state_json
)
{
	if (room_id == nullptr || state_json == nullptr)
	{
		return;
	}
	free(reply->sse_broadcast_json);
	reply->sse_broadcast_json = dup_bytes(state_json, strlen(state_json));
	if (reply->sse_broadcast_json != nullptr)
	{
		snprintf(reply->sse_broadcast_room, sizeof(reply->sse_broadcast_room), "%s", room_id);
		reply->has_sse_broadcast = true;
	}
}

void http_build_response_headers(
    const http_reply_t *reply, size_t content_len, char *out_buf, size_t out_cap, size_t *out_len
)
{
	const char *status = http_status_text(reply->status_code);
	const char *ctype = (reply->content_type != nullptr) ? reply->content_type : "text/plain; charset=utf-8";
	size_t off = 0;

	if (reply->mode == RES_MODE_SSE)
	{
		(void)append_fmt(
		    out_buf,
		    out_cap,
		    &off,
		    "HTTP/1.1 %d %s\r\n"
		    "Content-Type: %s\r\n"
		    "Cache-Control: no-cache\r\n"
		    "Connection: keep-alive\r\n"
		    "X-Accel-Buffering: no\r\n"
		    "X-Content-Type-Options: nosniff\r\n\r\n",
		    reply->status_code,
		    status,
		    ctype
		);
	}
	else
	{
		const char *conn = reply->keep_alive ? "keep-alive" : "close";
		(void)append_fmt(
		    out_buf,
		    out_cap,
		    &off,
		    "HTTP/1.1 %d %s\r\n"
		    "Content-Type: %s\r\n"
		    "Content-Length: %zu\r\n"
		    "X-Content-Type-Options: nosniff\r\n"
		    "Connection: %s\r\n\r\n",
		    reply->status_code,
		    status,
		    ctype,
		    content_len,
		    conn
		);
	}
	*out_len = off;
}

static void prepare_static_file(const http_request_t *req, bool keep_alive, http_reply_t *reply)
{
	if (req->method != HTTP_GET)
	{
		http_reply_set_status(reply, HTTP_STATUS_NOT_ALLOWED, keep_alive);
		return;
	}
	if (req->path == nullptr || req->path[0] != '/')
	{
		http_reply_set_status(reply, HTTP_STATUS_BAD_REQUEST, keep_alive);
		return;
	}
	if (strstr(req->path, "..") != nullptr || strchr(req->path, '\\') != nullptr)
	{
		http_reply_set_status(reply, HTTP_STATUS_FORBIDDEN, keep_alive);
		return;
	}

	char file_path[512];
	if (strcmp(req->path, "/") == 0)
	{
		snprintf(file_path, sizeof(file_path), "web/index.html");
	}
	else if (strcmp(req->path, "/sala") == 0)
	{
		snprintf(file_path, sizeof(file_path), "web/sala.html");
	}
	else if (strcmp(req->path, "/editor") == 0)
	{
		snprintf(file_path, sizeof(file_path), "web/editor.html");
	}
	else
	{
		const int n = snprintf(file_path, sizeof(file_path), "web/%s", req->path + 1);
		if (n <= 0 || (size_t)n >= sizeof(file_path))
		{
			http_reply_set_status(reply, HTTP_STATUS_URI_TOO_LONG, keep_alive);
			return;
		}
	}

	struct stat st;
	if (stat(file_path, &st) != 0 || !S_ISREG(st.st_mode))
	{
		http_reply_set_status(reply, HTTP_STATUS_NOT_FOUND, keep_alive);
		return;
	}

	http_reply_set_file(reply, HTTP_STATUS_OK, http_mime_type(file_path), file_path, keep_alive);
}

void http_dispatch_request(const http_request_t *req, bool keep_alive, http_reply_t *reply)
{
	http_reply_init(reply);
	if (!api_handle_request(req, keep_alive, reply))
	{
		prepare_static_file(req, keep_alive, reply);
	}
}
