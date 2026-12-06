#include <Print/PrintCupsServer.h>
#include <cups/http.h>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <sys/socket.h>
#include <utility>

using namespace congregation::native;
// The fake hostname encodes caller-owned test data. No network is contacted.
struct Server { int connects=0,closes=0,timeouts=0;bool correct=false,fail=false,timeout_correct=false; };
extern "C" {
const char* cupsServer(void) { return "fixture"; }
int ippPort(void) { return 631; }
http_encryption_t cupsEncryption(void) { return HTTP_ENCRYPTION_REQUIRED; }
http_t* httpConnect2(const char* host,int port,http_addrlist_t*,int family,http_encryption_t encryption,
                     int blocking,int timeout,int*) {
    auto* s=reinterpret_cast<Server*>(std::strtoull(host,nullptr,10));++s->connects;
    s->correct=port==631 && family==AF_UNSPEC && encryption==HTTP_ENCRYPTION_REQUIRED && blocking==1 && timeout==5000;
    return s->fail ? nullptr : reinterpret_cast<http_t*>(s);
}
void httpClose(http_t* connection) { ++reinterpret_cast<Server*>(connection)->closes; }
void httpSetTimeout(http_t* connection,double seconds,http_timeout_cb_t callback,void* context) {
    auto& s=*reinterpret_cast<Server*>(connection);++s.timeouts;s.timeout_correct=seconds==5.0 && !callback && !context;
}
}
namespace { void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); } }
int main() try {
    check(!cups_server_defaults({5000,false}),"A CUPS defaults query lacked explicit system authority");
    const auto defaults=cups_server_defaults({5000,true});
    check(defaults && defaults->host=="fixture" && defaults->port==631 &&
          defaults->encryption==CupsServerEncryption::required && defaults->timeout_ms==5000,
          "Explicit CUPS system defaults were not captured");
    Server s;const auto host=std::to_string(reinterpret_cast<std::uintptr_t>(&s));
    { auto opened=connect_cups_server({host,631,CupsServerEncryption::required,5000});
      check(opened && opened->connection() && s.connects==1 && s.correct && s.timeouts==1 && s.timeout_correct,
            "Explicit CUPS server settings or read/write timeout were not used");
      auto moved=std::move(*opened);check(moved.connection() && !opened->connection(),"Server ownership was duplicated"); }
    check(s.closes==1,"The server connection was not closed exactly once");
    Server fail;fail.fail=true;const auto failed_host=std::to_string(reinterpret_cast<std::uintptr_t>(&fail));
    check(!connect_cups_server({failed_host,631,CupsServerEncryption::required,5000}) && fail.connects==1 && fail.closes==0,
          "A failed CUPS connection fabricated or closed a handle");
    check(!connect_cups_server({host,0,CupsServerEncryption::required,5000}) && s.connects==1,
          "An invalid CUPS port contacted the server");
    check(!connect_cups_server({host,631,CupsServerEncryption::required,0}) && s.connects==1,
          "An invalid CUPS timeout contacted the server");
    std::cout << "PRINT_CUPS_SERVER_FAKE_OK\n";return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n';return 1; }
