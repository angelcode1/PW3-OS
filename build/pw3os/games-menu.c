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
/* A letter or number centred on (cx, cy). */
static void glyph_text(float cx, float cy, int px, const char *t, unsigned char ink) {
    text_center(&f_ui_bold,px,(int)cx,(int)(cy-px/2.0f-px/10.0f),t,ink);
}
/* A grid of n x n cells, side g, centred on (cx, cy); returns the cell size. */
static float icon_grid(float cx, float cy, float g, int n, float t) {
    float x=cx-g/2, y=cy-g/2, c=g/n;
    for (int k=1;k<n;++k) {
        line(x+k*c,y,x+k*c,y+g,t*0.5f,0x60);
        line(x,y+k*c,x+g,y+k*c,t*0.5f,0x60);
    }
    rrect_line(x,y,g,g,t,t,BLACK);
    return c;
}
/* A letter tile with an optional small score, as in the word games. */
static void letter_tile(float x, float y, float s, const char *letter, const char *score) {
    rrect_fill(x,y,s,s,s*0.12f,WHITE);
    rrect_line(x,y,s,s,s*0.12f,s*0.07f,BLACK);
    glyph_text(x+s/2,y+s*0.47f,(int)(s*0.55f),letter,BLACK);
    if (score) glyph_text(x+s*0.8f,y+s*0.8f,(int)(s*0.2f),score,BLACK);
}
/* Line-art icon for game i, drawn inside a square of side z centred on (cx, cy). */
static void game_icon(int i, float cx, float cy, float z) {
    float t=z*0.05f, g=z*0.8f, x=cx-g/2, y=cy-g/2;
    switch (i) {
    case 0: { /* Memory Match: a face-down card behind a face-up card */
        float w=z*0.48f, h=z*0.66f;
        rrect_fill(cx-z*0.44f,cy-z*0.4f,w,h,z*0.06f,0x60);
        rrect_fill(cx-z*0.04f,cy-z*0.26f,w,h,z*0.06f,WHITE);
        rrect_line(cx-z*0.04f,cy-z*0.26f,w,h,z*0.06f,t,BLACK);
        float mx=cx-z*0.04f+w/2, my=cy-z*0.26f+h/2, d=z*0.13f;
        float diamond[]={mx,my-d*1.3f,mx+d,my,mx,my+d*1.3f,mx-d,my};
        poly_fill(diamond,4,BLACK);
        break; }
    case 1: { /* Sudoku: 3 x 3 box with givens */
        float c=icon_grid(cx,cy,g,3,t);
        glyph_text(x+c*0.5f,y+c*0.5f,(int)(c*0.62f),"5",BLACK);
        glyph_text(x+c*1.5f,y+c*1.5f,(int)(c*0.62f),"3",BLACK);
        glyph_text(x+c*2.5f,y+c*2.5f,(int)(c*0.62f),"9",BLACK);
        break; }
    case 2: { /* Arithmetic Cages: bold cages with their targets */
        float c=icon_grid(cx,cy,g,2,t);
        line(x+c,y,x+c,y+g,t,BLACK);
        line(x+c,y+c,x+g,y+c,t,BLACK);
        text(&f_ui_bold,(int)(c*0.3f),(int)(x+c*0.1f),(int)(y+c*0.08f),"6+",BLACK);
        text(&f_ui_bold,(int)(c*0.3f),(int)(x+c*1.1f),(int)(y+c*0.08f),"2",BLACK);
        text(&f_ui_bold,(int)(c*0.3f),(int)(x+c*1.1f),(int)(y+c*1.08f),"4",BLACK);
        glyph_text(x+c*0.5f,y+c*1.55f,(int)(c*0.5f),"5",BLACK);
        break; }
    case 3: { /* Mini Crosswords: grid with black squares and a clue number */
        float c=icon_grid(cx,cy,g,3,t);
        fill((int)(x+2*c),(int)y,(int)c+1,(int)c+1,BLACK);
        fill((int)x,(int)(y+2*c),(int)c+1,(int)c+1,BLACK);
        text(&f_ui_bold,(int)(c*0.32f),(int)(x+c*0.12f),(int)(y+c*0.08f),"1",BLACK);
        glyph_text(x+c*1.5f,y+c*1.55f,(int)(c*0.55f),"A",BLACK);
        break; }
    case 4: { /* Mahjong Solitaire: stacked tiles, the top one a three of dots */
        float w=z*0.46f, h=z*0.62f, tx=cx-w/2-z*0.06f, ty=cy-h/2+z*0.08f;
        rrect_fill(tx+z*0.14f,ty-z*0.16f,w,h,z*0.06f,WHITE);
        rrect_line(tx+z*0.14f,ty-z*0.16f,w,h,z*0.06f,t,BLACK);
        rrect_fill(tx,ty,w,h,z*0.06f,WHITE);
        rrect_line(tx,ty,w,h,z*0.06f,t,BLACK);
        for (int k=0;k<3;++k) disc(tx+w*(0.27f+0.23f*k),ty+h*(0.25f+0.25f*k),z*0.06f,BLACK);
        break; }
    case 5: /* Solo Tiles: a single scored letter tile */
        letter_tile(cx-z*0.33f,cy-z*0.33f,z*0.66f,"A","1");
        break;
    case 6: { /* Word Tiles: a word laid out in tiles */
        static const char *const word[]={"W","O","R","D"};
        float s=z*0.26f, step=s+z*0.02f, x0=cx-(4*step-z*0.02f)/2;
        for (int k=0;k<4;++k) letter_tile(x0+k*step,cy-s/2,s,word[k],NULL);
        break; }
    default: /* Chess */
        icon_knight(cx,cy,z);
    }
}
/* Square tile: game icon above its name. */
static void tile(rect r, int i) {
    char fit[96];
    rrect_fill(r.x,r.y,r.w,r.h,r.w*0.1f,WHITE);
    rrect_line(r.x+1.5f,r.y+1.5f,r.w-3,r.h-3,r.w*0.1f-1.5f,3,BLACK);
    game_icon(i,r.x+r.w/2.0f,r.y+r.h*0.42f,r.w*0.56f);
    int px=r.w>260?30:26;
    text_fit(&f_ui_bold,px,games[i].name,r.w-24,fit,sizeof fit);
    text_center(&f_ui_bold,px,r.x+r.w/2,r.y+r.h-px-28,fit,BLACK);
}
static void draw_menu(const char *status) {
    fill(0,0,W,H,WHITE);
    text_center(&f_ui_bold,72,W/2,60,"Games",BLACK);
    text_center(&f_ui,32,W/2,165,status,BLACK);
    /* Three columns of square tiles between the status line and Back. */
    int gap=28, top=240, bottom=H-132-gap;
    int side=(W-112-2*gap)/3, fit_h=(bottom-top-2*gap)/3;
    if (fit_h<side) side=fit_h;
    for (int i=0;i<GAME_COUNT;++i) {
        int row=i/3, col=i%3, in_row=GAME_COUNT-row*3<3?GAME_COUNT-row*3:3;
        int x0=(W-(in_row*side+(in_row-1)*gap))/2;
        choices[i]=(rect){x0+col*(side+gap),top+row*(side+gap),side,side};
        tile(choices[i],i);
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
        event e=input_wait(-1);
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
