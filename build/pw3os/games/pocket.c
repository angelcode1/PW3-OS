/* Offline arithmetic, crossword, solitaire and word games for PW3. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static uint32_t rng_state;
static unsigned random_below(unsigned n) {
    rng_state = rng_state * 1664525u + 1013904223u;
    return (rng_state >> 8) % n;
}
static void shuffle_letters(char *s, int n) {
    while (n > 1) {
        int j = random_below(n);
        char t = s[--n]; s[n] = s[j]; s[j] = t;
    }
}
#include "word_board.h"

enum Mode { CAGES, CROSS, MAHJONG, SOLO, WORDS, MODE_COUNT };
static const char *const ids[] = {"cages","crossword","mahjong","solo","words"};
static const char *const titles[] = {"Arithmetic Cages","Mini Crosswords","Mahjong Solitaire","Solo Tiles","Word Tiles"};
static const char *const hints[] = {
    "Use 1 to 4 once per row and column. Meet each cage target.",
    "Tap a square, then a letter. Tap Direction to switch.",
    "Match two uncovered tiles with a free left or right edge.",
    "Use all seven tiles in crossing words. Tap a tile to take it back.",
    "Play in one line through the centre or joined to an existing word."
};
static enum Mode mode;
static uint32_t seed;
static int selected, down, completed;
static char small_grid[16], tiles[32];
static unsigned char present[32];
static WordBoard words;
static char message[100];

typedef struct {
    const char *answer;
    const char *across[4], *vertical[4];
} Crossword;
static const Crossword crosswords[] = {
    {"BALLAREALEADLADY",
     {"Something to kick at a goal","Surface in square units","Guide the way","Woman of rank"},
     {"A formal dance","Part of a town","A dog's walking strap","Female counterpart of a lord"}},
    {"CARDAREAREARDART",
     {"One of a shuffled deck","A patch of land","Opposite of front","Throw at a bullseye"},
     {"Birthday greeting on paper","Length times width","Bring up a child","Move suddenly and swiftly"}}
};
static const unsigned char cage_map[] = {0,0,1,2,3,4,1,2,5,4,6,6,5,7,7,6};
static const char *const cage_label[] = {"3+","1-","4/","2","12x","1-","6+","3+"};
static const char cage_answer[] = "1234234134124123";
static int base_cell(int i) {
    int x = i%4, y = i/4;
    if (seed & 1) x = 3-x;
    if (seed & 2) y = 3-y;
    return seed & 4 ? 4*x+y : 4*y+x;
}
static int cage_at(int i) { return cage_map[base_cell(i)]; }
static const Crossword *cross(void) { return &crosswords[seed%2]; }

static int tile_col(int i) { return i < 24 ? i%6 : 1+(i-24)%4; }
static int tile_row(int i) { return i < 24 ? i/6 : 1+(i-24)/4; }
static int tile_free(int i) {
    if (!present[i]) return 0;
    int x = tile_col(i), y = tile_row(i);
    if (i < 24 && x >= 1 && x <= 4 && y >= 1 && y <= 2 &&
        present[24+(y-1)*4+x-1]) return 0;
    int width = i < 24 ? 6 : 4, col = i < 24 ? x : x-1;
    return !col || col == width-1 || !present[i-1] || !present[i+1];
}
static void deal_mahjong(void) {
    char faces[16] = "ABCDEFGHIJKLMNOP";
    shuffle_letters(faces, 16);
    for (int attempt = 0;; ++attempt) {
        memset(present, 1, sizeof present);
        int pair = 0;
        for (; pair < 16; ++pair) {
            int free_tiles[32], n = 0;
            for (int i = 0; i < 32; ++i)
                if (tile_free(i)) free_tiles[n++] = i;
            if (n < 2) break;
            int a = attempt < 32 ? random_below(n) : n-1;
            int left = free_tiles[a];
            free_tiles[a] = free_tiles[--n];
            int right = free_tiles[attempt < 32 ? random_below(n) : (unsigned)(n-1)];
            present[left] = present[right] = 0;
            tiles[left] = tiles[right] = faces[pair];
        }
        if (pair == 16) break;
    }
    memset(present, 1, sizeof present);
}
static void start_round(uint32_t new_seed) {
    seed = rng_state = new_seed;
    selected = -1; completed = down = 0;
    memset(small_grid, 0, sizeof small_grid);
    memset(&words, 0, sizeof words);
    if (mode == MAHJONG) deal_mahjong();
    if (mode == SOLO || mode == WORDS) deal_words(&words, mode == SOLO);
    snprintf(message, sizeof message, "%s", hints[mode]);
}

enum Action { CELL, KEY, CHECK, FLIP_DIRECTION, PASS, RECALL };
static int apply(enum Action action, int value) {
    if (completed || words.finished) return 0;
    if (action == CELL && mode <= CROSS && value >= 0 && value < 16) {
        selected = value;
    } else if (action == KEY && mode <= CROSS && selected >= 0 &&
               (value == 0 || (mode == CAGES ? value >= '1' && value <= '4'
                                             : value >= 'A' && value <= 'Z'))) {
        small_grid[selected] = (char)value;
        if (mode == CROSS && value) {
            if (down && selected < 12) selected += 4;
            if (!down && selected%4 != 3) ++selected;
        }
    } else if (action == FLIP_DIRECTION && mode == CROSS) {
        down ^= 1;
    } else if (action == CHECK && mode <= CROSS) {
        completed = 1;
        for (int i = 0; i < 16; ++i)
            if (small_grid[i] != (mode == CROSS ? cross()->answer[i] : cage_answer[base_cell(i)]))
                completed = 0;
        snprintf(message, sizeof message, "%s", completed ? "Solved!" : "Keep going.");
    } else if (action == CELL && mode == MAHJONG && value >= 0 && value < 32) {
        if (!tile_free(value)) { strcpy(message, "This tile is blocked."); return 0; }
        if (selected == value) selected = -1;
        else if (selected >= 0 && tiles[selected] == tiles[value]) {
            present[selected] = present[value] = 0;
            selected = -1;
            completed = !memchr(present, 1, sizeof present);
            strcpy(message, completed ? "All pairs cleared!" : "Pair cleared.");
        } else selected = value;
    } else if (action == KEY && mode >= SOLO && value >= 0 && value < HAND) {
        if (!words.rack[words.player][value]) return 0;
        selected = value;
    } else if (action == CELL && mode >= SOLO && value >= 0 && value < SQUARES) {
        if (words.fresh[value]) recall_letter(&words, value);
        else if (!place_letter(&words, selected, value)) return 0;
        selected = -1;
    } else if (action == CHECK && mode >= SOLO) {
        snprintf(message, sizeof message, "%s", commit_words(&words, mode == SOLO));
        selected = -1;
    } else if (action == PASS && mode == WORDS) {
        pass_turn(&words);
        selected = -1;
        strcpy(message, words.finished ? "Final scores above." : "Passed. Other player's turn.");
    } else if (action == RECALL && mode >= SOLO) {
        for (int i = 0; i < SQUARES; ++i) recall_letter(&words, i);
        selected = -1;
    } else return 0;
    return 1;
}

#include "pocket_ui.h"
