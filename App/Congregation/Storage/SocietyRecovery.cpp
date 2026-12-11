#include "SocietyRecovery.h"
#include <iiAccountManager>
#include <iiNetwork>
#include <algorithm>
#include <optional>
#include <thread>

namespace congregation::native {
SocietyRecoveryResult execute_society_recovery(const SocietyRecoveryRequest &request)
{
    using namespace ii::network::wire;
    const bool selection=!request.selectedPackage.empty();
    const bool local=selection && !request.localContainerId.empty();
    if (!request.socket.is_absolute() || request.timeout<=std::chrono::milliseconds::zero()
        || (!selection && request.deviceId.size()!=64)
        || (selection && !request.selectedPackage.is_absolute())) return {false,"container_recovery_unavailable"};
    const auto id=uuid();
    Object input{{"operation",Value(local ? "container-local-v1" : selection ? "container-select-v1" : "container-recover-v1")},
                 {"productId",Value("congregation")},{"appId",Value("com.iisacc.congregation.painter")},
                 {"deviceId",Value(request.deviceId)},{"requestId",Value(id)}};
    if (selection) {
        const auto path=request.selectedPackage.u8string();
        input.emplace("path",Value(std::string(reinterpret_cast<const char*>(path.data()),path.size())));
        if (local) input.emplace("containerId",Value(request.localContainerId));
    }
    const auto deadline=std::chrono::steady_clock::now()+request.timeout;
    const auto remaining=[&] { return std::max(std::chrono::milliseconds::zero(),
        std::chrono::duration_cast<std::chrono::milliseconds>(deadline-std::chrono::steady_clock::now())); };
    // The independent license session may be starting the daemon at the same
    // time. A short bounded retry avoids presenting onboarding during startup.
    const auto connectDeadline=std::min(deadline,std::chrono::steady_clock::now()+std::chrono::seconds(3));
    auto connection=iisacc::accounts::local::Connection::connect(request.socket,
        std::min(remaining(),std::chrono::milliseconds(250)));
    while (!connection && std::chrono::steady_clock::now()<connectDeadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        connection=iisacc::accounts::local::Connection::connect(request.socket,
            std::min(remaining(),std::chrono::milliseconds(250)));
    }
    if (!connection || !connection->send(json(Value(std::move(input))),remaining()))
        return {false,"container_recovery_unavailable"};
    const auto response=connection->receive(remaining());
    const auto root=response ? parse_json(*response,65536) : std::nullopt;
    if (!root || text(field(*root,"requestId"))!=id) return {false,"container_recovery_unavailable"};
    const auto code=text(field(*root,"code"));
    return {code=="container_connected",code.empty()?"container_recovery_unavailable":code};
}
}
