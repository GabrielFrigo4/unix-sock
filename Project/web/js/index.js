const UI = {
	playerInput: document.getElementById("playerName"),
	createBtn: document.getElementById("btnCreateRoom"),
	roomList: document.getElementById("roomList"),
	feedback: document.getElementById("lobbyFeedback"),
};

const getPlayerName = () => UI.playerInput.value.trim().slice(0, 32);

const setFeedback = (msg) => {
	if (UI.feedback) UI.feedback.textContent = msg;
};

const renderRooms = (rooms) => {
	if (!Array.isArray(rooms) || rooms.length === 0) {
		const empty = document.createElement("div");
		empty.className = "empty-state";
		empty.textContent = "Nenhuma sala aberta. Crie uma!";
		UI.roomList.replaceChildren(empty);
		return;
	}

	const cards = rooms.map((room) => {
		const card = document.createElement("div");
		card.className = "room-card";

		const info = document.createElement("div");
		info.className = "room-info";

		const title = document.createElement("strong");
		title.textContent = `Sala: ${room.id}`;

		const players = document.createElement("small");
		players.textContent = `${room.player_x} `;

		const opp = document.createElement("span");
		opp.className = room.player_o ? "room-players" : "room-players waiting";
		opp.textContent = room.player_o ? `vs ${room.player_o}` : "Aguardando oponente...";
		players.appendChild(opp);

		info.append(title, document.createElement("br"), players);

		const joinBtn = document.createElement("button");
		joinBtn.type = "button";
		joinBtn.className = "btn-join";
		joinBtn.dataset.roomId = room.id;
		joinBtn.textContent = "Entrar";

		card.append(info, joinBtn);
		return card;
	});

	UI.roomList.replaceChildren(...cards);
};

let isFetching = false;

const fetchRooms = async () => {
	if (isFetching || document.hidden) return;
	isFetching = true;
	try {
		const res = await fetch("/api/rooms");
		if (!res.ok) return;
		renderRooms(await res.json());
	} catch {
		setFeedback("Sem conexão com o servidor.");
	} finally {
		isFetching = false;
	}
};

const createRoom = async () => {
	const player = getPlayerName();
	if (!player) {
		setFeedback("Digite seu nickname antes de criar uma sala.");
		UI.playerInput.focus();
		return;
	}
	setFeedback("");
	try {
		const res = await fetch("/api/rooms", {
			method: "POST",
			headers: { "Content-Type": "application/json" },
			body: JSON.stringify({ player }),
		});
		const data = await res.json();
		if (!res.ok) {
			setFeedback(data.error || "Erro ao criar sala.");
			return;
		}
		sessionStorage.setItem("sala", data.room_id);
		sessionStorage.setItem("jogador", player);
		sessionStorage.setItem("simbolo", data.symbol);
		window.location.href = "sala";
	} catch {
		setFeedback("Erro de conexão ao criar sala.");
	}
};

const joinRoom = async (roomId) => {
	const player = getPlayerName();
	if (!player) {
		setFeedback("Digite seu nickname antes de entrar.");
		UI.playerInput.focus();
		return;
	}
	setFeedback("");
	try {
		const res = await fetch(`/api/rooms/${encodeURIComponent(roomId)}/join`, {
			method: "POST",
			headers: { "Content-Type": "application/json" },
			body: JSON.stringify({ player }),
		});
		const data = await res.json();
		if (!res.ok) {
			setFeedback(data.error || "Erro ao entrar na sala.");
			return;
		}
		sessionStorage.setItem("sala", roomId);
		sessionStorage.setItem("jogador", player);
		sessionStorage.setItem("simbolo", data.symbol);
		window.location.href = "sala";
	} catch {
		setFeedback("Erro de conexão ao entrar na sala.");
	}
};

document.addEventListener("DOMContentLoaded", () => {
	UI.createBtn.addEventListener("click", createRoom);
	UI.roomList.addEventListener("click", (event) => {
		const btn = event.target.closest("button[data-room-id]");
		if (btn) joinRoom(btn.dataset.roomId);
	});
	fetchRooms();
	setInterval(fetchRooms, 1024);
});
