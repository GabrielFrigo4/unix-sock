const UI = {
	loginOverlay: document.getElementById("loginOverlay"),
	loginForm: document.getElementById("loginForm"),
	adminUser: document.getElementById("adminUser"),
	adminPass: document.getElementById("adminPass"),
	btnLogin: document.getElementById("btnLogin"),
	loginError: document.getElementById("loginError"),
	fileList: document.getElementById("fileList"),
	newFileName: document.getElementById("newFileName"),
	btnNew: document.getElementById("btnNew"),
	currentFileLabel: document.getElementById("currentFileLabel"),
	fileContent: document.getElementById("fileContent"),
	btnSave: document.getElementById("btnSave"),
	btnDelete: document.getElementById("btnDelete"),
	statusMsg: document.getElementById("statusMsg"),
};

const State = {
	token: sessionStorage.getItem("admin_token") || "",
	currentFile: "",
	pollTimer: null,
	statusTimer: null,
	isRefreshing: false,
};

const authHeaders = () => (State.token ? { Authorization: `Bearer ${State.token}` } : {});

const showStatus = (msg) => {
	if (State.statusTimer !== null) clearTimeout(State.statusTimer);
	UI.statusMsg.textContent = msg;
	State.statusTimer = setTimeout(() => {
		UI.statusMsg.textContent = "";
		State.statusTimer = null;
	}, 3000);
};

const stopPolling = () => {
	if (State.pollTimer !== null) {
		clearInterval(State.pollTimer);
		State.pollTimer = null;
	}
};

const requireLogin = (message = "") => {
	State.token = "";
	sessionStorage.removeItem("admin_token");
	stopPolling();
	UI.loginOverlay.style.display = "flex";
	UI.loginError.textContent = message;
};

const renderFileList = (files) => {
	if (!Array.isArray(files) || files.length === 0) {
		const li = document.createElement("li");
		li.textContent = "Nenhum arquivo encontrado";
		UI.fileList.replaceChildren(li);
		return;
	}

	const items = files.map((file) => {
		const li = document.createElement("li");
		li.dataset.file = file;
		li.textContent = file;
		if (file === State.currentFile) li.classList.add("active");
		return li;
	});
	UI.fileList.replaceChildren(...items);
};

const refreshFileList = async () => {
	if (!State.token || State.isRefreshing || document.hidden) return;
	State.isRefreshing = true;
	try {
		const res = await fetch("/api/files", { headers: authHeaders() });
		if (res.status === 401) {
			requireLogin("Sessão expirada. Faça login novamente.");
			return;
		}
		if (!res.ok) return;
		renderFileList(await res.json());
	} catch {
		showStatus("Erro ao listar arquivos.");
	} finally {
		State.isRefreshing = false;
	}
};

const openFile = async (fileName) => {
	if (!State.token) return;
	try {
		const res = await fetch(`/api/data/${encodeURIComponent(fileName)}`, {
			headers: authHeaders(),
		});
		if (res.status === 401) {
			requireLogin("Sessão expirada.");
			return;
		}
		if (!res.ok) {
			showStatus("Falha ao abrir arquivo.");
			return;
		}
		const content = await res.text();
		State.currentFile = fileName;
		UI.currentFileLabel.textContent = fileName;
		UI.fileContent.value = content;
		UI.fileContent.disabled = false;
		UI.btnSave.disabled = false;
		UI.btnDelete.disabled = false;
		await refreshFileList();
	} catch {
		showStatus("Erro de rede ao abrir arquivo.");
	}
};

const saveCurrentFile = async () => {
	if (!State.token || !State.currentFile) return;
	UI.btnSave.disabled = true;
	UI.btnSave.textContent = "Salvando...";
	try {
		const res = await fetch(`/api/data/${encodeURIComponent(State.currentFile)}`, {
			method: "PUT",
			headers: { ...authHeaders(), "Content-Type": "text/plain; charset=utf-8" },
			body: UI.fileContent.value,
		});
		if (res.status === 401) {
			requireLogin("Sessão expirada.");
			return;
		}
		showStatus(res.ok ? "Arquivo salvo." : "Falha ao salvar arquivo.");
	} catch {
		showStatus("Erro de conexão ao salvar.");
	} finally {
		UI.btnSave.disabled = false;
		UI.btnSave.textContent = "Salvar";
	}
};

const createNewFile = async () => {
	const name = UI.newFileName.value.trim();
	if (!State.token || !name) return;
	try {
		const res = await fetch(`/api/data/${encodeURIComponent(name)}`, {
			method: "POST",
			headers: { ...authHeaders(), "Content-Type": "text/plain; charset=utf-8" },
			body: "",
		});
		if (res.status === 401) {
			requireLogin("Sessão expirada.");
			return;
		}
		if (!res.ok) {
			showStatus("Nome inválido ou falha ao criar.");
			return;
		}
		UI.newFileName.value = "";
		await openFile(name);
	} catch {
		showStatus("Erro de rede ao criar arquivo.");
	}
};

const deleteCurrentFile = async () => {
	if (!State.token || !State.currentFile) return;
	UI.btnDelete.disabled = true;
	try {
		const res = await fetch(`/api/data/${encodeURIComponent(State.currentFile)}`, {
			method: "DELETE",
			headers: authHeaders(),
		});
		if (res.status === 401) {
			requireLogin("Sessão expirada.");
			return;
		}
		if (!res.ok) {
			showStatus("Falha ao excluir arquivo.");
			return;
		}
		State.currentFile = "";
		UI.currentFileLabel.textContent = "Nenhum arquivo selecionado";
		UI.fileContent.value = "";
		UI.fileContent.disabled = true;
		UI.btnSave.disabled = true;
		showStatus("Arquivo excluído.");
		await refreshFileList();
	} catch {
		showStatus("Erro de conexão ao excluir.");
	} finally {
		UI.btnDelete.disabled = !State.currentFile;
	}
};

const startSession = () => {
	UI.loginOverlay.style.display = "none";
	UI.loginError.textContent = "";
	refreshFileList();
	stopPolling();
	State.pollTimer = setInterval(refreshFileList, 2048);
};

document.addEventListener("DOMContentLoaded", () => {
	UI.loginForm.addEventListener("submit", async (event) => {
		event.preventDefault();
		UI.btnLogin.disabled = true;
		UI.loginError.textContent = "";
		try {
			const res = await fetch("/api/auth/login", {
				method: "POST",
				headers: { "Content-Type": "application/json" },
				body: JSON.stringify({
					username: UI.adminUser.value.trim(),
					password: UI.adminPass.value,
				}),
			});
			const data = await res.json();
			if (!res.ok || !data.token) {
				UI.loginError.textContent = data.error || "Credenciais inválidas.";
				return;
			}
			State.token = data.token;
			sessionStorage.setItem("admin_token", State.token);
			UI.adminPass.value = "";
			startSession();
		} catch {
			UI.loginError.textContent = "Erro de conexão.";
		} finally {
			UI.btnLogin.disabled = false;
		}
	});

	UI.fileList.addEventListener("click", (event) => {
		const li = event.target.closest("li[data-file]");
		if (li) openFile(li.dataset.file);
	});
	UI.btnSave.addEventListener("click", saveCurrentFile);
	UI.btnNew.addEventListener("click", createNewFile);
	UI.btnDelete.addEventListener("click", deleteCurrentFile);

	if (State.token) {
		startSession();
	} else {
		requireLogin();
	}
});
