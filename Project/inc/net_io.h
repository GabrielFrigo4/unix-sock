#ifndef NET_IO_H
#define NET_IO_H

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

/**
 * Configura um descritor de arquivo em modo nao-bloqueante (O_NONBLOCK).
 */
[[nodiscard]] bool net_set_nonblocking(int fd);

/**
 * Configura FD_CLOEXEC em um descritor de arquivo.
 */
[[nodiscard]] bool net_set_cloexec(int fd);

/**
 * Envia ate @p count bytes de @p in_fd a partir de @p offset para o socket @p out_fd.
 *
 * Usa sendfile() nativo no Linux/musl e no FreeBSD, com fallback POSIX
 * pread()/send() nos demais sistemas. Atualiza @p offset com os bytes enviados.
 * Retorna o numero de bytes enviados (>= 0), ou -1 em erro (EAGAIN/EWOULDBLOCK
 * indica que o socket voltara a aceitar dados posteriormente).
 */
[[nodiscard]] ssize_t net_sendfile(int out_fd, int in_fd, off_t *offset, size_t count);

/**
 * Retorna o nome do mecanismo de transferencia de arquivo ativo.
 */
[[nodiscard]] const char *net_sendfile_backend_name(void);

#endif
