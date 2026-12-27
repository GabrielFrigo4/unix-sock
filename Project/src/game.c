#include "game.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char DATA_DIR[] = "./data";
static const char LOCK_FILE[] = "./data/.rooms.lock";
enum { PATH_BUF = 160 };
enum { FILE_BUF = 2048 };

static const size_t WIN_PATTERNS[8][3] = {
    {0, 1, 2}, {3, 4, 5}, {6, 7, 8}, {0, 3, 6}, {1, 4, 7}, {2, 5, 8}, {0, 4, 8}, {2, 4, 6},
};

bool game_ensure_data_dir(void)
{
	if (mkdir(DATA_DIR, 0755) == 0 || errno == EEXIST)
	{
		return true;
	}
	return false;
}

#ifndef LOCK_EX
#define LOCK_EX F_WRLCK
#endif
#ifndef LOCK_SH
#define LOCK_SH F_RDLCK
#endif
#ifndef LOCK_UN
#define LOCK_UN F_UNLCK
#endif

static int acquire_data_lock(int lock_op)
{
	if (!game_ensure_data_dir())
	{
		return -1;
	}
	const int fd = open(LOCK_FILE, O_CREAT | O_RDWR | O_CLOEXEC, 0644);
	if (fd < 0)
	{
		return -1;
	}
	struct flock fl = {
	    .l_type = (short)lock_op,
	    .l_whence = SEEK_SET,
	    .l_start = 0,
	    .l_len = 0,
	};
	while (fcntl(fd, F_SETLKW, &fl) < 0)
	{
		if (errno != EINTR)
		{
			close(fd);
			return -1;
		}
	}
	return fd;
}

static void release_data_lock(int fd)
{
	if (fd >= 0)
	{
		struct flock fl = {
		    .l_type = F_UNLCK,
		    .l_whence = SEEK_SET,
		    .l_start = 0,
		    .l_len = 0,
		};
		(void)fcntl(fd, F_SETLK, &fl);
		close(fd);
	}
}

bool game_is_valid_room_id(const char *room_id)
{
	if (room_id == nullptr)
	{
		return false;
	}
	for (size_t i = 0; i < ROOM_ID_SIZE - 1; i++)
	{
		const unsigned char ch = (unsigned char)room_id[i];
		if (!(isupper(ch) || isdigit(ch)))
		{
			return false;
		}
	}
	return room_id[ROOM_ID_SIZE - 1] == '\0';
}

bool game_json_append_escaped(char *out, size_t cap, size_t *offset, const char *src)
{
	if (out == nullptr || offset == nullptr || src == nullptr || *offset >= cap)
	{
		return false;
	}

	for (const unsigned char *p = (const unsigned char *)src; *p != '\0'; p++)
	{
		const char *esc = nullptr;
		char unicode_buf[7];
		if (*p == '"')
		{
			esc = "\\\"";
		}
		else if (*p == '\\')
		{
			esc = "\\\\";
		}
		else if (*p == '\b')
		{
			esc = "\\b";
		}
		else if (*p == '\f')
		{
			esc = "\\f";
		}
		else if (*p == '\n')
		{
			esc = "\\n";
		}
		else if (*p == '\r')
		{
			esc = "\\r";
		}
		else if (*p == '\t')
		{
			esc = "\\t";
		}
		else if (*p < 0x20)
		{
			snprintf(unicode_buf, sizeof(unicode_buf), "\\u%04x", (unsigned int)*p);
			esc = unicode_buf;
		}

		if (esc != nullptr)
		{
			const size_t elen = strlen(esc);
			if (*offset + elen >= cap)
			{
				return false;
			}
			memcpy(out + *offset, esc, elen);
			*offset += elen;
		}
		else
		{
			if (*offset + 1 >= cap)
			{
				return false;
			}
			out[(*offset)++] = (char)*p;
		}
	}
	out[*offset] = '\0';
	return true;
}

static bool append_raw(char *out, size_t cap, size_t *offset, const char *text)
{
	const size_t len = strlen(text);
	if (*offset + len >= cap)
	{
		return false;
	}
	memcpy(out + *offset, text, len);
	*offset += len;
	out[*offset] = '\0';
	return true;
}

static void build_filepath(char *out, size_t out_size, const char *room_id)
{
	snprintf(out, out_size, "%s/sala_%s.json", DATA_DIR, room_id);
}

static char symbol_to_char(game_symbol_t sym)
{
	if (sym == SYMBOL_X)
	{
		return 'X';
	}
	if (sym == SYMBOL_O)
	{
		return 'O';
	}
	return '\0';
}

static game_symbol_t char_to_symbol(char c)
{
	if (c == 'X')
	{
		return SYMBOL_X;
	}
	if (c == 'O')
	{
		return SYMBOL_O;
	}
	return SYMBOL_NONE;
}

static const char *find_json_value(const char *json, const char *key)
{
	char pattern[64];
	const int n = snprintf(pattern, sizeof(pattern), "\"%s\"", key);
	if (n <= 0 || (size_t)n >= sizeof(pattern))
	{
		return nullptr;
	}
	const char *pos = strstr(json, pattern);
	if (pos == nullptr)
	{
		return nullptr;
	}
	pos += (size_t)n;
	while (*pos == ' ' || *pos == '\t' || *pos == '\n' || *pos == '\r')
	{
		pos++;
	}
	if (*pos != ':')
	{
		return nullptr;
	}
	pos++;
	while (*pos == ' ' || *pos == '\t' || *pos == '\n' || *pos == '\r')
	{
		pos++;
	}
	return pos;
}

static bool parse_json_string_at(const char *pos, char *out, size_t out_size)
{
	if (pos == nullptr || *pos != '"' || out == nullptr || out_size == 0)
	{
		return false;
	}
	pos++;
	size_t i = 0;
	while (*pos != '\0' && *pos != '"')
	{
		char ch = *pos++;
		if (ch == '\\')
		{
			if (*pos == '\0')
			{
				return false;
			}
			const char esc = *pos++;
			switch (esc)
			{
			case '"':
			case '\\':
			case '/':
				ch = esc;
				break;
			case 'b':
				ch = '\b';
				break;
			case 'f':
				ch = '\f';
				break;
			case 'n':
				ch = '\n';
				break;
			case 'r':
				ch = '\r';
				break;
			case 't':
				ch = '\t';
				break;
			default:
				ch = esc;
				break;
			}
		}
		if (i + 1 < out_size)
		{
			out[i++] = ch;
		}
	}
	if (*pos != '"')
	{
		return false;
	}
	out[i] = '\0';
	return true;
}

static bool json_extract_string(const char *json, const char *key, char *out, size_t out_size)
{
	return parse_json_string_at(find_json_value(json, key), out, out_size);
}

static bool json_extract_nullable_string(
    const char *json, const char *key, char *out, size_t out_size, bool *is_null
)
{
	const char *pos = find_json_value(json, key);
	if (pos == nullptr)
	{
		return false;
	}
	if (strncmp(pos, "null", 4) == 0)
	{
		*is_null = true;
		out[0] = '\0';
		return true;
	}
	*is_null = false;
	return parse_json_string_at(pos, out, out_size);
}

static bool json_extract_int64(const char *json, const char *key, int64_t *out)
{
	const char *pos = find_json_value(json, key);
	if (pos == nullptr)
	{
		return false;
	}
	if (!isdigit((unsigned char)*pos) && *pos != '-')
	{
		return false;
	}
	errno = 0;
	char *end = nullptr;
	const long long val = strtoll(pos, &end, 10);
	if (errno != 0 || end == pos)
	{
		return false;
	}
	*out = (int64_t)val;
	return true;
}

static bool parse_board(const char *json, char board[BOARD_SIZE])
{
	const char *pos = find_json_value(json, "board");
	if (pos == nullptr || *pos != '[')
	{
		return false;
	}
	pos++;
	for (size_t i = 0; i < BOARD_SIZE; i++)
	{
		while (*pos == ' ' || *pos == ',' || *pos == '\t' || *pos == '\n' || *pos == '\r')
		{
			pos++;
		}
		if (*pos != '"')
		{
			return false;
		}
		pos++;
		if (*pos == '"')
		{
			board[i] = '\0';
			pos++;
		}
		else if ((*pos == 'X' || *pos == 'O') && pos[1] == '"')
		{
			board[i] = *pos;
			pos += 2;
		}
		else
		{
			return false;
		}
	}
	return true;
}

static bool load_room_unlocked(const char *room_id, game_room_t *room)
{
	char filepath[PATH_BUF];
	build_filepath(filepath, sizeof(filepath), room_id);

	FILE *f = fopen(filepath, "rb");
	if (f == nullptr)
	{
		return false;
	}

	char buf[FILE_BUF];
	const size_t n = fread(buf, 1, sizeof(buf) - 1, f);
	fclose(f);
	buf[n] = '\0';

	memset(room, 0, sizeof(*room));
	if (!parse_board(buf, room->board))
	{
		return false;
	}

	char turn_str[4] = {0};
	if (!json_extract_string(buf, "turn", turn_str, sizeof(turn_str)))
	{
		return false;
	}
	room->turn = char_to_symbol(turn_str[0]);
	if (room->turn == SYMBOL_NONE)
	{
		return false;
	}

	const char *players_pos = find_json_value(buf, "players");
	if (players_pos == nullptr || *players_pos != '{')
	{
		return false;
	}
	if (!json_extract_string(players_pos, "X", room->player_x, sizeof(room->player_x)))
	{
		return false;
	}

	bool o_null = false;
	if (!json_extract_nullable_string(
	        players_pos, "O", room->player_o, sizeof(room->player_o), &o_null
	    ))
	{
		return false;
	}
	if (o_null)
	{
		room->player_o[0] = '\0';
	}

	bool winner_null = false;
	char winner_str[16] = {0};
	if (!json_extract_nullable_string(buf, "winner", winner_str, sizeof(winner_str), &winner_null))
	{
		return false;
	}
	if (winner_null)
	{
		room->winner = SYMBOL_NONE;
		room->is_draw = false;
	}
	else if (strcmp(winner_str, "Empate") == 0)
	{
		room->winner = SYMBOL_NONE;
		room->is_draw = true;
	}
	else
	{
		room->winner = char_to_symbol(winner_str[0]);
		room->is_draw = false;
	}

	int64_t created_ts = 0;
	if (!json_extract_int64(buf, "createdAt", &created_ts))
	{
		return false;
	}
	room->created_at = (time_t)created_ts;

	int64_t finished_ts = 0;
	if (json_extract_int64(buf, "finishedAt", &finished_ts) && finished_ts > 0)
	{
		room->finished_at = (time_t)finished_ts;
	}
	else
	{
		room->finished_at = 0;
	}
	return true;
}

static bool serialize_room(const game_room_t *room, char *out, size_t out_size)
{
	size_t off = 0;
	out[0] = '\0';

	if (!append_raw(out, out_size, &off, "{\"board\":["))
	{
		return false;
	}
	for (size_t i = 0; i < BOARD_SIZE; i++)
	{
		if (i > 0 && !append_raw(out, out_size, &off, ","))
		{
			return false;
		}
		if (room->board[i] == '\0')
		{
			if (!append_raw(out, out_size, &off, "\"\""))
			{
				return false;
			}
		}
		else
		{
			char cell_str[4] = {'"', room->board[i], '"', '\0'};
			if (!append_raw(out, out_size, &off, cell_str))
			{
				return false;
			}
		}
	}

	const char *turn_str = (room->turn == SYMBOL_X) ? "X" : "O";
	if (!append_raw(out, out_size, &off, "],\"turn\":\"") ||
	    !append_raw(out, out_size, &off, turn_str) ||
	    !append_raw(out, out_size, &off, "\",\"players\":{\"X\":\"") ||
	    !game_json_append_escaped(out, out_size, &off, room->player_x) ||
	    !append_raw(out, out_size, &off, "\",\"O\":"))
	{
		return false;
	}

	if (room->player_o[0] == '\0')
	{
		if (!append_raw(out, out_size, &off, "null"))
		{
			return false;
		}
	}
	else
	{
		if (!append_raw(out, out_size, &off, "\"") ||
		    !game_json_append_escaped(out, out_size, &off, room->player_o) ||
		    !append_raw(out, out_size, &off, "\""))
		{
			return false;
		}
	}

	if (!append_raw(out, out_size, &off, "},\"winner\":"))
	{
		return false;
	}
	if (room->is_draw)
	{
		if (!append_raw(out, out_size, &off, "\"Empate\""))
		{
			return false;
		}
	}
	else if (room->winner != SYMBOL_NONE)
	{
		char wbuf[4] = {'"', symbol_to_char(room->winner), '"', '\0'};
		if (!append_raw(out, out_size, &off, wbuf))
		{
			return false;
		}
	}
	else
	{
		if (!append_raw(out, out_size, &off, "null"))
		{
			return false;
		}
	}

	const time_t now = time(nullptr);
	time_t remaining = ROOM_DURATION_SECS - (now - room->created_at);
	if (remaining < 0)
	{
		remaining = 0;
	}

	char tail[128];
	const int n = snprintf(
	    tail,
	    sizeof(tail),
	    ",\"createdAt\":%lld,\"finishedAt\":%lld,\"remainingSecs\":%lld}",
	    (long long)room->created_at,
	    (long long)room->finished_at,
	    (long long)remaining
	);
	if (n <= 0 || (size_t)n >= sizeof(tail))
	{
		return false;
	}
	return append_raw(out, out_size, &off, tail);
}

static bool write_all_fd(int fd, const char *buf, size_t len)
{
	size_t written = 0;
	while (written < len)
	{
		const ssize_t n = write(fd, buf + written, len - written);
		if (n < 0)
		{
			if (errno == EINTR)
			{
				continue;
			}
			return false;
		}
		written += (size_t)n;
	}
	return true;
}

static bool save_room_unlocked(const char *room_id, const game_room_t *room, bool create_exclusive)
{
	char json[GAME_JSON_BUFFER];
	if (!serialize_room(room, json, sizeof(json)))
	{
		return false;
	}

	char filepath[PATH_BUF];
	build_filepath(filepath, sizeof(filepath), room_id);

	if (create_exclusive)
	{
		const int fd = open(filepath, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0644);
		if (fd < 0)
		{
			return false;
		}
		const bool ok = write_all_fd(fd, json, strlen(json)) && fsync(fd) == 0;
		close(fd);
		if (!ok)
		{
			unlink(filepath);
		}
		return ok;
	}

	char tmp_path[PATH_BUF];
	snprintf(tmp_path, sizeof(tmp_path), "%s/.sala_%s.XXXXXX", DATA_DIR, room_id);
	const int fd = mkstemp(tmp_path);
	if (fd < 0)
	{
		return false;
	}

	const bool ok = write_all_fd(fd, json, strlen(json)) && fsync(fd) == 0;
	close(fd);
	if (!ok || rename(tmp_path, filepath) != 0)
	{
		unlink(tmp_path);
		return false;
	}
	return true;
}

static bool extract_room_id_from_filename(const char *name, char out[ROOM_ID_SIZE])
{
	if (strncmp(name, "sala_", 5) != 0)
	{
		return false;
	}
	const char *id_start = name + 5;
	const size_t expected_len = 5 + (ROOM_ID_SIZE - 1) + 5;
	if (strlen(name) != expected_len || strcmp(id_start + (ROOM_ID_SIZE - 1), ".json") != 0)
	{
		return false;
	}
	memcpy(out, id_start, ROOM_ID_SIZE - 1);
	out[ROOM_ID_SIZE - 1] = '\0';
	return game_is_valid_room_id(out);
}

typedef bool (*room_visitor_t)(const char *room_id, const char *filename, void *ctx);

static void for_each_room_unlocked(room_visitor_t visitor, void *ctx)
{
	DIR *dir = opendir(DATA_DIR);
	if (dir == nullptr)
	{
		return;
	}
	const struct dirent *ent;
	while ((ent = readdir(dir)) != nullptr)
	{
		char room_id[ROOM_ID_SIZE];
		if (!extract_room_id_from_filename(ent->d_name, room_id))
		{
			continue;
		}
		if (!visitor(room_id, ent->d_name, ctx))
		{
			break;
		}
	}
	closedir(dir);
}

static bool purge_visitor(const char *room_id, const char *filename, void *ctx)
{
	const time_t now = *(const time_t *)ctx;
	char filepath[PATH_BUF];
	snprintf(filepath, sizeof(filepath), "%s/%s", DATA_DIR, filename);

	game_room_t room;
	if (!load_room_unlocked(room_id, &room))
	{
		unlink(filepath);
		return true;
	}

	const bool expired_ttl = (now - room.created_at) > ROOM_DURATION_SECS;
	const bool is_finished = (room.winner != SYMBOL_NONE) || room.is_draw;
	const time_t finish_ref = (room.finished_at > 0) ? room.finished_at : room.created_at;
	const bool expired_grace = is_finished && ((now - finish_ref) > ROOM_GRACE_PERIOD_SECS);

	if (expired_ttl || expired_grace)
	{
		unlink(filepath);
	}
	return true;
}

static void purge_expired_unlocked(void)
{
	const time_t now = time(nullptr);
	for_each_room_unlocked(purge_visitor, (void *)&now);
}

void game_purge_expired(void)
{
	const int lock_fd = acquire_data_lock(LOCK_EX);
	if (lock_fd < 0)
	{
		return;
	}
	purge_expired_unlocked();
	release_data_lock(lock_fd);
}

static bool count_visitor(const char *room_id, const char *filename, void *ctx)
{
	(void)room_id;
	(void)filename;
	size_t *count = (size_t *)ctx;
	(*count)++;
	return true;
}

static void check_winner(game_room_t *room)
{
	for (size_t p = 0; p < 8; p++)
	{
		const char a = room->board[WIN_PATTERNS[p][0]];
		const char b = room->board[WIN_PATTERNS[p][1]];
		const char c = room->board[WIN_PATTERNS[p][2]];
		if (a != '\0' && a == b && b == c)
		{
			room->winner = char_to_symbol(a);
			room->finished_at = time(nullptr);
			return;
		}
	}

	for (size_t i = 0; i < BOARD_SIZE; i++)
	{
		if (room->board[i] == '\0')
		{
			return;
		}
	}
	room->is_draw = true;
	room->finished_at = time(nullptr);
}

game_error_t game_create_room(
    const char *room_id, const char *player_name, char *out_json, size_t json_size
)
{
	if (!game_is_valid_room_id(room_id) || player_name == nullptr || player_name[0] == '\0')
	{
		return GAME_ERR_PARSE;
	}

	const int lock_fd = acquire_data_lock(LOCK_EX);
	if (lock_fd < 0)
	{
		return GAME_ERR_IO;
	}

	purge_expired_unlocked();

	size_t active = 0;
	for_each_room_unlocked(count_visitor, &active);
	if (active >= MAX_ROOMS)
	{
		release_data_lock(lock_fd);
		return GAME_ERR_MAX_ROOMS;
	}

	game_room_t room = {0};
	room.turn = SYMBOL_X;
	snprintf(room.player_x, sizeof(room.player_x), "%.32s", player_name);
	room.created_at = time(nullptr);

	if (!save_room_unlocked(room_id, &room, true))
	{
		release_data_lock(lock_fd);
		return GAME_ERR_IO;
	}

	if (out_json != nullptr && json_size > 0)
	{
		(void)serialize_room(&room, out_json, json_size);
	}
	release_data_lock(lock_fd);
	return GAME_OK;
}

game_error_t game_join_room(
    const char *room_id,
    const char *player_name,
    game_symbol_t *out_symbol,
    char *out_json,
    size_t json_size
)
{
	if (!game_is_valid_room_id(room_id) || player_name == nullptr || player_name[0] == '\0')
	{
		return GAME_ERR_PARSE;
	}

	const int lock_fd = acquire_data_lock(LOCK_EX);
	if (lock_fd < 0)
	{
		return GAME_ERR_IO;
	}

	purge_expired_unlocked();

	game_room_t room;
	if (!load_room_unlocked(room_id, &room))
	{
		release_data_lock(lock_fd);
		return GAME_ERR_ROOM_NOT_FOUND;
	}

	if (strcmp(room.player_x, player_name) == 0)
	{
		*out_symbol = SYMBOL_X;
	}
	else if (room.player_o[0] == '\0')
	{
		snprintf(room.player_o, sizeof(room.player_o), "%.32s", player_name);
		*out_symbol = SYMBOL_O;
		if (!save_room_unlocked(room_id, &room, false))
		{
			release_data_lock(lock_fd);
			return GAME_ERR_IO;
		}
	}
	else if (strcmp(room.player_o, player_name) == 0)
	{
		*out_symbol = SYMBOL_O;
	}
	else
	{
		release_data_lock(lock_fd);
		return GAME_ERR_ROOM_FULL;
	}

	if (out_json != nullptr && json_size > 0)
	{
		(void)serialize_room(&room, out_json, json_size);
	}
	release_data_lock(lock_fd);
	return GAME_OK;
}

game_error_t game_make_move(
    const char *room_id,
    const char *player_name,
    game_symbol_t symbol,
    size_t cell,
    char *out_json,
    size_t json_size
)
{
	if (!game_is_valid_room_id(room_id) || player_name == nullptr)
	{
		return GAME_ERR_PARSE;
	}
	if (cell >= BOARD_SIZE)
	{
		return GAME_ERR_INVALID_CELL;
	}
	if (symbol != SYMBOL_X && symbol != SYMBOL_O)
	{
		return GAME_ERR_INVALID_SYMBOL;
	}

	const int lock_fd = acquire_data_lock(LOCK_EX);
	if (lock_fd < 0)
	{
		return GAME_ERR_IO;
	}

	purge_expired_unlocked();

	game_room_t room;
	if (!load_room_unlocked(room_id, &room))
	{
		release_data_lock(lock_fd);
		return GAME_ERR_ROOM_NOT_FOUND;
	}

	if (room.winner != SYMBOL_NONE || room.is_draw)
	{
		release_data_lock(lock_fd);
		return GAME_ERR_GAME_OVER;
	}
	if (room.turn != symbol)
	{
		release_data_lock(lock_fd);
		return GAME_ERR_NOT_YOUR_TURN;
	}

	const char *expected = (symbol == SYMBOL_X) ? room.player_x : room.player_o;
	if (expected[0] == '\0' || strcmp(expected, player_name) != 0)
	{
		release_data_lock(lock_fd);
		return GAME_ERR_INVALID_SYMBOL;
	}
	if (room.board[cell] != '\0')
	{
		release_data_lock(lock_fd);
		return GAME_ERR_CELL_OCCUPIED;
	}

	room.board[cell] = symbol_to_char(symbol);
	check_winner(&room);
	if (room.winner == SYMBOL_NONE && !room.is_draw)
	{
		room.turn = (symbol == SYMBOL_X) ? SYMBOL_O : SYMBOL_X;
	}

	if (!save_room_unlocked(room_id, &room, false))
	{
		release_data_lock(lock_fd);
		return GAME_ERR_IO;
	}

	if (out_json != nullptr && json_size > 0)
	{
		(void)serialize_room(&room, out_json, json_size);
	}
	release_data_lock(lock_fd);
	return GAME_OK;
}

game_error_t game_reset_room(const char *room_id, char *out_json, size_t json_size)
{
	if (!game_is_valid_room_id(room_id))
	{
		return GAME_ERR_PARSE;
	}

	const int lock_fd = acquire_data_lock(LOCK_EX);
	if (lock_fd < 0)
	{
		return GAME_ERR_IO;
	}

	purge_expired_unlocked();

	game_room_t room;
	if (!load_room_unlocked(room_id, &room))
	{
		release_data_lock(lock_fd);
		return GAME_ERR_ROOM_NOT_FOUND;
	}

	memset(room.board, 0, sizeof(room.board));
	room.turn = SYMBOL_X;
	room.winner = SYMBOL_NONE;
	room.is_draw = false;
	room.finished_at = 0;
	room.created_at = time(nullptr);

	if (!save_room_unlocked(room_id, &room, false))
	{
		release_data_lock(lock_fd);
		return GAME_ERR_IO;
	}

	if (out_json != nullptr && json_size > 0)
	{
		(void)serialize_room(&room, out_json, json_size);
	}
	release_data_lock(lock_fd);
	return GAME_OK;
}

game_error_t game_get_state(const char *room_id, char *out_json, size_t json_size)
{
	if (!game_is_valid_room_id(room_id))
	{
		return GAME_ERR_PARSE;
	}

	const int lock_fd = acquire_data_lock(LOCK_EX);
	if (lock_fd < 0)
	{
		return GAME_ERR_IO;
	}

	purge_expired_unlocked();

	game_room_t room;
	if (!load_room_unlocked(room_id, &room))
	{
		release_data_lock(lock_fd);
		return GAME_ERR_ROOM_NOT_FOUND;
	}

	const bool ok = serialize_room(&room, out_json, json_size);
	release_data_lock(lock_fd);
	return ok ? GAME_OK : GAME_ERR_IO;
}

typedef struct list_ctx
{
	char *out;
	size_t cap;
	size_t off;
	size_t count;
} list_ctx_t;

static bool list_visitor(const char *room_id, const char *filename, void *ctx)
{
	(void)filename;
	list_ctx_t *lc = (list_ctx_t *)ctx;

	game_room_t room;
	if (!load_room_unlocked(room_id, &room))
	{
		return true;
	}
	if (room.winner != SYMBOL_NONE || room.is_draw)
	{
		return true;
	}

	const size_t saved_off = lc->off;
	bool ok = true;
	if (lc->count > 0)
	{
		ok = ok && append_raw(lc->out, lc->cap, &lc->off, ",");
	}
	ok = ok && append_raw(lc->out, lc->cap, &lc->off, "{\"id\":\"");
	ok = ok && append_raw(lc->out, lc->cap, &lc->off, room_id);
	ok = ok && append_raw(lc->out, lc->cap, &lc->off, "\",\"player_x\":\"");
	ok = ok && game_json_append_escaped(lc->out, lc->cap, &lc->off, room.player_x);
	ok = ok && append_raw(lc->out, lc->cap, &lc->off, "\",\"player_o\":");
	if (room.player_o[0] == '\0')
	{
		ok = ok && append_raw(lc->out, lc->cap, &lc->off, "null");
	}
	else
	{
		ok = ok && append_raw(lc->out, lc->cap, &lc->off, "\"");
		ok = ok && game_json_append_escaped(lc->out, lc->cap, &lc->off, room.player_o);
		ok = ok && append_raw(lc->out, lc->cap, &lc->off, "\"");
	}
	ok = ok && append_raw(lc->out, lc->cap, &lc->off, "}");

	if (!ok || lc->off + 2 >= lc->cap)
	{
		lc->off = saved_off;
		lc->out[lc->off] = '\0';
		return false;
	}
	lc->count++;
	return true;
}

size_t game_list_rooms(char *out_json, size_t json_size)
{
	if (out_json == nullptr || json_size < 3)
	{
		return 0;
	}

	const int lock_fd = acquire_data_lock(LOCK_EX);
	if (lock_fd < 0)
	{
		memcpy(out_json, "[]", 3);
		return 2;
	}

	purge_expired_unlocked();

	list_ctx_t lc = {.out = out_json, .cap = json_size, .off = 0, .count = 0};
	append_raw(lc.out, lc.cap, &lc.off, "[");
	for_each_room_unlocked(list_visitor, &lc);
	append_raw(lc.out, lc.cap, &lc.off, "]");

	release_data_lock(lock_fd);
	return lc.off;
}

const char *game_error_message(game_error_t err)
{
	switch (err)
	{
	case GAME_OK:
		return "OK";
	case GAME_ERR_NOT_YOUR_TURN:
		return "Não é a sua vez de jogar.";
	case GAME_ERR_CELL_OCCUPIED:
		return "Esta casa já está ocupada.";
	case GAME_ERR_GAME_OVER:
		return "A partida já foi encerrada.";
	case GAME_ERR_INVALID_CELL:
		return "Posição de tabuleiro inválida (0-8).";
	case GAME_ERR_INVALID_SYMBOL:
		return "Jogador ou símbolo inválido.";
	case GAME_ERR_ROOM_FULL:
		return "A sala já está cheia.";
	case GAME_ERR_ROOM_NOT_FOUND:
		return "Sala não encontrada ou expirada.";
	case GAME_ERR_MAX_ROOMS:
		return "Limite máximo de salas simultâneas atingido.";
	case GAME_ERR_PARSE:
		return "Dados da requisição inválidos.";
	case GAME_ERR_IO:
		return "Erro interno ao persistir estado da sala.";
	}
	return "Erro desconhecido.";
}
