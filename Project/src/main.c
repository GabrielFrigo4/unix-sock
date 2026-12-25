#include "main.h"
#include "api.h"
#include "game.h"
#include "http.h"
#include "server.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

static int g_signal_pipe[2] = {-1, -1};
static volatile sig_atomic_t g_shutdown_requested = 0;

static void signal_handler(int sig)
{
	if (sig == SIGINT || sig == SIGTERM)
	{
		g_shutdown_requested = 1;
	}
	const unsigned char byte = (unsigned char)sig;
	const ssize_t ignored = write(g_signal_pipe[1], &byte, 1);
	(void)ignored;
}

static bool configure_fd_flags(int fd)
{
	const int flags = fcntl(fd, F_GETFL, 0);
	if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0)
	{
		return false;
	}
	const int fd_flags = fcntl(fd, F_GETFD, 0);
	if (fd_flags < 0 || fcntl(fd, F_SETFD, fd_flags | FD_CLOEXEC) < 0)
	{
		return false;
	}
	return true;
}

static bool setup_signals(void)
{
	if (pipe(g_signal_pipe) != 0)
	{
		return false;
	}
	if (!configure_fd_flags(g_signal_pipe[0]) || !configure_fd_flags(g_signal_pipe[1]))
	{
		close(g_signal_pipe[0]);
		close(g_signal_pipe[1]);
		return false;
	}

	struct sigaction ignore_sa = {.sa_handler = SIG_IGN};
	sigemptyset(&ignore_sa.sa_mask);
	if (sigaction(SIGPIPE, &ignore_sa, nullptr) != 0)
	{
		return false;
	}

	struct sigaction sa = {.sa_handler = signal_handler, .sa_flags = SA_RESTART};
	sigemptyset(&sa.sa_mask);
	if (sigaction(SIGINT, &sa, nullptr) != 0 || sigaction(SIGTERM, &sa, nullptr) != 0 ||
	    sigaction(SIGCHLD, &sa, nullptr) != 0)
	{
		return false;
	}
	return true;
}

static size_t reap_children(size_t active_children)
{
	while (waitpid(-1, nullptr, WNOHANG) > 0)
	{
		if (active_children > 0)
		{
			active_children--;
		}
	}
	return active_children;
}

static void drain_signal_pipe(void)
{
	unsigned char buf[32];
	while (read(g_signal_pipe[0], buf, sizeof(buf)) > 0)
	{
	}
}

static uint16_t resolve_port(void)
{
	const char *env_port = getenv("PORT");
	if (env_port == nullptr || env_port[0] == '\0')
	{
		return DEFAULT_PORT;
	}
	char *end = nullptr;
	const unsigned long val = strtoul(env_port, &end, 10);
	if (end == env_port || *end != '\0' || val == 0 || val > 65535)
	{
		return DEFAULT_PORT;
	}
	return (uint16_t)val;
}

int main(void)
{
	setvbuf(stdout, nullptr, _IOLBF, 0);
	setvbuf(stderr, nullptr, _IOLBF, 0);

	if (!setup_signals())
	{
		perror("setup_signals");
		return EXIT_FAILURE;
	}
	if (!api_init())
	{
		return EXIT_FAILURE;
	}

	const char *bind_ip = getenv("BIND_IP");
	if (bind_ip == nullptr || bind_ip[0] == '\0')
	{
		bind_ip = DEFAULT_BIND_IP;
	}
	const uint16_t port = resolve_port();

	const int server_fd = server_init(bind_ip, port, IP_MODE_DUAL_STACK);
	if (server_fd < 0)
	{
		return EXIT_FAILURE;
	}

	struct pollfd fds[2] = {
	    {.fd = server_fd, .events = POLLIN},
	    {.fd = g_signal_pipe[0], .events = POLLIN},
	};

	size_t active_children = 0;

	while (!g_shutdown_requested)
	{
		const int ready = poll(fds, 2, 5000);
		if (ready < 0)
		{
			if (errno == EINTR)
			{
				active_children = reap_children(active_children);
				continue;
			}
			perror("poll");
			break;
		}

		if (ready == 0)
		{
			active_children = reap_children(active_children);
			game_purge_expired();
			continue;
		}

		if ((fds[1].revents & POLLIN) != 0)
		{
			drain_signal_pipe();
			active_children = reap_children(active_children);
			if (g_shutdown_requested)
			{
				break;
			}
		}

		if ((fds[0].revents & POLLIN) != 0)
		{
			struct sockaddr_storage client_addr;
			socklen_t client_len = sizeof(client_addr);
			const int client_fd = accept(server_fd, (struct sockaddr *)&client_addr, &client_len);
			if (client_fd < 0)
			{
				if (errno == EINTR || errno == ECONNABORTED || errno == EAGAIN)
				{
					continue;
				}
				perror("accept");
				continue;
			}

			active_children = reap_children(active_children);
			if (active_children >= MAX_WORKERS)
			{
				http_send_status(client_fd, HTTP_STATUS_SERVICE_UNAVAILABLE, false);
				close(client_fd);
				continue;
			}

			const pid_t pid = fork();
			if (pid < 0)
			{
				http_send_status(client_fd, HTTP_STATUS_SERVICE_UNAVAILABLE, false);
				close(client_fd);
			}
			else if (pid == 0)
			{
				close(server_fd);
				close(g_signal_pipe[0]);
				close(g_signal_pipe[1]);
				http_handle_client(client_fd);
				close(client_fd);
				_exit(EXIT_SUCCESS);
			}
			else
			{
				close(client_fd);
				active_children++;
			}
		}
	}

	close(server_fd);
	close(g_signal_pipe[0]);
	close(g_signal_pipe[1]);
	while (waitpid(-1, nullptr, 0) > 0)
	{
	}
	printf("Servidor encerrado de forma limpa.\n");
	return EXIT_SUCCESS;
}
