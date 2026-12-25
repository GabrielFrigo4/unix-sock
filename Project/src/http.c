#include "http.h"
#include "api.h"
#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

enum { HEADER_READ_BUFFER = 8192 };
enum { FILE_CHUNK_SIZE = 16384 };
enum { RESPONSE_HEADER_BUF = 2048 };
enum { MAX_PATH_LEN = 256 };
enum { SOCKET_TIMEOUT_SECS = 15 };

static bool send_all(int fd, const void *buf, size_t len)
{
	const char *ptr = (const char *)buf;
	size_t sent = 0;
	while (sent < len)
	{
		const ssize_t n = send(fd, ptr + sent, len - sent, 0);
		if (n < 0)
		{
			if (errno == EINTR)
			{
				continue;
			}
			return false;
		}
		if (n == 0)
		{
			return false;
		}
		sent += (size_t)n;
	}
	return true;
}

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

static const char *get_status_text(int code)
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

static const char *get_mime_type(const char *path)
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

bool http_send_response(int client_socket, const http_response_t *res)
{
	const char *status_text = get_status_text(res->status_code);
	const char *conn = res->keep_alive ? "keep-alive" : "close";
	const char *ctype = (res->content_type != nullptr) ? res->content_type : "text/plain; charset=utf-8";

	if (res->mode == RES_MODE_FILE)
	{
		struct stat st;
		if (res->file_path == nullptr || stat(res->file_path, &st) != 0 || !S_ISREG(st.st_mode))
		{
			return http_send_status(client_socket, HTTP_STATUS_NOT_FOUND, res->keep_alive);
		}
		FILE *f = fopen(res->file_path, "rb");
		if (f == nullptr)
		{
			return http_send_status(client_socket, HTTP_STATUS_NOT_FOUND, res->keep_alive);
		}

		char header_buf[RESPONSE_HEADER_BUF];
		size_t off = 0;
		const bool hdr_ok = append_fmt(
		    header_buf,
		    sizeof(header_buf),
		    &off,
		    "HTTP/1.1 %d %s\r\n"
		    "Content-Type: %s\r\n"
		    "Content-Length: %lld\r\n"
		    "X-Content-Type-Options: nosniff\r\n"
		    "Connection: %s\r\n\r\n",
		    res->status_code,
		    status_text,
		    ctype,
		    (long long)st.st_size,
		    conn
		);
		if (!hdr_ok || !send_all(client_socket, header_buf, off))
		{
			fclose(f);
			return false;
		}

		char chunk[FILE_CHUNK_SIZE];
		size_t n;
		bool ok = true;
		while ((n = fread(chunk, 1, sizeof(chunk), f)) > 0)
		{
			if (!send_all(client_socket, chunk, n))
			{
				ok = false;
				break;
			}
		}
		fclose(f);
		return ok;
	}

	char header_buf[RESPONSE_HEADER_BUF];
	size_t off = 0;
	const bool hdr_ok = append_fmt(
	    header_buf,
	    sizeof(header_buf),
	    &off,
	    "HTTP/1.1 %d %s\r\n"
	    "Content-Type: %s\r\n"
	    "Content-Length: %zu\r\n"
	    "X-Content-Type-Options: nosniff\r\n"
	    "Connection: %s\r\n\r\n",
	    res->status_code,
	    status_text,
	    ctype,
	    res->body_len,
	    conn
	);
	if (!hdr_ok || !send_all(client_socket, header_buf, off))
	{
		return false;
	}
	if (res->body != nullptr && res->body_len > 0)
	{
		return send_all(client_socket, res->body, res->body_len);
	}
	return true;
}

bool http_send_status(int client_socket, int status_code, bool keep_alive)
{
	char body[128];
	const int len = snprintf(body, sizeof(body), "%d %s\n", status_code, get_status_text(status_code));
	const http_response_t res = {
	    .status_code = status_code,
	    .content_type = "text/plain; charset=utf-8",
	    .mode = RES_MODE_MEMORY,
	    .body = body,
	    .body_len = (len > 0) ? (size_t)len : 0,
	    .keep_alive = keep_alive,
	};
	return http_send_response(client_socket, &res);
}

static http_method_t parse_method(const char *s)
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

static bool parse_content_length(const char *val, size_t *out)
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

static bool should_keep_alive(const http_request_t *req)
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

static void serve_static_file(int client_socket, const http_request_t *req, bool keep_alive)
{
	if (req->method != HTTP_GET)
	{
		http_send_status(client_socket, HTTP_STATUS_NOT_ALLOWED, keep_alive);
		return;
	}
	if (req->path == nullptr || req->path[0] != '/')
	{
		http_send_status(client_socket, HTTP_STATUS_BAD_REQUEST, keep_alive);
		return;
	}
	if (strstr(req->path, "..") != nullptr || strchr(req->path, '\\') != nullptr)
	{
		http_send_status(client_socket, HTTP_STATUS_FORBIDDEN, keep_alive);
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
			http_send_status(client_socket, HTTP_STATUS_URI_TOO_LONG, keep_alive);
			return;
		}
	}

	struct stat st;
	if (stat(file_path, &st) != 0 || !S_ISREG(st.st_mode))
	{
		http_send_status(client_socket, HTTP_STATUS_NOT_FOUND, keep_alive);
		return;
	}

	const http_response_t res = {
	    .status_code = HTTP_STATUS_OK,
	    .content_type = get_mime_type(file_path),
	    .mode = RES_MODE_FILE,
	    .file_path = file_path,
	    .keep_alive = keep_alive,
	};
	http_send_response(client_socket, &res);
}

static bool configure_socket_timeouts(int fd)
{
	const struct timeval tv = {.tv_sec = SOCKET_TIMEOUT_SECS, .tv_usec = 0};
	return setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) == 0 &&
	       setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv)) == 0;
}

void http_handle_client(int client_socket)
{
	(void)configure_socket_timeouts(client_socket);

	char buf[HEADER_READ_BUFFER];
	bool keep_alive = true;

	while (keep_alive)
	{
		size_t total = 0;
		char *header_end = nullptr;

		while (total < sizeof(buf) - 1)
		{
			const ssize_t n = recv(client_socket, buf + total, sizeof(buf) - 1 - total, 0);
			if (n < 0)
			{
				if (errno == EINTR)
				{
					continue;
				}
				return;
			}
			if (n == 0)
			{
				return;
			}
			total += (size_t)n;
			buf[total] = '\0';
			header_end = strstr(buf, "\r\n\r\n");
			if (header_end != nullptr)
			{
				break;
			}
		}

		if (header_end == nullptr)
		{
			http_send_status(client_socket, HTTP_STATUS_BAD_REQUEST, false);
			return;
		}

		*header_end = '\0';
		const size_t header_bytes = (size_t)(header_end - buf) + 4;
		const size_t leftover_bytes = total - header_bytes;

		char *line_end = strstr(buf, "\r\n");
		char *headers_start = nullptr;
		if (line_end != nullptr)
		{
			*line_end = '\0';
			headers_start = line_end + 2;
		}

		char *saveptr = nullptr;
		char *method_str = strtok_r(buf, " ", &saveptr);
		char *path_str = strtok_r(nullptr, " ", &saveptr);
		char *ver_str = strtok_r(nullptr, " ", &saveptr);

		if (method_str == nullptr || path_str == nullptr || ver_str == nullptr)
		{
			http_send_status(client_socket, HTTP_STATUS_BAD_REQUEST, false);
			return;
		}
		if (strlen(path_str) > MAX_PATH_LEN)
		{
			http_send_status(client_socket, HTTP_STATUS_URI_TOO_LONG, false);
			return;
		}

		char *query = strchr(path_str, '?');
		if (query != nullptr)
		{
			*query = '\0';
		}

		http_request_t req = {
		    .method = parse_method(method_str),
		    .path = path_str,
		    .version = ver_str,
		};

		if (headers_start != nullptr)
		{
			char *cursor = headers_start;
			while (*cursor != '\0' && req.header_count < MAX_HTTP_HEADERS)
			{
				char *next = strstr(cursor, "\r\n");
				if (next != nullptr)
				{
					*next = '\0';
				}
				char *colon = strchr(cursor, ':');
				if (colon != nullptr)
				{
					*colon = '\0';
					char *val = colon + 1;
					while (*val == ' ' || *val == '\t')
					{
						val++;
					}
					req.headers[req.header_count].key = cursor;
					req.headers[req.header_count].value = val;
					req.header_count++;
				}
				if (next == nullptr)
				{
					break;
				}
				cursor = next + 2;
			}
		}

		keep_alive = should_keep_alive(&req);

		const char *cl_header = http_get_header(&req, "Content-Length");
		if (cl_header != nullptr)
		{
			size_t content_len = 0;
			if (!parse_content_length(cl_header, &content_len))
			{
				http_send_status(client_socket, HTTP_STATUS_BAD_REQUEST, false);
				return;
			}
			if (content_len > MAX_PAYLOAD_SIZE)
			{
				http_send_status(client_socket, HTTP_STATUS_PAYLOAD_TOO_LARGE, false);
				return;
			}
			if (content_len > 0)
			{
				req.body = malloc(content_len + 1);
				if (req.body == nullptr)
				{
					http_send_status(client_socket, HTTP_STATUS_INTERNAL_SERVER_ERROR, false);
					return;
				}
				size_t copied = (leftover_bytes < content_len) ? leftover_bytes : content_len;
				if (copied > 0)
				{
					memcpy(req.body, buf + header_bytes, copied);
				}
				while (copied < content_len)
				{
					const ssize_t n = recv(client_socket, req.body + copied, content_len - copied, 0);
					if (n < 0)
					{
						if (errno == EINTR)
						{
							continue;
						}
						free(req.body);
						return;
					}
					if (n == 0)
					{
						free(req.body);
						return;
					}
					copied += (size_t)n;
				}
				req.body[content_len] = '\0';
				req.body_len = content_len;
			}
		}

		if (!api_handle_request(client_socket, &req))
		{
			serve_static_file(client_socket, &req, keep_alive);
		}

		free(req.body);
	}
}
