#include "game.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static void test_full_match_and_grace_period(void)
{
	char json[GAME_JSON_BUFFER];
	assert(game_create_room("ABC123", "Ana\"X\\1", json, sizeof(json)) == GAME_OK);
	assert(strstr(json, "Ana\\\"X\\\\1") != nullptr);

	game_symbol_t sym = SYMBOL_NONE;
	assert(game_join_room("ABC123", "Beto", &sym, json, sizeof(json)) == GAME_OK);
	assert(sym == SYMBOL_O);

	game_symbol_t extra = SYMBOL_NONE;
	assert(game_join_room("ABC123", "Carla", &extra, json, sizeof(json)) == GAME_ERR_ROOM_FULL);

	assert(game_make_move("ABC123", "Ana\"X\\1", SYMBOL_X, 0, json, sizeof(json)) == GAME_OK);
	assert(game_make_move("ABC123", "Ana\"X\\1", SYMBOL_X, 1, json, sizeof(json)) == GAME_ERR_NOT_YOUR_TURN);
	assert(game_make_move("ABC123", "Beto", SYMBOL_O, 0, json, sizeof(json)) == GAME_ERR_CELL_OCCUPIED);
	assert(game_make_move("ABC123", "Beto", SYMBOL_O, 3, json, sizeof(json)) == GAME_OK);
	assert(game_make_move("ABC123", "Ana\"X\\1", SYMBOL_X, 1, json, sizeof(json)) == GAME_OK);
	assert(game_make_move("ABC123", "Beto", SYMBOL_O, 4, json, sizeof(json)) == GAME_OK);
	assert(game_make_move("ABC123", "Ana\"X\\1", SYMBOL_X, 2, json, sizeof(json)) == GAME_OK);
	assert(strstr(json, "\"winner\":\"X\"") != nullptr);

	/* Regression: room older than 10s that just finished must survive grace period */
	FILE *f = fopen("./data/sala_ABC123.json", "rb");
	assert(f != nullptr);
	char buf[2048];
	const size_t n = fread(buf, 1, sizeof(buf) - 1, f);
	fclose(f);
	buf[n] = '\0';

	const char *pos = strstr(buf, "\"createdAt\":");
	assert(pos != nullptr);
	const long long old_created = (long long)time(nullptr) - 60;
	char patched[2048];
	const size_t prefix_len = (size_t)(pos - buf);
	memcpy(patched, buf, prefix_len);
	const char *comma = strchr(pos, ',');
	assert(comma != nullptr);
	snprintf(patched + prefix_len, sizeof(patched) - prefix_len, "\"createdAt\":%lld%s", old_created, comma);

	f = fopen("./data/sala_ABC123.json", "wb");
	assert(f != nullptr);
	fwrite(patched, 1, strlen(patched), f);
	fclose(f);

	game_purge_expired();
	assert(game_get_state("ABC123", json, sizeof(json)) == GAME_OK);
}

static void test_bak_file_ignored(void)
{
	FILE *f = fopen("./data/sala_ZZZ999.json.bak", "wb");
	assert(f != nullptr);
	fputs("not-a-room", f);
	fclose(f);

	char list[GAME_LIST_BUFFER];
	game_list_rooms(list, sizeof(list));
	assert(strstr(list, "ZZZ999") == nullptr);
	game_purge_expired();
	assert(access("./data/sala_ZZZ999.json.bak", F_OK) == 0);
}

static void test_concurrent_moves(void)
{
	char json[GAME_JSON_BUFFER];
	assert(game_create_room("RACE01", "P1", json, sizeof(json)) == GAME_OK);
	game_symbol_t sym = SYMBOL_NONE;
	assert(game_join_room("RACE01", "P2", &sym, json, sizeof(json)) == GAME_OK);

	for (int i = 0; i < 4; i++)
	{
		const pid_t pid = fork();
		if (pid == 0)
		{
			char local_json[GAME_JSON_BUFFER];
			(void)game_make_move("RACE01", "P1", SYMBOL_X, (size_t)i, local_json, sizeof(local_json));
			_exit(0);
		}
	}
	while (waitpid(-1, nullptr, 0) > 0)
	{
	}
	assert(game_get_state("RACE01", json, sizeof(json)) == GAME_OK);
	assert(strstr(json, "\"turn\":\"O\"") != nullptr);
}

int main(void)
{
	char tmpl[] = "/tmp/posix-socket-game-XXXXXX";
	char *dir = mkdtemp(tmpl);
	assert(dir != nullptr);
	assert(chdir(dir) == 0);

	test_full_match_and_grace_period();
	test_bak_file_ignored();
	test_concurrent_moves();

	printf("test_game: ALL PASSED\n");
	return 0;
}
