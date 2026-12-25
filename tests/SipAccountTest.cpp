#include "SipAccount.h"
#include <chrono>
#include <iostream>
#include <conio.h>
#include <windows.h>
using lablink::SipAccount;
using State = SipAccount::State;

static bool waitFor(pj::Endpoint& ep, SipAccount& account, State pending, State expected) {
    using namespace std::chrono;
    auto deadline = steady_clock::now() + seconds(15);
    while (account.state() == pending) {
        if (steady_clock::now() >= deadline) {
            std::cerr << "Timeout: no confirmation from server.\n";
            return false;
        }
        ep.libHandleEvents(50);
    }
    std::cout << "SIP " << account.sipCode() << ", PJ status " << account.status() << '\n';
    return account.state() == expected;
}

static int test(pj::Endpoint& ep, bool recovery) {
    std::string server, user, password;
    std::cout << "Server IPv4 [192.168.56.10]: ";
    std::getline(std::cin, server);
    if (server.empty()) server = "192.168.56.10";
    std::cout << "Extension [1001]: ";
    std::getline(std::cin, user);
    if (user.empty()) user = "1001";
    if (server.find_first_not_of("0123456789.") != std::string::npos ||
        user.find_first_not_of("0123456789") != std::string::npos) return 1;

    std::cout << "SIP password (hidden): " << std::flush;
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode;
    bool console = GetConsoleMode(input, &mode);
    if (console && !SetConsoleMode(input, mode & ~ENABLE_ECHO_INPUT)) return 1;
    std::getline(std::cin, password);
    if (console) SetConsoleMode(input, mode);
    std::cout << '\n';
    if (password.empty()) return 1;

    SipAccount account;
    account.login(server, user, password);
    SecureZeroMemory(password.data(), password.size());
    if (!waitFor(ep, account, State::Registering, State::Online)) {
        std::cerr << "Registration failed or unconfirmed.\n";
        return 2;
    }
    std::cout << "REGISTERED. Press Enter to unregister.\n" << std::flush;
    auto end = std::chrono::steady_clock::now()+std::chrono::seconds(55);
    bool lost = false;
    while ((console || recovery) && account.state() == State::Online) {
        ep.libHandleEvents(50);
        account.checkNetwork();
        if (recovery) {
            if (std::chrono::steady_clock::now() > end) return 5;
            if (account.watch.offline()) lost = true;
            else if (lost) break;
        } else if (_kbhit() && _getch() == '\r') break;
    }
    if (account.state() != State::Online) {
        std::cerr << "Registration lost.\n";
        return 3;
    }
    account.logout();
    if (!waitFor(ep, account, State::Unregistering, State::Offline)) {
        std::cerr << "Unregistration not confirmed.\n";
        return 4;
    }
    std::cout << "UNREGISTERED.\n";
    return 0;
}

int main(int argc, char** argv) {
    try {
        pj::Endpoint ep;
        ep.libCreate();
        pj::EpConfig cfg;
        cfg.uaConfig.threadCnt = 0;
        cfg.uaConfig.mainThreadOnly = true;
        cfg.logConfig.consoleLevel = 2;
        ep.libInit(cfg);
        pj::TransportConfig udp;
        udp.port = 5063;
        ep.transportCreate(PJSIP_TRANSPORT_UDP, udp);
        ep.libStart();
        int result = test(ep, argc == 2 && std::string(argv[1]) == "--recovery");
        ep.libDestroy();
        return result;
    } catch (const pj::Error& e) {
        std::cerr << e.info() << '\n';
        return 1;
    }
}
