const Config = {
	roomId: sessionStorage.getItem("sala"),
	playerName: sessionStorage.getItem("jogador"),
	playerSymbol: sessionStorage.getItem("simbolo"),
};

if (!Config.roomId || !Config.playerName || !Config.playerSymbol) {
	window.location.href = "/";
}

const UI = {
	roomLabel: document.getElementById("lblSala"),
	playerLabel: document.getElementById("lblJogador"),
	symbolLabel: document.getElementById("lblSimbolo"),
	statusBanner: document.getElementById("statusTurno"),
	cells: Array.from(document.querySelectorAll(".cell")),
	tempoBanner: document.getElementById("statusTempo"),
	tempoLabel: document.getElementById("lblTempo"),
	backBtn: document.getElementById("btnBackLobby"),
};

const State = {
	gameData: null,
	remainingSecs: 300,
	lastSyncMs: Date.now(),
	isUpdating: false,
	pollTimer: null,
	clockTimer: null,
};

const stopTimers = () => {
	if (State.pollTimer !== null) {
		clearInterval(State.pollTimer);
		State.pollTimer = null;
	}
	if (State.clockTimer !== null) {
		clearInterval(State.clockTimer);
		State.clockTimer = null;
	}
};

const renderGameOver = () => {
	stopTimers();
	UI.tempoBanner.style.display = "none";
	const { winner, players } = State.gameData;
	if (winner === "Empate") {
		UI.statusBanner.className = "status-banner empate";
		UI.statusBanner.textContent = "Deu Velha! (Empate)";
	} else if (winner === Config.playerSymbol) {
		UI.statusBanner.className = "status-banner vitoria";
		UI.statusBanner.textContent = `Vitória! Parabéns, ${Config.playerName}!`;
	} else {
		UI.statusBanner.className = "status-banner derrota";
		const winnerName = winner === "X" ? players.X : players.O;
		UI.statusBanner.textContent = `Derrota! Vitória de ${winnerName}.`;
	}
};

const updateInterface = () => {
	if (!State.gameData) return;

	UI.cells.forEach((cell, index) => {
		const value = State.gameData.board[index] || "";
		cell.textContent = value;
		cell.className = value ? `cell ${value}` : "cell";
		cell.disabled = Boolean(value || State.gameData.winner);
	});

	if (State.gameData.winner) {
		renderGameOver();
		return;
	}

	const isMyTurn = State.gameData.turn === Config.playerSymbol;
	UI.statusBanner.textContent = isMyTurn
		? "Sua vez de jogar!"
		: `Aguardando oponente (${State.gameData.turn})...`;
	UI.statusBanner.className = `status-banner ${isMyTurn ? "vez-ativa" : "vez-espera"}`;
};

const updateClock = () => {
	if (!State.gameData || State.gameData.winner) return;

	const elapsed = Math.floor((Date.now() - State.lastSyncMs) / 1000);
	const left = Math.max(0, State.remainingSecs - elapsed);
	const min = String(Math.floor(left / 60)).padStart(2, "0");
	const sec = String(left % 60).padStart(2, "0");
	UI.tempoLabel.textContent = `${min}:${sec}`;
	UI.tempoBanner.classList.toggle("urgente", left <= 60);
};

const syncState = (data) => {
	State.gameData = data;
	State.remainingSecs = typeof data.remainingSecs === "number" ? data.remainingSecs : 300;
	State.lastSyncMs = Date.now();
	updateInterface();
	updateClock();
};

const fetchServerState = async () => {
	if (State.isUpdating || document.hidden || State.gameData?.winner) return;
	try {
		const res = await fetch(`/api/rooms/${encodeURIComponent(Config.roomId)}`);
		if (res.status === 404) {
			stopTimers();
			UI.statusBanner.className = "status-banner derrota";
			UI.statusBanner.textContent = "Sala encerrada ou inexistente. Volte ao lobby.";
			return;
		}
		if (!res.ok) return;
		const data = await res.json();
		if (!State.isUpdating) syncState(data);
	} catch {
		UI.statusBanner.textContent = "Reconectando ao servidor...";
	}
};

const makeMove = async (index) => {
	if (
		State.isUpdating ||
		!State.gameData ||
		State.gameData.winner ||
		State.gameData.turn !== Config.playerSymbol ||
		State.gameData.board[index]
	) {
		return;
	}

	State.isUpdating = true;
	try {
		const res = await fetch(`/api/rooms/${encodeURIComponent(Config.roomId)}/move`, {
			method: "POST",
			headers: { "Content-Type": "application/json" },
			body: JSON.stringify({
				player: Config.playerName,
				symbol: Config.playerSymbol,
				cell: index,
			}),
		});
		const data = await res.json();
		if (res.ok) {
			syncState(data);
		} else {
			UI.statusBanner.textContent = data.error || "Jogada inválida.";
		}
	} catch {
		UI.statusBanner.textContent = "Erro de conexão ao enviar jogada.";
	} finally {
		State.isUpdating = false;
	}
};

document.addEventListener("DOMContentLoaded", () => {
	UI.roomLabel.textContent = Config.roomId;
	UI.playerLabel.textContent = Config.playerName;
	UI.symbolLabel.textContent = Config.playerSymbol;

	UI.cells.forEach((cell) => {
		cell.addEventListener("click", () => makeMove(Number(cell.dataset.cell)));
	});
	UI.backBtn.addEventListener("click", () => {
		stopTimers();
		window.location.href = "/";
	});

	State.clockTimer = setInterval(updateClock, 1000);
	State.pollTimer = setInterval(fetchServerState, 512);
	fetchServerState();
});
