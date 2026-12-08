#include "devices.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <fstream>
#include <libudev.h>
#include <libusb.h>
#include <linux/hidraw.h>
#include <memory>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <termios.h>
#include <thread>
#include <unistd.h>

namespace nexlinux {
namespace {
using namespace std::chrono;

void ioError(const char *operation, int error) {
  if (error == EACCES || error == EPERM)
    throw Failure("E_DEVICE_PERMISSION", operation);
  if (error == ENODEV || error == ENXIO || error == EIO || error == EPIPE)
    throw Failure("E_DEVICE_DISCONNECTED", operation);
  if (error == EBUSY)
    throw Failure("E_DEVICE_BUSY", operation);
  throw Failure("E_DEVICE_IO", operation);
}

short waitFd(int fd, short events, const Deadline &deadline) {
  for (;;) {
    pollfd item{fd, events, 0};
    const int ready = ::poll(&item, 1, deadline.slice());
    if (ready > 0) return item.revents;
    if (ready < 0 && errno != EINTR) ioError("device poll failed", errno);
  }
}

bool gone(short events) {
  return events & (POLLERR | POLLHUP | POLLNVAL);
}

speed_t baudRate(int speed) {
  switch (speed) {
    case 1200: return B1200;
    case 2400: return B2400;
    case 4800: return B4800;
    case 9600: return B9600;
    case 19200: return B19200;
    case 38400: return B38400;
    case 57600: return B57600;
    case 115200: return B115200;
    case 230400: return B230400;
    case 460800: return B460800;
    case 921600: return B921600;
  }
  throw Failure("E_DEVICE_CONFIG", "unsupported baud rate");
}

void configureSerial(int fd, const DeviceSpec &spec) {
  termios terminal{};
  if (tcgetattr(fd, &terminal) < 0) ioError("cannot read serial settings", errno);
  cfmakeraw(&terminal);
  terminal.c_cflag &= ~(CSIZE | PARENB | PARODD | CSTOPB | CRTSCTS);
  terminal.c_cflag |= CLOCAL | CREAD | (spec.dataBits == 7 ? CS7 : CS8);
  if (spec.stopBits == 2) terminal.c_cflag |= CSTOPB;
  if (spec.parity != 'n') {
    terminal.c_cflag |= PARENB;
    terminal.c_iflag |= INPCK;
    if (spec.parity == 'o') terminal.c_cflag |= PARODD;
  }
  if (spec.rtscts) terminal.c_cflag |= CRTSCTS;
  terminal.c_cc[VMIN] = 1;
  terminal.c_cc[VTIME] = 0;
  const speed_t speed = baudRate(spec.baud);
  if (cfsetispeed(&terminal, speed) < 0 || cfsetospeed(&terminal, speed) < 0 ||
      tcsetattr(fd, TCSANOW, &terminal) < 0)
    ioError("cannot set serial mode", errno);
}

std::string_view subsystem(std::string_view kind) {
  if (kind == "serial") return "tty";
  if (kind == "hid") return "hidraw";
  if (kind == "usb") return "usb";
  throw Failure("E_DEVICE_CONFIG", "expected serial, hid or usb");
}

std::string ascii(const char *text) {
  static constexpr char hex[] = "0123456789ABCDEF";
  std::string value;
  if (!text) return value;
  for (size_t index = 0; text[index] && index < 256; ++index) {
    const auto c = static_cast<unsigned char>(text[index]);
    if (c >= 32 && c < 127 && c != '%') value += char(c);
    else {
      value += '%';
      value += hex[c >> 4];
      value += hex[c & 15];
    }
  }
  return value;
}

bool relevant(udev_device *device, std::string_view kind) {
  if (!udev_device_get_devnode(device)) return false;
  const char *type = udev_device_get_devtype(device);
  if (kind == "usb") return type && std::string_view(type) == "usb_device";
  if (kind == "hid") return true;
  const std::string_view name = udev_device_get_sysname(device);
  const std::string_view sysPath = udev_device_get_syspath(device);
  return !sysPath.starts_with("/sys/devices/virtual/tty/") || name.starts_with("rfcomm");
}

Row deviceRow(udev_device *device, std::string_view kind) {
  const char *node = udev_device_get_devnode(device);
  const char *path = node;
  const char *byPath = nullptr;
  for (auto *entry = udev_device_get_devlinks_list_entry(device); entry; entry = udev_list_entry_get_next(entry)) {
    const char *link = udev_list_entry_get_name(entry);
    if (std::string_view(link).starts_with("/dev/serial/by-id/")) {
      path = link;
      break;
    }
    if (std::string_view(link).starts_with("/dev/serial/by-path/")) byPath = link;
  }
  if (path == node && byPath) path = byPath;
  udev_device *usb = kind == "usb" ? device : udev_device_get_parent_with_subsystem_devtype(device, "usb", "usb_device");
  return {ascii(path), ascii(udev_device_get_syspath(device)),
          usb ? ascii(udev_device_get_sysattr_value(usb, "idVendor")) : "",
          usb ? ascii(udev_device_get_sysattr_value(usb, "idProduct")) : "",
          usb ? ascii(udev_device_get_sysattr_value(usb, "serial")) : "",
          usb ? ascii(udev_device_get_sysname(usb)) : ""};
}

void usbError(int code) {
  if (code == LIBUSB_ERROR_NO_DEVICE) throw Failure("E_DEVICE_DISCONNECTED", "USB device removed");
  if (code == LIBUSB_ERROR_ACCESS) throw Failure("E_DEVICE_PERMISSION", "USB interface is not accessible");
  if (code == LIBUSB_ERROR_BUSY) throw Failure("E_DEVICE_BUSY", "USB interface already claimed");
  if (code == LIBUSB_ERROR_TIMEOUT) throw Failure("E_DEVICE_TIMEOUT", "USB transfer timed out");
  throw Failure("E_DEVICE_IO", libusb_error_name(code));
}

const auto freeUsbList = [](libusb_device **devices) { libusb_free_device_list(devices, 1); };
using UsbList = std::unique_ptr<libusb_device *, decltype(freeUsbList)>;

std::string usbPort(libusb_device *device) {
  std::array<uint8_t, 8> ports{};
  const int count = libusb_get_port_numbers(device, ports.data(), ports.size());
  if (count <= 0) return {};
  std::string result = std::to_string(libusb_get_bus_number(device)) + "-";
  for (int i = 0; i < count; ++i) {
    if (i) result += '.';
    result += std::to_string(ports[i]);
  }
  return result;
}
}

Deadline::Deadline(int64_t milliseconds, std::function<void()> poll) : checkParent(std::move(poll)) {
  if (milliseconds < 1 || milliseconds > 30000)
    throw Failure("E_DEVICE_CONFIG", "timeout must be 1..30000 ms");
  end = Clock::now() + std::chrono::milliseconds(milliseconds);
}

int Deadline::slice() const {
  checkParent();
  const auto left = std::chrono::ceil<std::chrono::milliseconds>(end - Clock::now()).count();
  if (left <= 0) throw Failure("E_DEVICE_TIMEOUT", "device deadline expired");
  return static_cast<int>(std::min<int64_t>(left, 20));
}

void Deadline::pause() const {
  std::this_thread::sleep_for(std::chrono::milliseconds(slice()));
}

Rows discover(std::string_view kind, const Deadline &deadline) {
  const auto filter = subsystem(kind);
  std::unique_ptr<udev, decltype(&udev_unref)> context(udev_new(), udev_unref);
  if (!context) throw Failure("E_DEVICE_IO", "cannot initialize udev");
  std::unique_ptr<udev_enumerate, decltype(&udev_enumerate_unref)> listing(udev_enumerate_new(context.get()), udev_enumerate_unref);
  if (!listing || udev_enumerate_add_match_subsystem(listing.get(), filter.data()) < 0 ||
      udev_enumerate_scan_devices(listing.get()) < 0)
    throw Failure("E_DEVICE_IO", "udev scan failed");
  Rows result;
  for (auto *entry = udev_enumerate_get_list_entry(listing.get()); entry; entry = udev_list_entry_get_next(entry)) {
    deadline.slice();
    std::unique_ptr<udev_device, decltype(&udev_device_unref)> device(
        udev_device_new_from_syspath(context.get(), udev_list_entry_get_name(entry)), udev_device_unref);
    if (device && relevant(device.get(), kind)) result.push_back(deviceRow(device.get(), kind));
    if (result.size() > 128) throw Failure("E_DEVICE_LIMIT", "more than 128 devices matched");
  }
  std::sort(result.begin(), result.end());
  return result;
}

Row waitChange(std::string_view kind, const Deadline &deadline) {
  const auto filter = subsystem(kind);
  std::unique_ptr<udev, decltype(&udev_unref)> context(udev_new(), udev_unref);
  if (!context) throw Failure("E_DEVICE_IO", "cannot initialize udev");
  std::unique_ptr<udev_monitor, decltype(&udev_monitor_unref)> monitor(
      udev_monitor_new_from_netlink(context.get(), "udev"), udev_monitor_unref);
  if (!monitor || udev_monitor_filter_add_match_subsystem_devtype(monitor.get(), filter.data(),
        kind == "usb" ? "usb_device" : nullptr) < 0 || udev_monitor_enable_receiving(monitor.get()) < 0)
    throw Failure("E_DEVICE_IO", "cannot subscribe to udev");
  for (;;) {
    if (gone(waitFd(udev_monitor_get_fd(monitor.get()), POLLIN, deadline)))
      throw Failure("E_DEVICE_IO", "udev monitor disconnected");
    std::unique_ptr<udev_device, decltype(&udev_device_unref)> device(
        udev_monitor_receive_device(monitor.get()), udev_device_unref);
    if (device && relevant(device.get(), kind)) {
      auto row = deviceRow(device.get(), kind);
      row.insert(row.begin(), ascii(udev_device_get_action(device.get())));
      return row;
    }
  }
}

std::unique_lock<std::timed_mutex> Port::lock(const Deadline &deadline) {
  std::unique_lock guard(mutex, std::defer_lock);
  while (!guard.try_lock_for(std::chrono::milliseconds(deadline.slice()))) {}
  deadline.slice();
  return guard;
}

bool Port::healthy() {
  if (usb) {
    libusb_device **list = nullptr;
    const ssize_t count = libusb_get_device_list(usbContext, &list);
    if (count < 0) usbError(static_cast<int>(count));
    UsbList devices(list, freeUsbList);
    return std::find(list, list + count, libusb_get_device(usb)) != list + count;
  }
  if (fd < 0) return false;
  struct stat current{}, running{};
  pollfd item{fd, 0, 0};
  return stat(spec.path, &current) == 0 && fstat(fd, &running) == 0 &&
      current.st_dev == running.st_dev && current.st_ino == running.st_ino &&
      current.st_rdev == running.st_rdev && ::poll(&item, 1, 0) >= 0 && !gone(item.revents);
}

bool Port::openFile() {
  std::unique_ptr<char, decltype(&free)> resolved(realpath(spec.path, nullptr), free);
  if (!resolved) {
    if (errno == ENOENT || errno == ENOTDIR || errno == ENXIO) return false;
    ioError("cannot resolve device path", errno);
  }
  if (!std::string_view(resolved.get()).starts_with("/dev/"))
    throw Failure("E_DEVICE_CONFIG", "device path resolves outside /dev");
  fd = ::open(resolved.get(), O_RDWR | O_CLOEXEC | O_NONBLOCK | O_NOCTTY | O_NOFOLLOW);
  if (fd < 0) {
    if (errno == ENOENT || errno == ENODEV || errno == ENXIO || errno == EIO) return false;
    ioError("cannot open device", errno);
  }
  try {
    struct stat info{};
    if (fstat(fd, &info) < 0 || !S_ISCHR(info.st_mode))
      throw Failure("E_DEVICE_CONFIG", "expected a character device");
    if (!healthy()) {
      reset();
      return false;
    }
    if (spec.kind == Kind::Serial) {
      if (ioctl(fd, TIOCEXCL) < 0) ioError("cannot claim serial port", errno);
      exclusive = true;
      configureSerial(fd, spec);
    } else {
      int descriptorSize = 0;
      if (ioctl(fd, HIDIOCGRDESCSIZE, &descriptorSize) < 0)
        ioError("device is not a Linux hidraw interface", errno);
    }
    return true;
  } catch (...) {
    reset();
    throw;
  }
}

bool Port::openUsb(const Deadline &deadline) {
  if (!usbContext) {
    const int result = libusb_init(&usbContext);
    if (result < 0) usbError(result);
  }
  libusb_device **list = nullptr;
  const ssize_t count = libusb_get_device_list(usbContext, &list);
  if (count < 0) usbError(static_cast<int>(count));
  UsbList devices(list, freeUsbList);
  std::unique_ptr<libusb_device_handle, decltype(&libusb_close)> selected(nullptr, libusb_close);
  for (ssize_t i = 0; i < count; ++i) {
    deadline.slice();
    libusb_device_descriptor descriptor{};
    auto *device = list[i];
    if (libusb_get_device_descriptor(device, &descriptor) < 0 ||
        descriptor.idVendor != spec.vendor || descriptor.idProduct != spec.product) continue;
    const std::string port = usbPort(device);
    if (port.empty() || (*spec.usbPort && port != spec.usbPort)) continue;
    if (*spec.usbSerial) {
      // The kernel has already read this during enumeration. Avoid another
      // potentially blocking device control request while matching a policy.
      std::ifstream sysfs("/sys/bus/usb/devices/" + port + "/serial");
      std::array<char, 130> serial{};
      if (!sysfs.getline(serial.data(), serial.size()) || std::string_view(serial.data()) != spec.usbSerial) continue;
    }
    libusb_device_handle *raw = nullptr;
    const int result = libusb_open(device, &raw);
    if (result == LIBUSB_ERROR_NO_DEVICE) continue;
    if (result < 0) usbError(result);
    std::unique_ptr<libusb_device_handle, decltype(&libusb_close)> candidate(raw, libusb_close);
    if (selected) throw Failure("E_DEVICE_CONFIG", "multiple USB devices match the configured identity");
    selected = std::move(candidate);
  }
  if (!selected) return false;
  const int result = libusb_claim_interface(selected.get(), spec.interfaceNumber);
  if (result == LIBUSB_ERROR_NO_DEVICE) return false;
  if (result < 0) usbError(result);
  usb = selected.release();
  return true;
}

void Port::reset() noexcept {
  if (fd >= 0) {
    if (exclusive) ioctl(fd, TIOCNXCL);
    exclusive = false;
    ::close(fd);
    fd = -1;
  }
  if (usb) {
    libusb_release_interface(usb, spec.interfaceNumber);
    libusb_close(usb);
    usb = nullptr;
  }
}

Port::~Port() {
  reset();
  if (usbContext) libusb_exit(usbContext);
}

void Port::connect(const Deadline &deadline) {
  auto guard = lock(deadline);
  if (healthy()) return;
  reset();
  for (;;) {
    deadline.slice();
    if (spec.kind == Kind::Usb ? openUsb(deadline) : openFile()) return;
    deadline.pause();
  }
}

bool Port::close(const Deadline &deadline) {
  auto guard = lock(deadline);
  const bool opened = fd >= 0 || usb;
  reset();
  return opened;
}

void Port::requireConnected() {
  if (healthy()) return;
  reset();
  throw Failure("E_DEVICE_DISCONNECTED", "device is disconnected; call connect to reopen");
}

int Port::transfer(Bytes &bytes, bool input, const Deadline &deadline) {
  const int endpoint = input ? spec.readEndpoint : spec.writeEndpoint;
  if (endpoint == 0) throw Failure("E_DEVICE_CONFIG", "USB direction is not granted");
  std::unique_ptr<libusb_transfer, decltype(&libusb_free_transfer)> transfer(libusb_alloc_transfer(0), libusb_free_transfer);
  if (!transfer) throw std::bad_alloc();
  int completed = 0;
  auto callback = [](libusb_transfer *value) { *static_cast<int *>(value->user_data) = 1; };
  auto fill = spec.interrupt ? libusb_fill_interrupt_transfer : libusb_fill_bulk_transfer;
  fill(transfer.get(), usb, endpoint, bytes.data(), static_cast<int>(bytes.size()), callback, &completed, 0);
  deadline.slice();
  const int submitted = libusb_submit_transfer(transfer.get());
  if (submitted == LIBUSB_ERROR_NO_DEVICE) reset();
  if (submitted < 0) usbError(submitted);
  try {
    while (!completed) {
      timeval slice{0, deadline.slice() * 1000};
      const int result = libusb_handle_events_timeout_completed(usbContext, &slice, &completed);
      if (result < 0 && result != LIBUSB_ERROR_INTERRUPTED) usbError(result);
    }
  } catch (...) {
    if (!completed) libusb_cancel_transfer(transfer.get());
    while (!completed) {
      timeval slice{0, 20000};
      libusb_handle_events_timeout_completed(usbContext, &slice, &completed);
    }
    if (transfer->status == LIBUSB_TRANSFER_NO_DEVICE) reset();
    throw;
  }
  if (transfer->status == LIBUSB_TRANSFER_NO_DEVICE) {
    reset();
    throw Failure("E_DEVICE_DISCONNECTED", "USB device removed");
  }
  if (transfer->status != LIBUSB_TRANSFER_COMPLETED)
    throw Failure("E_DEVICE_IO", "USB transfer did not complete");
  return transfer->actual_length;
}

Bytes Port::read(int64_t maximum, const Deadline &deadline) {
  if (maximum < 1 || maximum > 65536) throw Failure("E_DEVICE_LIMIT", "read size must be 1..65536");
  auto guard = lock(deadline);
  requireConnected();
  Bytes output(static_cast<size_t>(maximum));
  if (usb) {
    output.resize(transfer(output, true, deadline));
    return output;
  }
  for (;;) {
    const auto events = waitFd(fd, POLLIN, deadline);
    if (events & POLLIN) {
      const ssize_t count = ::read(fd, output.data(), output.size());
      if (count > 0) {
        output.resize(count);
        return output;
      }
      if (count < 0 && (errno == EINTR || errno == EAGAIN)) continue;
      if (count < 0 && !gone(events)) ioError("device read failed", errno);
    }
    reset();
    throw Failure("E_DEVICE_DISCONNECTED", "device removed during read");
  }
}

int64_t Port::write(const Bytes &payload, const Deadline &deadline) {
  if (payload.empty() || payload.size() > 65536)
    throw Failure("E_DEVICE_LIMIT", "write size must be 1..65536");
  auto guard = lock(deadline);
  requireConnected();
  if (usb) {
    auto pending = payload;
    const int count = transfer(pending, false, deadline);
    if (static_cast<size_t>(count) != pending.size())
      throw Failure("E_DEVICE_PARTIAL", "short USB write; do not replay automatically");
    return count;
  }
  size_t offset = 0;
  try {
    while (offset < payload.size()) {
      if (gone(waitFd(fd, POLLOUT, deadline))) {
        reset();
        throw Failure("E_DEVICE_DISCONNECTED", "device removed during write");
      }
      const ssize_t count = ::write(fd, payload.data() + offset, payload.size() - offset);
      if (count < 0 && (errno == EINTR || errno == EAGAIN)) continue;
      if (count < 0) ioError("device write failed", errno);
      if (!count) throw Failure("E_DEVICE_IO", "write made no progress");
      offset += count;
      if (spec.kind == Kind::Hid && offset != payload.size())
        throw Failure("E_DEVICE_PARTIAL", "short HID report; do not write a report suffix");
    }
  } catch (const Failure &error) {
    if (std::string_view(error.code) == "E_DEVICE_DISCONNECTED") reset();
    if (offset) throw Failure("E_DEVICE_PARTIAL", "write incomplete after " + std::to_string(offset) + " bytes");
    throw;
  }
  return offset;
}

}
