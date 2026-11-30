#include "ui.h"

/* Replaying validated moves keeps damaged files out of game state. */
#define SAVE_DIR "/mnt/us/pw3os/puzzles"
static unsigned char history[32768][2];
static unsigned moves;
static int changed;
static int save_round(const char *dir) {
    char path[512], temp[520];
    if (snprintf(path, sizeof path, "%s/%s.moves", dir, ids[mode]) >= (int)sizeof path) return 0;
    snprintf(temp, sizeof temp, "%s.XXXXXX", path);
    if (mkdir(dir, 0755) && errno != EEXIST) return 0;
    int fd = mkstemp(temp);
    if (fd < 0) return 0;
    FILE *f = fdopen(fd, "wb");
    if (!f) { close(fd); unlink(temp); return 0; }
    int ok = fprintf(f, "PW3G1 %s %u %u\n", ids[mode], (unsigned)seed, moves) > 0 &&
             fwrite(history, 2, moves, f) == moves && fflush(f) == 0 && fsync(fd) == 0;
    if (fclose(f)) ok = 0;
    if (ok && !rename(temp, path)) return 1;
    unlink(temp);
    return 0;
}
static int load_round(const char *dir) {
    char path[512], tag[24], line[96], extra;
    snprintf(path, sizeof path, "%s/%s.moves", dir, ids[mode]);
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    unsigned saved_seed, count;
    int ok = fgets(line, sizeof line, f) && strchr(line, '\n') &&
        sscanf(line, "PW3G1 %23s %u %u %c", tag, &saved_seed, &count, &extra) == 3 &&
        !strcmp(tag, ids[mode]) && count <= sizeof history / sizeof history[0] &&
        fread(history, 2, count, f) == count && fgetc(f) == EOF && !ferror(f);
    fclose(f);
    if (!ok) return 0;
    start_round(saved_seed);
    for (unsigned i = 0; i < count; ++i)
        if (!apply(history[i][0], history[i][1])) return 0;
    moves = count;
    return 1;
}

enum { NEW_ROUND = RECALL+1, EXIT_GAME };
typedef struct { rect area; int action, value; } Control;
static Control controls[128];
static int control_count;
static void control(rect area, const char *label, int action, int value, int marked) {
    if (control_count >= (int)(sizeof controls / sizeof controls[0])) abort();
    controls[control_count++] = (Control){area,action,value};
    fill(area.x,area.y,area.w,area.h,marked ? 0xCC : WHITE);
    frame(area.x,area.y,area.w,area.h,2,BLACK);
    int px = area.h < 70 ? 28 : 36;
    text_center(&f_ui_bold,px,area.x+area.w/2,area.y+(area.h-px)/2,label,BLACK);
}
static void small_board(void) {
    int tile = (W-100)/6, ox = (W-4*tile)/2, oy = 195;
    for (int i = 0; i < 16; ++i) {
        int x = ox+i%4*tile, y = oy+i/4*tile;
        char s[] = {small_grid[i], 0};
        control((rect){x,y,tile,tile},s,CELL,i,selected==i);
        if (mode == CAGES) {
            int cage = cage_at(i), first = 1;
            for (int j = 0; j < i; ++j) if (cage_at(j) == cage) first = 0;
            if (first) text(&f_ui,26,x+9,y+10,cage_label[cage],BLACK);
            if (!(i%4) || cage_at(i-1)!=cage) fill(x,y,6,tile,BLACK);
            if (i<4 || cage_at(i-4)!=cage) fill(x,y,tile,6,BLACK);
            if (i%4==3 || cage_at(i+1)!=cage) fill(x+tile-6,y,6,tile,BLACK);
            if (i>=12 || cage_at(i+4)!=cage) fill(x,y+tile-6,tile,6,BLACK);
        }
    }
    int y = oy+4*tile+18;
    if (mode == CROSS) {
        if (selected >= 0) {
            char s[120];
            snprintf(s,sizeof s,"%s %d: %s",down?"Down":"Across",
                     1+(down?selected%4:selected/4),
                     down?cross()->vertical[selected%4]:cross()->across[selected/4]);
            text_center(&f_ui,32,W/2,y,s,BLACK);
        }
        y += 55;
        int bw = (W-80)/9;
        for (int i = 0; i < 26; ++i) {
            char key[] = {(char)('A'+i),0};
            control((rect){40+i%9*bw,y+i/9*76,bw-4,70},key,KEY,'A'+i,0);
        }
        y += 234;
    } else {
        for (int i = 0; i < 4; ++i) {
            char s[] = {(char)('1'+i),0};
            control((rect){ox+i*tile,y,tile-4,80},s,KEY,'1'+i,0);
        }
        y += 100;
    }
    int bw = (W-100)/3;
    control((rect){50,y,bw-6,74},"Clear",KEY,0,0);
    control((rect){50+bw,y,bw-6,74},"Check",CHECK,0,0);
    if (mode == CROSS) control((rect){50+2*bw,y,bw-6,74},"Direction",FLIP_DIRECTION,0,0);
}
static void mahjong_board(void) {
    int tile = (W-100)/6;
    for (int i = 0; i < 32; ++i) {
        if (!present[i]) continue;
        int raised = i >= 24 ? 18 : 0;
        int x = 40+tile_col(i)*tile+raised, y = 300+tile_row(i)*tile-raised;
        char label[] = {tiles[i],0};
        control((rect){x,y,tile-5,tile-5},label,CELL,i,selected==i);
        if (raised) frame(x+5,y+5,tile-15,tile-15,3,0x60);
        if (tile_free(i)) fill(x+10,y+12,15,15,BLACK);
    }
    text_center(&f_ui,30,W/2,320+4*tile,"A dot marks each free tile.",BLACK);
}
static void word_board(void) {
    int tile=(W-150)/SIDE, ox=(W-tile*SIDE)/2, oy=202;
    if (mode == WORDS) {
        char score[120];
        snprintf(score,sizeof score,"P1: %d     P2: %d     Turn: P%d     Bag: %d",
                 words.points[0],words.points[1],words.player+1,words.remaining);
        text_center(&f_ui,32,W/2,145,score,BLACK);
    }
    for (int i=0;i<SQUARES;++i) {
        char label[] = {words.grid[i],0};
        if (mode==WORDS && i==SQUARES/2 && !label[0]) label[0]='*';
        control((rect){ox+i%SIDE*tile,oy+i/SIDE*tile,tile,tile},label,CELL,i,words.fresh[i]);
    }
    int y=oy+SIDE*tile+15, bw=(W-100)/HAND;
    for (int i=0;i<HAND;++i) {
        char label[]={words.rack[words.player][i],0};
        control((rect){50+i*bw,y,bw-5,72},label,KEY,i,selected==i);
    }
    y+=84;
    bw=(W-100)/3;
    control((rect){50,y,bw-6,68},"Recall",RECALL,0,0);
    control((rect){50+bw,y,bw-6,68},mode==SOLO?"Check":"Play",CHECK,0,0);
    if (mode==WORDS) control((rect){50+2*bw,y,bw-6,68},"Pass",PASS,0,0);
}
static void draw_round(void) {
    control_count=0;
    fill(0,0,W,H,WHITE);
    text_center(&f_ui_bold,50,W/2,25,titles[mode],BLACK);
    char fitted[128];
    text_fit(&f_ui,30,message,W-50,fitted,sizeof fitted);
    text_center(&f_ui,30,W/2,100,fitted,BLACK);
    if (mode<=CROSS) small_board();
    else if (mode==MAHJONG) mahjong_board();
    else word_board();
    control((rect){36,H-94,(W-90)/2,78},"New round",NEW_ROUND,0,0);
    control((rect){W/2+6,H-94,(W-90)/2,78},"Save & exit",EXIT_GAME,0,0);
    flip();
}

#include "pocket_test.h"
int main(int argc, char **argv) {
    if (argc==2 && !strcmp(argv[1],"--selftest")) return pocket_test();
    if (argc!=2) return 2;
    for (mode=CAGES; mode<MODE_COUNT && strcmp(argv[1],ids[mode]); ++mode) {}
    if (mode==MODE_COUNT) return 2;
    if (fb_open() || fonts_load()) return 1;
    input_open();
    if (!load_round(SAVE_DIR)) start_round((uint32_t)time(NULL));
    for (;;) {
        draw_round();
        event e;
        do { e=input_wait(60000); } while (e.type!=EV_TAP && e.type!=EV_POWER);
        if (e.type==EV_POWER) break;
        /* Later controls are visually on top of earlier controls. */
        for (int i=control_count-1; i>=0; --i) {
            Control c=controls[i];
            if (!hit(c.area,e.ux,e.uy)) continue;
            if (c.action==EXIT_GAME) {
                if (!changed || save_round(SAVE_DIR)) return 0;
                strcpy(message,"Could not save. Power exits without saving.");
            } else if (c.action==NEW_ROUND) {
                start_round(seed+1);
                moves=0; changed=1;
            } else if (moves == sizeof history / sizeof history[0]) {
                strcpy(message,"Move history full. Start a new round.");
            } else if (apply(c.action,c.value)) {
                history[moves][0]=c.action;
                history[moves++][1]=c.value;
                changed=1;
            }
            break;
        }
    }
    return changed && !save_round(SAVE_DIR) ? 1 : 0;
}
