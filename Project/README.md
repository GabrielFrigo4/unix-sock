# Servidor HTTP/1.1 em C23 (Jogo da Velha V2)

Backend minimalista em C23 sem frameworks web:

- **Event loop nativo nao-bloqueante** (`inc/poller.h`, `src/poller.c`): seleciona `kqueue` (FreeBSD/macOS/OpenBSD/NetBSD), `epoll` (Linux glibc e Alpine `musl`) ou `poll` (fallback POSIX).
- **Server-Sent Events (SSE) em tempo real**: endpoint `GET /api/rooms/<id>/events` com broadcast imediato em `join`, `move` e `reset` e heartbeat periodico. Frontend `web/js/sala.js` usa `EventSource` com reconexao automatica e fallback gracioso.
- **Zero-copy para estaticos** (`inc/net_io.h`, `src/net_io.c`): `sendfile()` nativo no Linux/musl e no FreeBSD, com fallback POSIX `pread()`/`send()`.
- **Persistencia e seguranca**: JSON atomico (`fcntl` + `mkstemp` + `fsync` + `rename`), self-pipe para `SIGINT`/`SIGTERM`, autenticacao HMAC-SHA256 + PBKDF2 e compatibilidade Alpine `musl`.

## Limites e Contratos

- Conexoes simultaneas no event loop: `MAX_CONNS = 256`
- Salas simultaneas: `MAX_ROOMS = 16`
- Expiracao por inatividade/TTL: `ROOM_DURATION_SECS = 300` (5 minutos)
- Grace period pos-partida: `ROOM_GRACE_PERIOD_SECS = 10` (baseado em `finishedAt`)
- Payload maximo: `MAX_PAYLOAD_SIZE = 1 MiB` (retorna `413 Payload Too Large`)
- Credenciais administrativas obrigatorias via `ADMIN_USER` e `ADMIN_PASS` (falha fechada sem env vars)

## Execucao Local

```sh
make build
make test
ADMIN_USER=admin ADMIN_PASS=senha-forte ./game
```

## Deploy Portavel e Container Alpine

O antigo `update-server.sh` foi substituido por `scripts/deploy.py` (Python 3.11+ stdlib puro com `tarfile` + `ssh` nativo, staging atomico e rollback), compativel com Windows, Linux e FreeBSD:

```sh
PERSONAL_SERVER_IP=1.2.3.4 make deploy
# Teste sem envio remoto:
python3 scripts/deploy.py --dry-run game web
```

Para construir a imagem Alpine Linux (`musl`, usuario nao-root):

```sh
docker build -f deploy/Containerfile.alpine -t posix-socket-game .
```
