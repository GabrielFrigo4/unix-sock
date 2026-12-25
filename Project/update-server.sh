#!/usr/bin/env sh
set -eu

SRC="${1:-}"
if [ -z "${SRC}" ] || [ ! -e "${SRC}" ]; then
	printf 'Uso: %s <arquivo_ou_diretorio>
' "$0" >&2
	exit 1
fi

SERVER_IP="${PERSONAL_SERVER_IP:?Defina PERSONAL_SERVER_IP}"
SERVER_USER="${PERSONAL_SERVER_USER:-alpine}"
APP_DIR="${GAME_APP_DIR:-/opt/game}"
KEY="${PERSONAL_SERVER_KEY:-}"
NAME="$(basename "${SRC}")"
STAMP="$(date -u +%Y%m%d%H%M%S)-$$"
STAGE="${APP_DIR}/.stage-${NAME}-${STAMP}"
BACKUP="${APP_DIR}/.bak-${NAME}-${STAMP}"

SSH_OPTS="-o BatchMode=yes -o StrictHostKeyChecking=accept-new"
if [ -n "${KEY}" ] && [ -f "${KEY}" ]; then
	chmod 0600 "${KEY}" 2> "/dev/null" || true
	SSH_OPTS="${SSH_OPTS} -i ${KEY}"
fi

TARGET="${SERVER_USER}@${SERVER_IP}"

tar -C "$(dirname "${SRC}")" -czf - "${NAME}" | ssh ${SSH_OPTS} "${TARGET}" "
	set -eu
	mkdir -p '${APP_DIR}' '${STAGE}'
	tar -xzf - -C '${STAGE}'
	if [ -e '${APP_DIR}/${NAME}' ]; then
		mv '${APP_DIR}/${NAME}' '${BACKUP}'
	fi
	if ! mv '${STAGE}/${NAME}' '${APP_DIR}/${NAME}'; then
		[ -e '${BACKUP}' ] && mv '${BACKUP}' '${APP_DIR}/${NAME}'
		rm -rf '${STAGE}'
		exit 1
	fi
	rm -rf '${STAGE}' '${BACKUP}'
"
