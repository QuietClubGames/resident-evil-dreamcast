// Link audit only: forces the real PC game loop into the Dreamcast link graph.
// This does not initialize a game or produce a playable ELF. Do not ship it.
extern int game_loop(void);
extern void game_start(void);

int main(int argc, char **) {
    if(argc == -1) {
        game_start();
        return game_loop();
    }
    return 0;
}
