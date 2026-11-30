/* Shared offline board for Solo Tiles and two-player Word Tiles. */
#include "dictionary.h"
#define SIDE 9
#define SQUARES (SIDE * SIDE)
#define HAND 7

typedef struct {
    char grid[SQUARES], rack[2][HAND], bag[100];
    unsigned char fresh[SQUARES];
    int remaining, player, points[2], passes, finished;
} WordBoard;

static int known_word(const char *word, int length) {
    if (length < 2 || length > SIDE) return 0;
    const char *data = vocabulary[length];
    int lo = 0, hi = vocabulary_counts[length];
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        int cmp = memcmp(word, data + mid * length, length);
        if (!cmp) return 1;
        if (cmp < 0) hi = mid;
        else lo = mid + 1;
    }
    return 0;
}

static void refill(WordBoard *w) {
    for (int i = 0; i < HAND && w->remaining; ++i)
        if (!w->rack[w->player][i])
            w->rack[w->player][i] = w->bag[--w->remaining];
}

static void deal_words(WordBoard *w, int solo) {
    if (solo) {
        /* Each rack admits a crossing. e.g. STAR and CART share their A. */
        static const char hands[][8] = {"STARCRT", "RAINTES", "CATREES", "SEATMAP"};
        int deal = random_below(4);
        memcpy(w->rack[0], hands[deal], HAND);
        shuffle_letters(w->rack[0], HAND);
        return;
    }
    const char bag[] = "AAAAAAAAABBCCDDDDEEEEEEEEEEEEFFGGGHHIIIIIIIIIJKLLLLMMNNNNNN"
                       "OOOOOOOOPPQRRRRRRSSSSTTTTTTUUUUVVWWXYYZ";
    w->remaining = (int)strlen(bag);
    memcpy(w->bag, bag, w->remaining);
    shuffle_letters(w->bag, w->remaining);
    refill(w);
    w->player = 1;
    refill(w);
    w->player = 0;
}

static int place_letter(WordBoard *w, int slot, int cell) {
    char *hand = w->rack[w->player];
    if (slot < 0 || slot >= HAND || cell < 0 || cell >= SQUARES ||
        w->finished || !hand[slot] || w->grid[cell]) return 0;
    w->grid[cell] = hand[slot];
    hand[slot] = 0;
    w->fresh[cell] = 1;
    return 1;
}

static void recall_letter(WordBoard *w, int cell) {
    if (!w->fresh[cell]) return;
    for (int slot = 0; slot < HAND; ++slot) {
        if (!w->rack[w->player][slot]) {
            w->rack[w->player][slot] = w->grid[cell];
            w->grid[cell] = 0;
            w->fresh[cell] = 0;
            return;
        }
    }
}

static int connected(const WordBoard *w, int first, int total) {
    unsigned char seen[SQUARES] = {0};
    int queue[SQUARES], tail = 1;
    queue[0] = first;
    seen[first] = 1;
    for (int head = 0; head < tail; ++head) {
        int i = queue[head];
        int neighbors[] = {i % SIDE ? i-1 : -1, i % SIDE < SIDE-1 ? i+1 : -1,
                           i-SIDE, i+SIDE};
        for (int d = 0; d < 4; ++d) {
            int n = neighbors[d];
            if (n >= 0 && n < SQUARES && w->grid[n] && !seen[n]) {
                seen[n] = 1;
                queue[tail++] = n;
            }
        }
    }
    return tail == total;
}

static int points_for(char c) {
    const int values[] = {1,3,3,2,1,4,2,4,1,8,5,1,3,1,1,3,10,1,1,1,1,4,4,8,4,10};
    return values[c - 'A'];
}

static const char *check_words(WordBoard *w, int solo, int *earned) {
    int first = -1, last = -1, total = 0, count = 0, same_row = 1, same_col = 1;
    for (int i = 0; i < SQUARES; ++i) {
        if (w->grid[i]) ++total;
        if (!w->fresh[i]) continue;
        if (first < 0) first = i;
        last = i;
        same_row &= first / SIDE == i / SIDE;
        same_col &= first % SIDE == i % SIDE;
        ++count;
    }
    if (!count) return "Place tiles first.";
    if (solo && count != HAND) return "Use all seven letters.";
    if (!solo) {
        if (!same_row && !same_col) return "Play tiles in one row or column.";
        if (count == total && !w->grid[SQUARES / 2]) return "Cover the centre square first.";
        for (int i = first; i <= last; i += same_row ? 1 : SIDE)
            if (!w->grid[i]) return "Close the gap in your word.";
    }
    if (!connected(w, first, total)) return "Join all tiles edge to edge.";
    int words = 0;
    *earned = 0;
    for (int i = 0; i < SQUARES; ++i) {
        if (!w->grid[i]) continue;
        for (int axis = 0; axis < 2; ++axis) {
            int step = axis ? SIDE : 1;
            int before = axis ? i / SIDE : i % SIDE;
            if (before && w->grid[i-step]) continue;
            char word[SIDE+1] = {0};
            int n = 0, score = 0, uses_new = 0;
            for (int k = i; n + before < SIDE && w->grid[k]; k += step) {
                word[n++] = w->grid[k];
                score += points_for(w->grid[k]);
                uses_new |= w->fresh[k];
            }
            if (n < 2 || !uses_new) continue;
            if (!known_word(word, n)) {
                static char problem[64];
                snprintf(problem, sizeof problem, "%s is outside the word list.", word);
                return problem;
            }
            ++words;
            *earned += score;
        }
    }
    return words ? NULL : "Make a word of at least two letters.";
}

static int rack_value(const char *rack) {
    int value = 0;
    for (int i = 0; i < HAND; ++i)
        if (rack[i]) value += points_for(rack[i]);
    return value;
}

static void end_round(WordBoard *w, int went_out) {
    int left[] = {rack_value(w->rack[0]), rack_value(w->rack[1])};
    for (int p = 0; p < 2; ++p) w->points[p] -= left[p];
    if (went_out) w->points[w->player] += left[1-w->player];
    w->finished = 1;
}

static const char *commit_words(WordBoard *w, int solo) {
    if (w->finished) return "Round complete.";
    int earned = 0;
    const char *problem = check_words(w, solo, &earned);
    if (problem) return problem;
    memset(w->fresh, 0, sizeof w->fresh);
    if (solo) {
        w->finished = 1;
        return "All seven tiles connected!";
    }
    w->points[w->player] += earned;
    w->passes = 0;
    refill(w);
    if (!rack_value(w->rack[w->player])) end_round(w, 1);
    else w->player ^= 1;
    return w->finished ? "Final scores above." : "Accepted. Pass to the other player.";
}

static void pass_turn(WordBoard *w) {
    if (w->finished) return;
    for (int i = 0; i < SQUARES; ++i) recall_letter(w, i);
    if (++w->passes == 4) end_round(w, 0);
    else w->player ^= 1;
}
