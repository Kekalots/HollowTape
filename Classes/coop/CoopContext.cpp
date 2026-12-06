#include "coop/CoopContext.h"

#include <fstream>

namespace {

std::unique_ptr<ht::coop::CoopSession> gSession;

}  // namespace

namespace CoopContext {

bool active() {
    return gSession != nullptr;
}

ht::coop::CoopSession* session() {
    return gSession.get();
}

void startHost(int port) {
    gSession = ht::coop::CoopSession::host(port);
}

void startJoin(const std::string& ip, int port) {
    gSession = ht::coop::CoopSession::join(ip, port);
}

void shutdown() {
    gSession.reset();
}

std::string hostIpOverride(const std::string& fallback) {
    std::ifstream in("host_ip.txt");
    if (!in.is_open()) {
        return fallback;
    }
    std::string line;
    while (std::getline(in, line)) {
        const std::size_t first = line.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) {
            continue;
        }
        const std::size_t last = line.find_last_not_of(" \t\r\n");
        const std::string trimmed = line.substr(first, last - first + 1);
        if (!trimmed.empty()) {
            return trimmed;
        }
    }
    return fallback;
}

}  // namespace CoopContext
