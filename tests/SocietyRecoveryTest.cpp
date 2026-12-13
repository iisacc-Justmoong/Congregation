#include <Storage/SocietyRecovery.h>
#include <iiAccountManager>
#include <iiFileProvider>
#include <iiNetwork>
#include <iiSDKCore>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <iostream>
#include <stdexcept>
#include <thread>
#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#endif

using namespace congregation::native;
using namespace std::chrono_literals;
namespace {
void require(bool value,const char *message) { if (!value) throw std::runtime_error(message); }
#if defined(__unix__) || defined(__APPLE__)
// Unix socket addresses have a small platform-specific limit. Reserve a
// private, short-lived directory under the supplied test resources so that
// the fixture exercises the real same-user channel even in a deep checkout.
struct SocketFixture final {
    std::filesystem::path path;
    explicit SocketFixture(const std::filesystem::path& parent) {
        auto pattern=(parent/".ipc-XXXXXX").string();
        const auto created=::mkdtemp(pattern.data());
        if (!created) throw std::runtime_error("cannot create private broker fixture");
        path=created;
    }
    ~SocketFixture() { std::error_code error; std::filesystem::remove_all(path,error); }
};
#endif
}
int main(int argc,char **argv) try {
    require(society_recovery_next(SocietyRecoveryPhase::local,true,false)==SocietyRecoveryNext::connected,
            "local success should not need account recovery");
    require(society_recovery_next(SocietyRecoveryPhase::local,false,true)==SocietyRecoveryNext::account &&
            society_recovery_next(SocietyRecoveryPhase::local,false,false)==SocietyRecoveryNext::waitForDevice,
            "local failure must try or await the account before onboarding");
    require(society_recovery_next(SocietyRecoveryPhase::account,true,true)==SocietyRecoveryNext::connected &&
            society_recovery_next(SocietyRecoveryPhase::account,false,true)==SocietyRecoveryNext::onboarding,
            "account outcome did not control onboarding");
#if defined(__unix__) || defined(__APPLE__)
    require(argc==2,"missing resources path");
    const auto parent=std::filesystem::absolute(argv[1]);
    std::filesystem::create_directories(parent);
    SocketFixture fixture(parent);
    const auto socket=fixture.path/"broker.sock";
    auto listener=iisacc::accounts::local::Listener::listen(socket);
    if (!listener) throw std::runtime_error("cannot listen on same-user fixture socket: "+listener.error());
    std::atomic_bool valid{true};
    // Hold the first reply until the UI has processed its heartbeat. This
    // asserts ordering without depending on machine load or sleep duration.
    std::promise<void> releaseAccountReply;
    auto accountReplyReleased=releaseAccountReply.get_future();
    std::promise<void> accountRequestReceived;
    auto accountRequestArrived=accountRequestReceived.get_future();
    std::thread server([&] {
        using namespace ii::network::wire;
        for (int i=0;i<3;++i) {
            auto peer=listener->accept(); if (!peer) { valid=false; return; }
            auto body=peer->receive(2s); auto request=body ? parse_json(*body,65536) : std::nullopt;
            if (!request) { valid=false; return; }
            const auto operation=text(field(*request,"operation"));
            if ((i==0 && (operation!="container-recover-v1" || text(field(*request,"deviceId"))!=std::string(64,'a'))) ||
                (i==1 && (operation!="container-select-v1" || text(field(*request,"path"))!="/fixture/Society.societycontainer")) ||
                (i==2 && (operation!="container-local-v1" || text(field(*request,"containerId"))!="cache-id")))
                valid=false;
            if (i==0) {
                accountRequestReceived.set_value();
                if (accountReplyReleased.wait_for(5s)!=std::future_status::ready) valid=false;
            }
            Object reply{{"requestId",Value(i==1 ? "wrong-request" : text(field(*request,"requestId")))},
                         {"code",Value("container_connected")}};
            if (!peer->send(json(Value(std::move(reply))),2s)) valid=false;
        }
    });
    ii::runtime::EventLoop ui;
    bool heartbeat=false;
    auto account=std::async(std::launch::async,[&] {
        return execute_society_recovery({socket,{},std::string(64,'a'),2s});
    });
    const bool waiting=accountRequestArrived.wait_for(2s)==std::future_status::ready;
    const bool posted=bool(ui.post([&] { heartbeat=true; }));
    if (posted) ui.poll();
    const bool responsive=waiting && posted && heartbeat && account.wait_for(0ms)!=std::future_status::ready;
    releaseAccountReply.set_value();
    const auto recovered=account.get();
    const auto forged=execute_society_recovery({socket,"/fixture/Society.societycontainer",{},2s});
    const auto local=execute_society_recovery({socket,"/fixture/Society.societycontainer",{},2s,"cache-id"});
    server.join();
    require(responsive,"delayed account recovery blocked the UI heartbeat");
    require(recovered.connected && !forged.connected && local.connected && valid.load(),"broker result or request binding was invalid");
    const auto delayedSocket=fixture.path/"later.sock";
    std::thread delayed([&] {
        using namespace ii::network::wire;
        std::this_thread::sleep_for(250ms);
        auto later=iisacc::accounts::local::Listener::listen(delayedSocket);
        if (!later) { valid=false; return; }
        auto peer=later->accept(); if (!peer) { valid=false; return; }
        auto bytes=peer->receive(2s); const auto input=bytes ? parse_json(*bytes,65536) : std::nullopt;
        if (!input) { valid=false; return; }
        Object reply{{"requestId",Value(text(field(*input,"requestId")))},{"code",Value("container_connected")}};
        if (!peer->send(json(Value(std::move(reply))),2s)) valid=false;
    });
    const auto startedLater=execute_society_recovery({delayedSocket,{},std::string(64,'a'),2s});
    delayed.join();
    require(startedLater.connected && valid.load(),"recovery did not wait for the starting Society broker");
#else
    (void)argc; (void)argv;
#endif
    std::cout << "Society recovery: ok\n";
    return 0;
} catch(const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
