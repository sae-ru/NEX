#include "devices.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <type_traits>
#include <memory>
#include <systemd/sd-bus.h>

namespace nexlinux {
namespace {

void checked(int status, const char *message) {
  if (status < 0) throw Failure("E_DBUS", message);
}

template<class T> T number(const std::string &text) {
  T value{};
  const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
  if (result.ec != std::errc{} || result.ptr != text.data() + text.size())
    throw Failure("E_DBUS_ARGUMENT", "invalid numeric D-Bus argument");
  if constexpr (std::is_floating_point_v<T>) {
    if (!std::isfinite(value)) throw Failure("E_DBUS_ARGUMENT", "non-finite D-Bus argument");
  }
  return value;
}

template<class T> void appendNumber(sd_bus_message *message, char type, const std::string &text) {
  const auto value = number<T>(text);
  checked(sd_bus_message_append_basic(message, type, &value), "cannot append D-Bus number");
}

void append(sd_bus_message *message, char type, const std::string &text) {
  if (text.size() > 4096 || text.find('\0') != text.npos)
    throw Failure("E_DBUS_ARGUMENT", "D-Bus argument is too long or has NUL");
  switch (type) {
    case 's': case 'o': case 'g':
      checked(sd_bus_message_append_basic(message, type, text.c_str()), "cannot append D-Bus string or name");
      return;
    case 'b': {
      if (text != "true" && text != "false")
        throw Failure("E_DBUS_ARGUMENT", "D-Bus boolean must be true or false");
      const int value = text == "true";
      checked(sd_bus_message_append_basic(message, type, &value), "cannot append D-Bus boolean");
      return;
    }
    case 'y': return appendNumber<uint8_t>(message, type, text);
    case 'n': return appendNumber<int16_t>(message, type, text);
    case 'q': return appendNumber<uint16_t>(message, type, text);
    case 'i': return appendNumber<int32_t>(message, type, text);
    case 'u': return appendNumber<uint32_t>(message, type, text);
    case 'x': return appendNumber<int64_t>(message, type, text);
    case 't': return appendNumber<uint64_t>(message, type, text);
    case 'd': return appendNumber<double>(message, type, text);
    default: throw Failure("E_DBUS_ARGUMENT", "unsupported D-Bus input type");
  }
}

class JsonReply {
  std::string output;
  unsigned values = 0;

  void add(std::string_view text) {
    if (output.size() + text.size() > 65536)
      throw Failure("E_DEVICE_LIMIT", "D-Bus reply exceeds 65536 encoded bytes");
    output.append(text);
  }

  void quote(std::string_view text) {
    static constexpr char hex[] = "0123456789abcdef";
    add("\"");
    for (const unsigned char c : text) {
      if (c == '"' || c == '\\') {
        const char pair[] = {'\\', static_cast<char>(c)};
        add(std::string_view(pair, 2));
      } else if (c < 32) {
        const char code[] = {'\\', 'u', '0', '0', hex[c >> 4], hex[c & 15]};
        add(std::string_view(code, 6));
      } else {
        const char ch = static_cast<char>(c);
        add(std::string_view(&ch, 1));
      }
    }
    add("\"");
  }

  template<class T> void readNumber(sd_bus_message *message, char type) {
    T value{};
    checked(sd_bus_message_read_basic(message, type, &value), "cannot decode D-Bus number");
    std::array<char, 64> text{};
    const auto result = std::to_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{}) throw Failure("E_DBUS", "cannot format D-Bus number");
    quote(std::string_view(text.data(), result.ptr - text.data()));
  }

  void basic(sd_bus_message *message, char type) {
    switch (type) {
      case 's': case 'o': case 'g': {
        const char *value = nullptr;
        checked(sd_bus_message_read_basic(message, type, &value), "cannot decode D-Bus string");
        quote(value);
        return;
      }
      case 'b': {
        int value = 0;
        checked(sd_bus_message_read_basic(message, type, &value), "cannot decode D-Bus boolean");
        add(value ? "true" : "false");
        return;
      }
      case 'y': return readNumber<uint8_t>(message, type);
      case 'n': return readNumber<int16_t>(message, type);
      case 'q': return readNumber<uint16_t>(message, type);
      case 'i': return readNumber<int32_t>(message, type);
      case 'u': return readNumber<uint32_t>(message, type);
      case 'x': return readNumber<int64_t>(message, type);
      case 't': return readNumber<uint64_t>(message, type);
      case 'd': return readNumber<double>(message, type);
      default: throw Failure("E_DBUS_TYPE", "unsupported D-Bus reply type");
    }
  }

  void sequence(sd_bus_message *message, const Deadline &deadline, unsigned depth) {
    if (depth > 16) throw Failure("E_DEVICE_LIMIT", "D-Bus reply nesting exceeds 16");
    add("[");
    bool first = true;
    for (;;) {
      deadline.slice();
      char type = 0;
      const char *contents = nullptr;
      const int present = sd_bus_message_peek_type(message, &type, &contents);
      checked(present, "cannot inspect D-Bus reply");
      if (!present) break;
      if (++values > 4096) throw Failure("E_DEVICE_LIMIT", "D-Bus reply has more than 4096 values");
      if (!first) add(",");
      first = false;
      add("{\"type\":");
      quote(std::string_view(&type, 1));
      if (type == 'a' || type == 'r' || type == 'e' || type == 'v') {
        add(",\"signature\":");
        quote(contents);
        add(",\"value\":");
        checked(sd_bus_message_enter_container(message, type, contents), "cannot enter D-Bus container");
        sequence(message, deadline, depth + 1);
        checked(sd_bus_message_exit_container(message), "cannot exit D-Bus container");
      } else {
        add(",\"value\":");
        basic(message, type);
      }
      add("}");
    }
    add("]");
  }

public:
  std::string read(sd_bus_message *message, const Deadline &deadline) {
    sequence(message, deadline, 0);
    return std::move(output);
  }
};

int receive(sd_bus_message *message, void *data, sd_bus_error *) {
  *static_cast<sd_bus_message **>(data) = sd_bus_message_ref(message);
  return 1;
}
}

std::string busCall(const BusSpec &spec, const Row &arguments, const Deadline &deadline) {
  const std::string_view signature = spec.inputSignature;
  if (signature.size() != arguments.size())
    throw Failure("E_DBUS_ARGUMENT", "argument count differs from the configured D-Bus signature");
  deadline.slice();
  sd_bus *connection = nullptr;
  const int opened = spec.session ? sd_bus_open_user(&connection) : sd_bus_open_system(&connection);
  std::unique_ptr<sd_bus, decltype(&sd_bus_unref)> bus(connection, sd_bus_unref);
  checked(opened, "cannot open configured D-Bus");
  checked(sd_bus_set_allow_interactive_authorization(bus.get(), false), "cannot configure D-Bus authorization");
  sd_bus_message *raw = nullptr;
  const int created = sd_bus_message_new_method_call(bus.get(), &raw, spec.destination, spec.path, spec.interfaceName, spec.member);
  std::unique_ptr<sd_bus_message, decltype(&sd_bus_message_unref)> call(raw, sd_bus_message_unref);
  checked(created, "cannot create configured D-Bus method call");
  for (size_t index = 0; index < arguments.size(); ++index) append(call.get(), signature[index], arguments[index]);

  sd_bus_message *reply = nullptr;
  sd_bus_slot *pending = nullptr;
  deadline.slice();
  const int queued = sd_bus_call_async(bus.get(), &pending, call.get(), receive, &reply, 31000000);
  std::unique_ptr<sd_bus_slot, decltype(&sd_bus_slot_unref)> slot(pending, sd_bus_slot_unref);
  checked(queued, "cannot send D-Bus method call");
  while (!reply) {
    const auto slice = deadline.slice();
    const int processed = sd_bus_process(bus.get(), nullptr);
    checked(processed, "D-Bus connection failed");
    if (!processed) checked(sd_bus_wait(bus.get(), uint64_t(slice) * 1000), "D-Bus wait failed");
  }
  std::unique_ptr<sd_bus_message, decltype(&sd_bus_message_unref)> result(reply, sd_bus_message_unref);
  if (const auto *error = sd_bus_message_get_error(reply))
    throw Failure("E_DBUS_REMOTE", error->name ? error->name : "D-Bus method returned an error");
  return JsonReply().read(reply, deadline);
}

}
