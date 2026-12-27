#include "main.h"
#include "api.h"
#include "net_io.h"
#include "server.h"
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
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

static bool setup_signals(void)
{
	if (pipe(g_signal_pipe) != 0)
	{
		return false;
	}
	if (!net_set_nonblocking(g_signal_pipe[0]) || !net_set_cloexec(g_signal_pipe[0]) ||
	    !net_set_nonblocking(g_signal_pipe[1]) || !net_set_cloexec(g_signal_pipe[1]))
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
	if (sigaction(SIGINT, &sa, nullptr) != 0 || sigaction(SIGTERM, &sa, nullptr) != 0)
	{
		return false;
	}
	return true;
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
		close(g_signal_pipe[0]);
		close(g_signal_pipe[1]);
		return EXIT_FAILURE;
	}

	server_run(server_fd, g_signal_pipe[0], &g_shutdown_requested);

	close(server_fd);
	close(g_signal_pipe[0]);
	close(g_signal_pipe[1]);
	printf("Servidor encerrado de forma limpa.\n");
	return EXIT_SUCCESS;
}
