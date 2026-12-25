#include "MessageAccount.h"
#include <chrono>
#include <iostream>
#include <conio.h>
#include <windows.h>

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

static int test(pj::Endpoint& ep,bool local,bool first,bool second) {
    pj::AccountConfig cfg;
    std::string target;
    if (local) {
        cfg.idUri = second ? "sip:1002@127.0.0.1:15068" : "sip:1001@127.0.0.1:15067";
        target = first ? "sip:1002@127.0.0.1:15068" : "sip:1001@127.0.0.1:15067";
    } else {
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
        if (!console || !SetConsoleMode(input, mode & ~ENABLE_ECHO_INPUT)) return 1;
        std::getline(std::cin, password);
        if (console) SetConsoleMode(input, mode);
        std::cout << '\n';
        if (password.empty()) return 1;


        std::string peer;
        std::cout << "Peer extension [1002]: ";
        std::getline(std::cin,peer);
        if (peer.empty()) peer="1002";
        if (peer==user || peer.find_first_not_of("0123456789")!=std::string::npos) return 2;
        target="sip:"+peer+"@"+server;
        cfg.idUri="sip:"+user+"@"+server;
        cfg.regConfig.registrarUri="sip:"+server+":5060";
        cfg.regConfig.retryIntervalSec=0;
        cfg.sipConfig.authCreds.emplace_back("digest","*",user,0,password);
        SecureZeroMemory(password.data(),password.size());
    }
    const std::string text=u8"你好，LabLink！文字测试 123";
    bool got=false,ack=false;
    lablink::MessageAccount acc;
    acc.received=[&](const std::string& from,const std::string& body){
        std::cout << "Received " << from << " : " << body << std::endl;
        got=body==text;
    };
    acc.result=[&](std::uintptr_t id,int code){
        std::cout << "MESSAGE #" << id << " SIP " << code << std::endl;
        ack=id==1 && code>=200 && code<300;
    };
    acc.create(cfg);
    if (!local) {
        auto until=Clock::now()+15s;
        while (!acc.getInfo().regIsActive) {
            if (Clock::now()>until || acc.getInfo().regStatus>=300) {
                std::cerr << "Registration failed, SIP " << acc.getInfo().regStatus << '\n';
                return 3;
            }
            ep.libHandleEvents(50);
        }
        std::cout << "Registered. S = send Chinese test message, Q = quit." << std::endl;
    }
    auto until=Clock::now()+5s;
    std::uintptr_t id=0;
    if (local && !second) acc.sendText(target,text,++id);
    while (true) {
        ep.libHandleEvents(30);
        if (local) {
            if (second && got && !id) acc.sendText(target,text,++id);
            if (got && ack) break;
            if (Clock::now()>until) return 4;
        } else if (_kbhit()) {
            int key=_getch();
            if (key=='s'||key=='S') acc.sendText(target,text,++id);
            if (key=='q'||key=='Q') break;
        }
    }
    if (!local) {
        acc.setRegistration(false);
        until=Clock::now()+3s;
        while (acc.getInfo().regIsActive && Clock::now()<until) ep.libHandleEvents(50);
    }
    acc.shutdown();
    return 0;
}

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    std::string mode = argc==2 ? argv[1] : "";
    bool first = mode=="--first", second = mode=="--second";
    bool local = first || second || mode=="--loopback";
    try {
        pj::Endpoint ep;
        ep.libCreate();
        pj::EpConfig cfg;
        cfg.uaConfig.threadCnt = 0;
        cfg.uaConfig.mainThreadOnly = true;
        cfg.logConfig.consoleLevel = 2;
        ep.libInit(cfg);
        pj::TransportConfig udp;
        udp.port = local ? (second ? 15068 : 15067) : (mode=="--alternate-port" ? 5068 : 5067);
        if (local) udp.boundAddress="127.0.0.1";
        ep.transportCreate(PJSIP_TRANSPORT_UDP, udp);
        ep.libStart();
        ep.audDevManager().setNullDev();
        int result = test(ep,local,first,second);
        ep.libDestroy();
        return result;
    } catch (const pj::Error& e) {
        std::cerr << e.info() << '\n';
        return 1;
    }
}
