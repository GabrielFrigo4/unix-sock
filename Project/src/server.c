#include "server.h"
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

enum { LISTEN_BACKLOG = 64 };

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
			server_fd = fd;
			break;
		}
		close(fd);
	}

	freeaddrinfo(res);

	if (server_fd < 0)
	{
		fprintf(stderr, "ERRO: Não foi possível escutar em %s:%u (%s)\n", ip != nullptr ? ip : "*", port, strerror(errno));
		return -1;
	}

	printf("Servidor HTTP/1.1 escutando em http://%s:%u/\n", ip != nullptr ? ip : "localhost", (unsigned int)port);
	return server_fd;
}
