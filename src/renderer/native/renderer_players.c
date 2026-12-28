// The renderer's side of the players page and the layouts: the page's rows are the file the
// supervisor writes beside the journal (btremu-render-players.txt, one row per line) before each
// record that changes them, so the renderer draws exactly what the supervisor mirrors; a layout
// record names its player ("P2") and the layout from BTREMU_MENU_LAYOUTS.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* BTREMU_PROTOS */
const char* RendererPlayersPage_fileName(void);
int RendererPlayersPage_load(char* labels, int width, int capacity);
void RendererPlayersPage_seat(char* buffer, int capacity, int player0);
int RendererPlayersPage_player(int reserved);
int RendererPlayersPage_kind(int reserved);

const char* RendererPlayersPage_fileName(void) { return "btremu-render-players.txt"; }


int RendererPlayersPage_load(char* labels, int width, int capacity) {  // the rows into WIDTH-byte slots; 0 when the file is missing
		char path[8192];
		if (labels == NULL || !RendererStatePaths_path(path, sizeof(path), RendererPlayersPage_fileName())) { return 0; }
		FILE* file = fopen(path, "rb");
		if (file == NULL) { return 0; }
		int count = 0;
		char line[128];
		while (count < capacity && fgets(line, (int)sizeof(line), file) != NULL) {
			size_t length = strcspn(line, "\r\n");
			line[length] = 0;
			if (length == (size_t)0) { continue; }
			snprintf(labels + count * width, (size_t)width, "%s", line);
			count++;
		}
		fclose(file);
		return count;
	}


void RendererPlayersPage_seat(char* buffer, int capacity, int player0) {  // "P2": a layout toast's {slot}
		if (buffer == NULL || capacity < 4) { return; }
		snprintf(buffer, (size_t)capacity, "P%d", player0 + 1);
	}


int RendererPlayersPage_player(int reserved) { return reserved % 16; }
  // 83 and 84 carry the player here

int RendererPlayersPage_kind(int reserved) { return reserved / 16; }
  // 83: 0 applied, 1 saved and waiting for Restart Game

