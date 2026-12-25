# Servidor HTTP/1.1 em C23 (Jogo da Velha)

Backend minimalista em C23 sem frameworks web: `socket`/`poll`/`fork` com limite de workers (`MAX_WORKERS = 64`), self-pipe para `SIGINT`/`SIGTERM`, persistência JSON atômica (`flock` + `mkstemp` + `fsync` + `rename`) e autenticação HMAC-SHA256 + PBKDF2.

## Limites e Contratos

- Salas simultâneas: `MAX_ROOMS = 16`
- Expiração por inatividade/TTL: `ROOM_DURATION_SECS = 300` (5 minutos)
- Grace period pós-partida: `ROOM_GRACE_PERIOD_SECS = 10` (baseado em `finishedAt`)
- Payload máximo: `MAX_PAYLOAD_SIZE = 1 MiB` (retorna `413 Payload Too Large`)
- Credenciais administrativas obrigatórias via `ADMIN_USER` e `ADMIN_PASS` (falha fechada sem env vars)

## Execução Local

```sh
make build
make test
ADMIN_USER=admin ADMIN_PASS=senha-forte ./game
```
