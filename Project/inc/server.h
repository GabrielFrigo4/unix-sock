#ifndef SERVER_H
#define SERVER_H

#include <signal.h>
#include <stdint.h>

typedef enum ip_mode
{
	IP_MODE_IPV4_ONLY,
	IP_MODE_IPV6_ONLY,
	IP_MODE_DUAL_STACK
} ip_mode_t;

[[nodiscard]] int server_init(const char *ip, uint16_t port, ip_mode_t mode);

/**
 * Executa o event loop nao-bloqueante baseado em poller (kqueue/epoll/poll)
 * com suporte a SSE persistente e envio zero-copy de arquivos estaticos.
 */
void server_run(int server_fd, int signal_fd, volatile sig_atomic_t *shutdown_flag);

#endif
