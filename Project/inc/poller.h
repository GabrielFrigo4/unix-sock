#ifndef POLLER_H
#define POLLER_H

#include <stdbool.h>
#include <stddef.h>

enum {
	POLLER_READ = 1u << 0,
	POLLER_WRITE = 1u << 1,
	POLLER_ERR = 1u << 2,
	POLLER_HUP = 1u << 3,
};

typedef struct poller_event
{
	int fd;
	unsigned int events;
	void *user_data;
} poller_event_t;

typedef struct poller poller_t;

/**
 * Cria um multiplexador de I/O nativo do SO (kqueue, epoll ou poll).
 */
[[nodiscard]] poller_t *poller_create(size_t capacity);

/**
 * Libera recursos do multiplexador de I/O.
 */
void poller_destroy(poller_t *p);

/**
 * Retorna o nome do backend ativo ("kqueue", "epoll" ou "poll").
 */
[[nodiscard]] const char *poller_backend_name(void);

/**
 * Registra um descritor para monitoramento de leitura/escrita.
 */
[[nodiscard]] bool poller_add(poller_t *p, int fd, unsigned int events, void *user_data);

/**
 * Atualiza a mascara de eventos e o ponteiro de contexto de um descritor.
 */
[[nodiscard]] bool poller_mod(poller_t *p, int fd, unsigned int events, void *user_data);

/**
 * Remove um descritor do multiplexador.
 */
bool poller_del(poller_t *p, int fd);

/**
 * Aguarda ate @p max_events eventos com timeout em milissegundos.
 * Retorna o numero de eventos prontos, 0 em timeout ou -1 em erro.
 */
[[nodiscard]] int poller_wait(
    poller_t *p, poller_event_t *out, int max_events, int timeout_ms
);

#endif
