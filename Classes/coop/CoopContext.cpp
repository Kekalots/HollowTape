#include "coop/CoopContext.h"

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

}  // namespace CoopContext
