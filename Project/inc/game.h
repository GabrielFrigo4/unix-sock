#ifndef GAME_H
#define GAME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

enum { BOARD_SIZE = 9 };
enum { MAX_PLAYER_NAME = 33 };
enum { MAX_ROOMS = 16 };
enum { ROOM_DURATION_SECS = 300 };
enum { ROOM_GRACE_PERIOD_SECS = 10 };
enum { ROOM_ID_SIZE = 7 };
enum { GAME_JSON_BUFFER = 1024 };
enum { GAME_LIST_BUFFER = 8192 };

typedef enum game_symbol
{
	SYMBOL_NONE = 0,
	SYMBOL_X,
	SYMBOL_O
} game_symbol_t;

typedef struct game_room
{
	char board[BOARD_SIZE];
	game_symbol_t turn;
	char player_x[MAX_PLAYER_NAME];
	char player_o[MAX_PLAYER_NAME];
	game_symbol_t winner;
	bool is_draw;
	time_t created_at;
	time_t finished_at;
} game_room_t;

typedef enum game_error
{
	GAME_OK = 0,
	GAME_ERR_NOT_YOUR_TURN,
	GAME_ERR_CELL_OCCUPIED,
	GAME_ERR_GAME_OVER,
	GAME_ERR_INVALID_CELL,
	GAME_ERR_INVALID_SYMBOL,
	GAME_ERR_ROOM_FULL,
	GAME_ERR_ROOM_NOT_FOUND,
	GAME_ERR_MAX_ROOMS,
	GAME_ERR_PARSE,
	GAME_ERR_IO
} game_error_t;

bool game_ensure_data_dir(void);
[[nodiscard]] bool game_is_valid_room_id(const char *room_id);
[[nodiscard]] bool game_json_append_escaped(
    char *out, size_t cap, size_t *offset, const char *src
);

[[nodiscard]] game_error_t game_create_room(
    const char *room_id, const char *player_name, char *out_json, size_t json_size
);
[[nodiscard]] game_error_t game_join_room(
    const char *room_id,
    const char *player_name,
    game_symbol_t *out_symbol,
    char *out_json,
    size_t json_size
);
[[nodiscard]] game_error_t game_make_move(
    const char *room_id,
    const char *player_name,
    game_symbol_t symbol,
    size_t cell,
    char *out_json,
    size_t json_size
);
[[nodiscard]] game_error_t game_reset_room(
    const char *room_id, char *out_json, size_t json_size
);
[[nodiscard]] game_error_t game_get_state(const char *room_id, char *out_json, size_t json_size);
size_t game_list_rooms(char *out_json, size_t json_size);
void game_purge_expired(void);
[[nodiscard]] const char *game_error_message(game_error_t err);

#endif
