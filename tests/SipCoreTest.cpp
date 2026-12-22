#include <pjsua2.hpp>
#include <iostream>

int main()
{
    pj::Endpoint endpoint;

    try
    {
        // 1. 创建 PJSIP 核心
        endpoint.libCreate();

        std::cout << "[1] PJSIP created successfully.\n";

        // 2. 初始化通信引擎
        pj::EpConfig config;

        config.logConfig.level = 4;
        config.logConfig.consoleLevel = 3;

        endpoint.libInit(config);

        std::cout << "[2] PJSIP initialized successfully.\n";

        // 3. 创建 UDP 传输接口
        pj::TransportConfig transportConfig;
        transportConfig.port = 5063;

        endpoint.transportCreate(
            PJSIP_TRANSPORT_UDP,
            transportConfig
        );

        std::cout << "[3] UDP transport created on port 5063.\n";

        // 4. 启动通信引擎
        endpoint.libStart();

        std::cout << "[4] SIP engine started successfully.\n";

        std::cout << "\nLabLink SIP Core is running!\n";
        std::cout << "Press Enter to exit...\n";

        std::cin.get();

        // 5. 释放资源
        endpoint.libDestroy();

        std::cout << "[5] SIP engine stopped successfully.\n";

        return 0;
    }
    catch (const pj::Error& error)
    {
        std::cerr << "PJSIP Error: "
            << error.info()
            << std::endl;

        return 1;
    }
}