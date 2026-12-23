/* Native PS5 first-playable build: the desktop TLS relay is unavailable. */
#include <atomic>
#include <string>
#include <vector>

struct VoiceWsMessage {
    std::vector<unsigned char> bytes;
    bool binary = false;
    Uint64 at = 0;
};

class VoiceWs {
public:
    std::atomic<int> status{-1};
    VoiceWs(const std::string &, const std::string &, int, const std::string &,
            bool = false, void (*)(void *) = nullptr, void * = nullptr) {}
    bool read(VoiceWsMessage &) { return false; }
    void send(const void *, size_t, bool) {}
    void text(const std::string &) {}
};
