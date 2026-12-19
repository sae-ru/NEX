#include "../tools/jetstream_provider/catalogue.hpp"
#include <iostream>
#include <stdexcept>

int main() {
  auto read = [](const std::string &body) {
    auto json =
        R"({"schema":"nex.jetstream-endpoints/1","endpoints":{"local":)" +
        body + "}}";
    return nex_js::parseCatalogue(json).at(0);
  };
  auto compose =
      read(R"({"url":"nats://nats:4222","transport":"compose","pool":3})");
  if (compose.pool != 3 || compose.url != "nats://nats:4222")
    return 1;
  read(R"({"url":"nats://127.0.0.1:4222"})");
  read(R"({"url":"nats://[::1]:4222"})");
  for (
      auto bad :
      {R"({"url":"nats://nats:4222"})",
       R"({"url":"nats://host.invalid:4222","transport":"compose"})",
       R"({"url":"nats://nats:4222","transport":"compose","pool":0})",
       R"({"url":"nats://nats:4222","transport":"compose","pool":9})",
       R"({"url":"nats://nats:4222","transport":"compose","credentials":"abc"})",
       R"({"url":"nats://localhost:4222","url":"nats://127.0.0.1:4222"})",
       R"({"url":"nats://127.0.0.1:0"})", R"({"url":"tls://nats:4222"})"}) {
    try {
      read(bad);
    } catch (const std::exception &) {
      continue;
    }
    std::cerr << "unexpected endpoint acceptance\n";
    return 1;
  }
  std::cout << "JetStream endpoint catalogue OK\n";
}
