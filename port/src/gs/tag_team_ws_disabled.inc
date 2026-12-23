/* Native PS5 first-playable build: TLS TAG TEAM relay is unavailable. */
#define TT_WS_RING 1024
static struct {
    SDL_Mutex *lock;
    SDL_Condition *receiveReady;
    SDL_AtomicInt status;
    unsigned inRead, inWrite;
} sTagWs;

static void TagWs_Close(void) {}
static int TagWs_Open(const char *, const char *) { SDL_SetAtomicInt(&sTagWs.status, -1); return 0; }
static int TagWs_Send(const unsigned char *) { return 0; }
static int TagWs_Read(unsigned char *, Uint64 *) { return -1; }
static void TagWs_QueueCounts(unsigned *rx, unsigned *tx) { *rx = *tx = 0; }
static void TagWs_Wait(unsigned ms) { SDL_Delay(ms); }
