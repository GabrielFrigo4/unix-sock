#include "server.h"
#include "game.h"
#include "http.h"
#include "net_io.h"
#include "poller.h"
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

enum { LISTEN_BACKLOG = 128 };
enum { MAX_CONNS = 256 };
enum { MAX_EVENTS = 128 };
enum { RESPONSE_HEADER_BUF = 2048 };
enum { CONN_IDLE_TIMEOUT_SECS = 30 };
enum { SSE_HEARTBEAT_SECS = 15 };
enum { PURGE_INTERVAL_SECS = 5 };
enum { SSE_MAX_OUT_BUF = 65536 };

typedef enum conn_state
{
	CONN_READ_HEADERS,
	CONN_READ_BODY,
	CONN_WRITE,
	CONN_SSE
} conn_state_t;

typedef struct conn
{
	int fd;
	conn_state_t state;
	bool keep_alive;
	bool close_after_write;
	time_t last_activity;

	char read_buf[HTTP_HEADER_READ_BUFFER];
	size_t read_len;

	http_request_t req;
	char *req_header_copy;
	size_t req_body_expected;
	size_t req_body_read;

	char *out_buf;
	size_t out_len;
	size_t out_sent;

	int file_fd;
	off_t file_offset;
	size_t file_remaining;

	char sse_room_id[ROOM_ID_SIZE];
} conn_t;

static conn_t *g_conns[MAX_CONNS];
static int g_listener_tag = 0;
static int g_signal_tag = 0;

static int resolve_family(const char *ip, ip_mode_t mode)
{
	if (mode == IP_MODE_IPV4_ONLY)
	{
		return AF_INET;
	}
	if (mode == IP_MODE_IPV6_ONLY)
	{
		return AF_INET6;
	}
	return (ip != nullptr) ? AF_UNSPEC : AF_INET6;
}

int server_init(const char *ip, uint16_t port, ip_mode_t mode)
{
	char port_str[16];
	snprintf(port_str, sizeof(port_str), "%u", (unsigned int)port);

	struct addrinfo hints = {
	    .ai_family = resolve_family(ip, mode),
	    .ai_socktype = SOCK_STREAM,
	    .ai_flags = (ip == nullptr) ? AI_PASSIVE : 0,
	};

	struct addrinfo *res = nullptr;
	const int gai_err = getaddrinfo(ip, port_str, &hints, &res);
	if (gai_err != 0)
	{
		fprintf(stderr, "ERRO getaddrinfo(%s:%u): %s\n", ip != nullptr ? ip : "*", port, gai_strerror(gai_err));
		return -1;
	}

	int server_fd = -1;
	for (const struct addrinfo *p = res; p != nullptr; p = p->ai_next)
	{
		const int fd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
		if (fd < 0)
		{
			continue;
		}

		const int opt = 1;
		if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) != 0)
		{
			close(fd);
			continue;
		}

		if (p->ai_family == AF_INET6)
		{
			const int v6only = (mode == IP_MODE_IPV6_ONLY) ? 1 : 0;
			(void)setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &v6only, sizeof(v6only));
		}

		if (bind(fd, p->ai_addr, p->ai_addrlen) == 0 && listen(fd, LISTEN_BACKLOG) == 0)
		{
			if (net_set_nonblocking(fd) && net_set_cloexec(fd))
			{
				server_fd = fd;
				break;
			}
		}
		close(fd);
	}

	freeaddrinfo(res);

	if (server_fd < 0)
	{
		fprintf(stderr, "ERRO: Nao foi possivel escutar em %s:%u (%s)\n", ip != nullptr ? ip : "*", port, strerror(errno));
		return -1;
	}

	printf(
	    "Servidor HTTP/1.1 escutando em http://%s:%u/ (poller=%s, file_io=%s)\n",
	    ip != nullptr ? ip : "localhost",
	    (unsigned int)port,
	    poller_backend_name(),
	    net_sendfile_backend_name()
	);
	return server_fd;
}

static void conn_reset_request(conn_t *c)
{
	free(c->req_header_copy);
	c->req_header_copy = nullptr;
	free(c->req.body);
	c->req.body = nullptr;
	memset(&c->req, 0, sizeof(c->req));
	c->req_body_expected = 0;
	c->req_body_read = 0;
}

static void conn_reset_output(conn_t *c)
{
	free(c->out_buf);
	c->out_buf = nullptr;
	c->out_len = 0;
	c->out_sent = 0;
	if (c->file_fd >= 0)
	{
		close(c->file_fd);
		c->file_fd = -1;
	}
	c->file_offset = 0;
	c->file_remaining = 0;
}

static bool conn_is_live(const conn_t *c)
{
	if (c == nullptr)
	{
		return false;
	}
	for (size_t i = 0; i < MAX_CONNS; i++)
	{
		if (g_conns[i] == c)
		{
			return true;
		}
	}
	return false;
}

static void conn_close(poller_t *poller, conn_t *c)
{
	if (c == nullptr)
	{
		return;
	}
	for (size_t i = 0; i < MAX_CONNS; i++)
	{
		if (g_conns[i] == c)
		{
			g_conns[i] = nullptr;
			break;
		}
	}
	(void)poller_del(poller, c->fd);
	if (c->fd >= 0)
	{
		close(c->fd);
		c->fd = -1;
	}
	conn_reset_request(c);
	conn_reset_output(c);
	free(c);
}

static bool conn_append_out(conn_t *c, const void *data, size_t len)
{
	if (len == 0)
	{
		return true;
	}
	if (c->out_sent > 0 && c->out_sent == c->out_len)
	{
		c->out_sent = 0;
		c->out_len = 0;
	}
	const size_t active = c->out_len - c->out_sent;
	if (c->state == CONN_SSE && active + len > SSE_MAX_OUT_BUF)
	{
		return false;
	}
	const size_t new_len = active + len;
	char *buf = malloc(new_len);
	if (buf == nullptr)
	{
		return false;
	}
	if (active > 0)
	{
		memcpy(buf, c->out_buf + c->out_sent, active);
	}
	memcpy(buf + active, data, len);
	free(c->out_buf);
	c->out_buf = buf;
	c->out_len = new_len;
	c->out_sent = 0;
	return true;
}

static bool conn_set_events(poller_t *poller, conn_t *c, unsigned int events)
{
	return poller_mod(poller, c->fd, events, c);
}

static void sse_broadcast(poller_t *poller, const char *room_id, const char *json_payload)
{
	if (room_id == nullptr || json_payload == nullptr)
	{
		return;
	}
	const size_t cap = strlen(json_payload) + 16;
	char *frame = malloc(cap);
	if (frame == nullptr)
	{
		return;
	}
	const int n = snprintf(frame, cap, "data: %s\n\n", json_payload);
	if (n <= 0)
	{
		free(frame);
		return;
	}
	const size_t frame_len = (size_t)n;

	for (size_t i = 0; i < MAX_CONNS; i++)
	{
		conn_t *c = g_conns[i];
		if (c == nullptr || c->state != CONN_SSE)
		{
			continue;
		}
		if (strcmp(c->sse_room_id, room_id) != 0)
		{
			continue;
		}
		if (!conn_append_out(c, frame, frame_len))
		{
			conn_close(poller, c);
			continue;
		}
		if (!conn_set_events(poller, c, POLLER_READ | POLLER_WRITE))
		{
			conn_close(poller, c);
		}
	}
	free(frame);
}

static void conn_begin_reply(poller_t *poller, conn_t *c, http_reply_t *reply)
{
	conn_reset_output(c);

	if (reply->has_sse_broadcast && reply->sse_broadcast_json != nullptr)
	{
		sse_broadcast(poller, reply->sse_broadcast_room, reply->sse_broadcast_json);
	}

	size_t content_len = reply->body_len;
	if (reply->mode == RES_MODE_FILE)
	{
		const int fd = open(reply->file_path, O_RDONLY | O_CLOEXEC);
		struct stat st;
		if (fd < 0 || fstat(fd, &st) != 0 || !S_ISREG(st.st_mode))
		{
			if (fd >= 0)
			{
				close(fd);
			}
			http_reply_set_status(reply, HTTP_STATUS_NOT_FOUND, reply->keep_alive);
			content_len = reply->body_len;
		}
		else
		{
			c->file_fd = fd;
			c->file_offset = 0;
			c->file_remaining = (size_t)st.st_size;
			content_len = (size_t)st.st_size;
		}
	}

	char hdr[RESPONSE_HEADER_BUF];
	size_t hdr_len = 0;
	http_build_response_headers(reply, content_len, hdr, sizeof(hdr), &hdr_len);

	if (!conn_append_out(c, hdr, hdr_len))
	{
		conn_close(poller, c);
		return;
	}
	if (reply->body != nullptr && reply->body_len > 0)
	{
		if (!conn_append_out(c, reply->body, reply->body_len))
		{
			conn_close(poller, c);
			return;
		}
	}

	if (reply->mode == RES_MODE_SSE)
	{
		c->state = CONN_SSE;
		c->keep_alive = true;
		c->close_after_write = false;
		snprintf(c->sse_room_id, sizeof(c->sse_room_id), "%s", reply->sse_room_id);
		c->last_activity = time(nullptr);
		conn_reset_request(c);
		if (!conn_set_events(poller, c, POLLER_READ | POLLER_WRITE))
		{
			conn_close(poller, c);
		}
		return;
	}

	c->state = CONN_WRITE;
	c->close_after_write = !reply->keep_alive;
	c->keep_alive = reply->keep_alive;
	conn_reset_request(c);
	if (!conn_set_events(poller, c, POLLER_WRITE))
	{
		conn_close(poller, c);
	}
}

static void conn_send_quick_status(poller_t *poller, conn_t *c, int status_code)
{
	http_reply_t reply;
	http_reply_init(&reply);
	http_reply_set_status(&reply, status_code, false);
	conn_begin_reply(poller, c, &reply);
	http_reply_free(&reply);
}

static void conn_dispatch(poller_t *poller, conn_t *c)
{
	http_reply_t reply;
	http_dispatch_request(&c->req, c->keep_alive, &reply);
	conn_begin_reply(poller, c, &reply);
	http_reply_free(&reply);
}

static void conn_parse_headers(poller_t *poller, conn_t *c, char *header_end)
{
	const size_t header_bytes = (size_t)(header_end - c->read_buf) + 4;
	const size_t leftover = c->read_len - header_bytes;

	c->req_header_copy = malloc(header_bytes + 1);
	if (c->req_header_copy == nullptr)
	{
		conn_send_quick_status(poller, c, HTTP_STATUS_INTERNAL_SERVER_ERROR);
		return;
	}
	memcpy(c->req_header_copy, c->read_buf, header_bytes);
	c->req_header_copy[header_bytes - 4] = '\0';
	c->req_header_copy[header_bytes] = '\0';

	char *line_end = strstr(c->req_header_copy, "\r\n");
	char *headers_start = nullptr;
	if (line_end != nullptr)
	{
		*line_end = '\0';
		headers_start = line_end + 2;
	}

	char *saveptr = nullptr;
	char *method_str = strtok_r(c->req_header_copy, " ", &saveptr);
	char *path_str = strtok_r(nullptr, " ", &saveptr);
	char *ver_str = strtok_r(nullptr, " ", &saveptr);

	if (method_str == nullptr || path_str == nullptr || ver_str == nullptr)
	{
		conn_send_quick_status(poller, c, HTTP_STATUS_BAD_REQUEST);
		return;
	}
	if (strlen(path_str) > HTTP_MAX_PATH_LEN)
	{
		conn_send_quick_status(poller, c, HTTP_STATUS_URI_TOO_LONG);
		return;
	}

	char *query = strchr(path_str, '?');
	if (query != nullptr)
	{
		*query = '\0';
	}

	c->req.method = http_parse_method(method_str);
	c->req.path = path_str;
	c->req.version = ver_str;
	c->req.header_count = 0;

	if (headers_start != nullptr)
	{
		char *cursor = headers_start;
		while (*cursor != '\0' && c->req.header_count < MAX_HTTP_HEADERS)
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
				c->req.headers[c->req.header_count].key = cursor;
				c->req.headers[c->req.header_count].value = val;
				c->req.header_count++;
			}
			if (next == nullptr)
			{
				break;
			}
			cursor = next + 2;
		}
	}

	c->keep_alive = http_should_keep_alive(&c->req);

	const char *cl_header = http_get_header(&c->req, "Content-Length");
	size_t content_len = 0;
	if (cl_header != nullptr)
	{
		if (!http_parse_content_length(cl_header, &content_len))
		{
			conn_send_quick_status(poller, c, HTTP_STATUS_BAD_REQUEST);
			return;
		}
		if (content_len > MAX_PAYLOAD_SIZE)
		{
			conn_send_quick_status(poller, c, HTTP_STATUS_PAYLOAD_TOO_LARGE);
			return;
		}
	}

	if (content_len == 0)
	{
		if (leftover > 0)
		{
			memmove(c->read_buf, c->read_buf + header_bytes, leftover);
		}
		c->read_len = leftover;
		conn_dispatch(poller, c);
		return;
	}

	c->req.body = malloc(content_len + 1);
	if (c->req.body == nullptr)
	{
		conn_send_quick_status(poller, c, HTTP_STATUS_INTERNAL_SERVER_ERROR);
		return;
	}
	c->req_body_expected = content_len;
	const size_t copy_now = (leftover < content_len) ? leftover : content_len;
	if (copy_now > 0)
	{
		memcpy(c->req.body, c->read_buf + header_bytes, copy_now);
	}
	c->req_body_read = copy_now;
	const size_t remaining_buf = leftover - copy_now;
	if (remaining_buf > 0)
	{
		memmove(c->read_buf, c->read_buf + header_bytes + copy_now, remaining_buf);
	}
	c->read_len = remaining_buf;

	if (c->req_body_read >= c->req_body_expected)
	{
		c->req.body[c->req_body_expected] = '\0';
		c->req.body_len = c->req_body_expected;
		conn_dispatch(poller, c);
		return;
	}
	c->state = CONN_READ_BODY;
}

static void conn_handle_read(poller_t *poller, conn_t *c)
{
	c->last_activity = time(nullptr);

	if (c->state == CONN_SSE)
	{
		char discard[128];
		for (;;)
		{
			const ssize_t n = recv(c->fd, discard, sizeof(discard), 0);
			if (n == 0)
			{
				conn_close(poller, c);
				return;
			}
			if (n < 0)
			{
				if (errno == EINTR)
				{
					continue;
				}
				if (errno == EAGAIN || errno == EWOULDBLOCK)
				{
					return;
				}
				conn_close(poller, c);
				return;
			}
		}
	}

	if (c->state == CONN_READ_HEADERS)
	{
		for (;;)
		{
			if (c->read_len >= sizeof(c->read_buf) - 1)
			{
				conn_send_quick_status(poller, c, HTTP_STATUS_BAD_REQUEST);
				return;
			}
			const ssize_t n = recv(c->fd, c->read_buf + c->read_len, sizeof(c->read_buf) - 1 - c->read_len, 0);
			if (n == 0)
			{
				conn_close(poller, c);
				return;
			}
			if (n < 0)
			{
				if (errno == EINTR)
				{
					continue;
				}
				if (errno == EAGAIN || errno == EWOULDBLOCK)
				{
					return;
				}
				conn_close(poller, c);
				return;
			}
			c->read_len += (size_t)n;
			c->read_buf[c->read_len] = '\0';
			char *header_end = strstr(c->read_buf, "\r\n\r\n");
			if (header_end != nullptr)
			{
				conn_parse_headers(poller, c, header_end);
				return;
			}
		}
	}

	if (c->state == CONN_READ_BODY)
	{
		for (;;)
		{
			const size_t need = c->req_body_expected - c->req_body_read;
			const ssize_t n = recv(c->fd, c->req.body + c->req_body_read, need, 0);
			if (n == 0)
			{
				conn_close(poller, c);
				return;
			}
			if (n < 0)
			{
				if (errno == EINTR)
				{
					continue;
				}
				if (errno == EAGAIN || errno == EWOULDBLOCK)
				{
					return;
				}
				conn_close(poller, c);
				return;
			}
			c->req_body_read += (size_t)n;
			if (c->req_body_read >= c->req_body_expected)
			{
				c->req.body[c->req_body_expected] = '\0';
				c->req.body_len = c->req_body_expected;
				conn_dispatch(poller, c);
				return;
			}
		}
	}
}

static void conn_handle_write(poller_t *poller, conn_t *c)
{
	c->last_activity = time(nullptr);

	while (c->out_sent < c->out_len)
	{
		const ssize_t n = send(c->fd, c->out_buf + c->out_sent, c->out_len - c->out_sent, 0);
		if (n < 0)
		{
			if (errno == EINTR)
			{
				continue;
			}
			if (errno == EAGAIN || errno == EWOULDBLOCK)
			{
				return;
			}
			conn_close(poller, c);
			return;
		}
		if (n == 0)
		{
			conn_close(poller, c);
			return;
		}
		c->out_sent += (size_t)n;
	}

	if (c->file_fd >= 0 && c->file_remaining > 0)
	{
		while (c->file_remaining > 0)
		{
			const ssize_t n = net_sendfile(c->fd, c->file_fd, &c->file_offset, c->file_remaining);
			if (n < 0)
			{
				if (errno == EINTR)
				{
					continue;
				}
				if (errno == EAGAIN || errno == EWOULDBLOCK)
				{
					return;
				}
				conn_close(poller, c);
				return;
			}
			if (n == 0)
			{
				break;
			}
			c->file_remaining -= (size_t)n;
		}
	}

	conn_reset_output(c);

	if (c->state == CONN_SSE)
	{
		if (!conn_set_events(poller, c, POLLER_READ))
		{
			conn_close(poller, c);
		}
		return;
	}

	if (c->close_after_write)
	{
		conn_close(poller, c);
		return;
	}

	c->state = CONN_READ_HEADERS;
	if (c->read_len > 0)
	{
		c->read_buf[c->read_len] = '\0';
		char *header_end = strstr(c->read_buf, "\r\n\r\n");
		if (header_end != nullptr)
		{
			conn_parse_headers(poller, c, header_end);
			return;
		}
	}
	if (!conn_set_events(poller, c, POLLER_READ))
	{
		conn_close(poller, c);
	}
}

static void accept_clients(poller_t *poller, int server_fd)
{
	for (;;)
	{
		struct sockaddr_storage addr;
		socklen_t addr_len = sizeof(addr);
		const int client_fd = accept(server_fd, (struct sockaddr *)&addr, &addr_len);
		if (client_fd < 0)
		{
			if (errno == EINTR)
			{
				continue;
			}
			if (errno == EAGAIN || errno == EWOULDBLOCK || errno == ECONNABORTED)
			{
				return;
			}
			perror("accept");
			return;
		}

		size_t slot = MAX_CONNS;
		for (size_t i = 0; i < MAX_CONNS; i++)
		{
			if (g_conns[i] == nullptr)
			{
				slot = i;
				break;
			}
		}
		if (slot == MAX_CONNS)
		{
			static const char BUSY[] =
			    "HTTP/1.1 503 Service Unavailable\r\nContent-Length: 24\r\nConnection: close\r\n\r\n503 Service Unavailable\n";
			(void)send(client_fd, BUSY, sizeof(BUSY) - 1, 0);
			close(client_fd);
			continue;
		}

		if (!net_set_nonblocking(client_fd) || !net_set_cloexec(client_fd))
		{
			close(client_fd);
			continue;
		}

		conn_t *c = calloc(1, sizeof(*c));
		if (c == nullptr)
		{
			close(client_fd);
			continue;
		}
		c->fd = client_fd;
		c->file_fd = -1;
		c->state = CONN_READ_HEADERS;
		c->last_activity = time(nullptr);
		g_conns[slot] = c;

		if (!poller_add(poller, client_fd, POLLER_READ, c))
		{
			conn_close(poller, c);
		}
	}
}

static void drain_signal_fd(int signal_fd)
{
	unsigned char buf[32];
	while (read(signal_fd, buf, sizeof(buf)) > 0)
	{
	}
}

static void run_housekeeping(poller_t *poller, time_t *last_purge)
{
	const time_t now = time(nullptr);
	if (now - *last_purge >= PURGE_INTERVAL_SECS)
	{
		game_purge_expired();
		*last_purge = now;
	}

	static const char PING[] = ": ping\n\n";
	for (size_t i = 0; i < MAX_CONNS; i++)
	{
		conn_t *c = g_conns[i];
		if (c == nullptr)
		{
			continue;
		}
		if (c->state == CONN_SSE)
		{
			if (now - c->last_activity >= SSE_HEARTBEAT_SECS)
			{
				c->last_activity = now;
				if (!conn_append_out(c, PING, sizeof(PING) - 1) ||
				    !conn_set_events(poller, c, POLLER_READ | POLLER_WRITE))
				{
					conn_close(poller, c);
				}
			}
		}
		else if (now - c->last_activity >= CONN_IDLE_TIMEOUT_SECS)
		{
			conn_close(poller, c);
		}
	}
}

void server_run(int server_fd, int signal_fd, volatile sig_atomic_t *shutdown_flag)
{
	poller_t *poller = poller_create(MAX_CONNS + 4);
	if (poller == nullptr)
	{
		perror("poller_create");
		return;
	}

	if (!poller_add(poller, server_fd, POLLER_READ, &g_listener_tag) ||
	    !poller_add(poller, signal_fd, POLLER_READ, &g_signal_tag))
	{
		perror("poller_add");
		poller_destroy(poller);
		return;
	}

	poller_event_t events[MAX_EVENTS];
	time_t last_purge = time(nullptr);
	time_t last_tick = last_purge;

	while (!(*shutdown_flag))
	{
		const int ready = poller_wait(poller, events, MAX_EVENTS, 1000);
		if (ready < 0)
		{
			if (errno == EINTR)
			{
				continue;
			}
			perror("poller_wait");
			break;
		}

		for (int i = 0; i < ready; i++)
		{
			void *tag = events[i].user_data;
			const unsigned int ev = events[i].events;

			if (tag == &g_signal_tag)
			{
				drain_signal_fd(signal_fd);
				continue;
			}
			if (tag == &g_listener_tag)
			{
				accept_clients(poller, server_fd);
				continue;
			}

			conn_t *c = (conn_t *)tag;
			if (!conn_is_live(c))
			{
				continue;
			}
			if ((ev & (POLLER_ERR | POLLER_HUP)) != 0 && (ev & POLLER_READ) == 0)
			{
				conn_close(poller, c);
				continue;
			}
			if ((ev & POLLER_READ) != 0)
			{
				conn_handle_read(poller, c);
				if (!conn_is_live(c))
				{
					continue;
				}
			}
			if ((ev & POLLER_WRITE) != 0 && conn_is_live(c))
			{
				conn_handle_write(poller, c);
			}
		}

		const time_t now = time(nullptr);
		if (now - last_tick >= 1)
		{
			run_housekeeping(poller, &last_purge);
			last_tick = now;
		}
	}

	for (size_t i = 0; i < MAX_CONNS; i++)
	{
		if (g_conns[i] != nullptr)
		{
			conn_close(poller, g_conns[i]);
		}
	}
	poller_destroy(poller);
}
