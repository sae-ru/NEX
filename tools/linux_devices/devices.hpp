#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

struct libusb_context;
struct libusb_device_handle;

namespace nexlinux {

enum class Kind { Serial, Hid, Usb };

struct DeviceSpec {
  const char *name;
  Kind kind;
  const char *path;
  int baud, dataBits, stopBits;
  char parity;
  bool rtscts;
  int vendor, product, interfaceNumber, readEndpoint, writeEndpoint;
  const char *usbSerial;
  const char *usbPort;
  bool interrupt;
};

struct BusSpec {
  const char *name;
  bool session;
  const char *destination;
  const char *path;
  const char *interfaceName;
  const char *member;
  const char *inputSignature;
};

struct Failure : std::runtime_error {
  const char *code;
  Failure(const char *code, std::string message) : std::runtime_error(std::move(message)), code(code) {}
};

using Bytes = std::vector<uint8_t>;
using Row = std::vector<std::string>;
using Rows = std::vector<Row>;
using Clock = std::chrono::steady_clock;

class Deadline {
  Clock::time_point end;
  std::function<void()> checkParent;
public:
  Deadline(int64_t milliseconds, std::function<void()> poll);
  int slice() const;
  void pause() const;
};

class Port {
  const DeviceSpec &spec;
  std::timed_mutex mutex;
  int fd = -1;
  bool exclusive = false;
  libusb_context *usbContext = nullptr;
  libusb_device_handle *usb = nullptr;

  std::unique_lock<std::timed_mutex> lock(const Deadline &deadline);
  bool healthy();
  bool openFile();
  bool openUsb(const Deadline &deadline);
  void reset() noexcept;
  void requireConnected();
  int transfer(Bytes &bytes, bool input, const Deadline &deadline);
public:
  explicit Port(const DeviceSpec &device) : spec(device) {}
  ~Port();
  void connect(const Deadline &deadline);
  bool close(const Deadline &deadline);
  Bytes read(int64_t maximum, const Deadline &deadline);
  int64_t write(const Bytes &payload, const Deadline &deadline);
};

Rows discover(std::string_view kind, const Deadline &deadline);
Row waitChange(std::string_view kind, const Deadline &deadline);
std::string busCall(const BusSpec &spec, const Row &arguments, const Deadline &deadline);

}
