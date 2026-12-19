// Provision a disposable test stream outside the application.
#include <cstdio>
#include <nats/nats.h>
int main(int argc, char **argv) {
  if (argc != 2)
    return 2;
  natsConnection *nc = nullptr;
  jsCtx *js = nullptr;
  jsStreamInfo *info = nullptr;
  jsStreamConfig cfg;
  const char *subjects[] = {"jobs"};
  auto status = natsConnection_ConnectTo(&nc, argv[1]);
  if (status == NATS_OK)
    status = natsConnection_JetStream(&js, nc, nullptr);
  if (status == NATS_OK)
    status = jsStreamConfig_Init(&cfg);
  if (status == NATS_OK) {
    cfg.Name = "SDK";
    cfg.Subjects = subjects;
    cfg.SubjectsLen = 1;
    cfg.Storage = js_MemoryStorage;
    status = js_AddStream(&info, js, &cfg, nullptr, nullptr);
  }
  std::fprintf(stderr, "Create SDK stream: %s\n", natsStatus_GetText(status));
  jsStreamInfo_Destroy(info);
  jsCtx_Destroy(js);
  natsConnection_Destroy(nc);
  nats_CloseAndWait(0);
  return status == NATS_OK ? 0 : 1;
}
