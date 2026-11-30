/* Games folder for the PW3 Alpine Home. */
#include "ui.h"
#include <signal.h>
#include <limits.h>
#include <sys/wait.h>

typedef struct { const char *name, *binary, *mode; } Game;
static const Game games[] = {
    {"Memory Match","pw3-puzzles","match"}, {"Sudoku","pw3-puzzles","sudoku"},
    {"Arithmetic Cages","pw3-pocket","cages"}, {"Mini Crosswords","pw3-pocket","crossword"},
    {"Mahjong Solitaire","pw3-pocket","mahjong"}, {"Solo Tiles","pw3-pocket","solo"},
    {"Word Tiles","pw3-pocket","words"}, {"Chess","pw3-chess",NULL},
};
#define GAME_COUNT ((int)(sizeof games / sizeof games[0]))
static rect choices[GAME_COUNT], back;
static char game_directory[PATH_MAX] = "/usr/local/bin";

static int use_sibling_games(void) {
    ssize_t n = readlink("/proc/self/exe", game_directory, sizeof game_directory);
    if (n < 1 || n >= (ssize_t)sizeof game_directory) return 0;
    game_directory[n] = 0;
    char *slash = strrchr(game_directory, '/');
    if (!slash) return 0;
    *slash = 0;
    return 1;
}
static void draw_menu(const char *status) {
    fill(0,0,W,H,WHITE);
    text_center(&f_ui_bold,72,W/2,60,"Games",BLACK);
    text_center(&f_ui,32,W/2,165,status,BLACK);
    int width = (W-136)/2, height = (H-435)/4;
    for (int i=0;i<GAME_COUNT;++i) {
        choices[i]=(rect){56+i%2*(width+24),250+i/2*height,width,height-22};
        pill(choices[i],games[i].name,0);
    }
    back=(rect){56,H-132,W-112,86};
    pill(back,"Back to Home",0);
    flip();
}
static int launch(const Game *game) {
    char path[PATH_MAX];
    if (snprintf(path,sizeof path,"%s/%s",game_directory,game->binary) >= (int)sizeof path)
        return 0;
    pid_t pid=fork();
    if (!pid) {
        setsid();
        execl(path,game->binary,game->mode,(char *)0);
        _exit(127);
    }
    if (pid<0) return 0;
    int status;
    while (waitpid(pid,&status,0)<0) if (errno!=EINTR) return 0;
    return WIFEXITED(status) && WEXITSTATUS(status)==0;
}
int main(int argc,char **argv) {
    if (argc==2 && !strcmp(argv[1],"--list")) {
        for (int i=0;i<GAME_COUNT;++i) puts(games[i].name);
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1],"--portable")) {
        if (!use_sibling_games()) return 1;
    } else if (argc != 1) return 2;
    signal(SIGCHLD,SIG_DFL);
    if (fb_open() || fonts_load()) return 1;
    input_open(); draw_menu("Choose a game");
    for (;;) {
        event e=input_wait(60000);
        if (e.type==EV_POWER) return 0;
        if (e.type!=EV_TAP) continue;
        if (hit(back,e.ux,e.uy)) return 0;
        for (int i=0;i<GAME_COUNT;++i) if (hit(choices[i],e.ux,e.uy)) {
            int ok=launch(&games[i]);
            input_drain(); draw_menu(ok?"Choose a game":"Game exited with an error.");
            break;
        }
    }
}
