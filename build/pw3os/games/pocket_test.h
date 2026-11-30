/* Runs in the production ARM executable without opening framebuffer or input. */
#define VERIFY(expr) do { if (!(expr)) { fprintf(stderr,"Failed at line %d: %s\n",__LINE__,#expr); return 1; } } while (0)
static int pocket_test(void) {
    for (unsigned s=0; s<8; ++s) {
        mode=CAGES; start_round(s);
        for (int i=0;i<16;++i) {
            VERIFY(apply(CELL,i)); VERIFY(apply(KEY,cage_answer[base_cell(i)]));
        }
        VERIFY(apply(CHECK,0) && completed);
    }
    for (unsigned s=0; s<2; ++s) {
        mode=CROSS; start_round(s);
        for (int i=0;i<16;++i) {
            VERIFY(apply(CELL,i)); VERIFY(apply(KEY,cross()->answer[i]));
        }
        VERIFY(apply(CHECK,0) && completed);
    }
    for (unsigned s=0; s<128; ++s) {
        mode=MAHJONG; start_round(s);
        VERIFY(!tile_free(7));
        for (int pair=0;pair<16;++pair) {
            int found=0;
            for (int i=0;i<32 && !found;++i)
                for (int j=i+1;j<32 && !found;++j)
                    if (tile_free(i) && tile_free(j) && tiles[i]==tiles[j]) {
                        VERIFY(apply(CELL,i) && apply(CELL,j)); found=1;
                    }
            VERIFY(found);
        }
        VERIFY(completed);
    }
    mode=SOLO; start_round(0);
    memcpy(words.rack[0],"STARCRT",HAND);
    int coords[]={38,39,40,41,31,49,58}; /* STAR across, CART down, shared A. */
    for (int i=0;i<HAND;++i) VERIFY(apply(KEY,i) && apply(CELL,coords[i]));
    VERIFY(apply(CHECK,0) && words.finished);
    VERIFY(known_word("RAIN",4) && !known_word("ZZZZZZZZ",8));
    mode=WORDS; start_round(1);
    memcpy(words.rack[0],"CATDOGS",HAND);
    VERIFY(place_letter(&words,0,39) && place_letter(&words,1,40) && place_letter(&words,2,41));
    VERIFY(apply(CHECK,0) && words.player==1 && words.points[0]==5);
    memcpy(words.rack[1],"RATAAAA",HAND);
    VERIFY(place_letter(&words,0,0) && place_letter(&words,1,1));
    VERIFY(apply(CHECK,0) && words.player==1 && !words.points[1]);
    VERIFY(apply(RECALL,0));
    VERIFY(place_letter(&words,0,31) && place_letter(&words,2,49)); /* RAT through A */
    VERIFY(apply(CHECK,0) && words.player==0 && words.points[1]==3);
    for (int i=0;i<4;++i) VERIFY(apply(PASS,0));
    VERIFY(words.finished);

    char dir[]="/tmp/pw3-game-test-XXXXXX", path[128];
    VERIFY(mkdtemp(dir));
    mode=CROSS; start_round(1); moves=2;
    history[0][0]=CELL; history[0][1]=0;
    history[1][0]=KEY; history[1][1]='C';
    VERIFY(save_round(dir)); start_round(2);
    VERIFY(load_round(dir) && seed==1 && small_grid[0]=='C');
    snprintf(path,sizeof path,"%s/%s.moves",dir,ids[mode]);
    FILE *bad=fopen(path,"wb"); VERIFY(bad);
    fputs("PW3G1 crossword 1 2\n",bad); fclose(bad);
    VERIFY(!load_round(dir)); unlink(path); rmdir(dir);
    puts("PASS cages, crosswords, 128 Mahjong deals, solo and scored words, save/reload");
    return 0;
}
