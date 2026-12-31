# POSIX Socket (`game.gabrielfrigo.dev.br`)

Servidor HTTP/1.1 em **C23** com sockets POSIX (`poll()` + `fork()` + `flock()` + OpenSSL EVP/PBKDF2), persistência JSON atômica e frontend sem `innerHTML`, acompanhado de anotações de estudo sobre redes em [`Learn/`](Learn/README.md).

## Estrutura

- [`Project/`](Project/README.md): servidor HTTP/1.1 em C23, frontend em DOM API, testes antifrágeis em C + Python e scripts OpenRC para Alpine Linux.
- [`Learn/`](Learn/README.md): anotações técnicas sobre redes, TCP/IP, UDP, QUIC, Zero-Copy e Unix.

## Build e Testes

```sh
make -C Project build
make -C Project test
```

## Deploy (Alpine Linux + OpenRC + Caddy)

- Serviço OpenRC em `Project/deploy/openrc/game.initd` e `Project/deploy/openrc/game.confd` (escutando em `[::1]:35441` atrás do Caddy).
- Deploy atômico via `Project/scripts/deploy.py` (Python 3.11+ stdlib puro com `tarfile` + `ssh` nativo, staging atômico e rollback).
