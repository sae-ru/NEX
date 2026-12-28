#pragma once

#include <fcntl.h>
#include <openssl/rand.h>
#include "third_party/httplib.h"
#include <deque>
#include <poll.h>

namespace nexrt::http_files::realtime {

using Clock = std::chrono::steady_clock;
using httplib::ws::Opcode;
using namespace std::chrono_literals;

enum class Transport { WebSocket, Events, Poll };

inline std::string peerId() {
  std::array<unsigned char,16> id{};
  if(RAND_bytes(id.data(),int(id.size()))!=1)throw std::runtime_error("WebSocket peer ID unavailable");
  constexpr auto alphabet="0123456789abcdef";
  std::string text;
  for(auto b:id){text.push_back(alphabet[b>>4]);text.push_back(alphabet[b&15]);}
  return text;
}

inline bool topicName(const std::string &topic) {
  return !topic.empty() && topic.size() <= 80 &&
    std::ranges::all_of(topic, [](unsigned char c) {
      return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
             c == '_' || c == '-' || c == '.';
    });
}

struct Event {
  std::string kind, peer, topic, path, user, text, bytes;
  std::shared_ptr<std::atomic<bool>> cancelled;
  bool binary = false;
  std::string jobId;
  int64_t attempt = 0;
};

struct Reply {
  Opcode opcode;
  std::string payload;
};

class Hub {
public:
  using Handler = std::function<std::optional<Reply>(const Event &)>;
  static constexpr size_t maxPayload = 32 * 1024;

private:
  static constexpr size_t maxPeers = 128, maxQueue = 96 * 1024;
  static constexpr size_t historySize = 128, maxActions = 128;
  struct Peer {
    int fd;
    Transport transport;
    Event event;
    std::string input, output, cursor, fragments, headers;
    bool fragmented = false, closing = false, dead = false;
    Opcode fragmentOpcode = Opcode::Text;
    Clock::time_point deadline, pulse, stalled;
  };
  struct Message {
    std::string topic, body;
    uint64_t sequence = 0;
  };
  struct Delivery {
    std::string peer;
    Reply reply;
  };

  Handler handler;
  const std::string epoch = peerId() + ".";
  std::mutex mutex;
  std::condition_variable ready;
  size_t admitted = 0;
  std::vector<Peer> incoming;
  std::deque<Message> messages;
  std::deque<Event> events;
  std::deque<Delivery> deliveries;
  std::vector<Peer> peers;
  std::deque<Message> history;
  uint64_t latest = 0;
  std::jthread callbacks, network;

  static std::string frame(Opcode opcode, const std::string &payload) {
    httplib::detail::BufferStream stream;
    httplib::detail::write_websocket_frame(stream, opcode, payload.data(),
                                          payload.size(), true, false);
    return stream.get_buffer();
  }

  static std::string chunk(const std::string &body) {
    char size[24];
    auto end = std::to_chars(size, size + sizeof(size), body.size(), 16).ptr;
    return std::string(size, end) + "\r\n" + body + "\r\n";
  }

  static void append(Peer &peer, std::string bytes) {
    if (bytes.size() > maxQueue - peer.output.size()) {
      peer.dead = true;
      return;
    }
    if (peer.output.empty()) peer.stalled = Clock::now() + 5s;
    peer.output += bytes;
  }

  static void finish(Peer &peer, const std::string &payload = {}) {
    if (peer.closing) return;
    if (peer.transport == Transport::WebSocket) append(peer, frame(Opcode::Close, payload));
    if (peer.transport == Transport::Events) append(peer, "0\r\n\r\n");
    peer.closing = true;
    peer.deadline = Clock::now() + 1s;
  }

  static void closeCode(Peer &peer, unsigned code) {
    finish(peer, {char(code >> 8), char(code & 255)});
  }

  std::string cursor(uint64_t sequence) const {
    return epoch + std::to_string(sequence);
  }

  void send(Peer &peer, const Message &message) {
    if (peer.closing || peer.dead) return;
    if (peer.transport == Transport::WebSocket) {
      append(peer, frame(Opcode::Text, message.body));
      return;
    }
    const auto id = cursor(message.sequence);
    const auto json = "{\"id\":" + quoted(id) + ",\"data\":" + quoted(message.body) + "}";
    if (peer.transport == Transport::Events) {
      append(peer, chunk("id: " + id + "\ndata: " + json + "\n\n"));
    } else {
      append(peer, "HTTP/1.1 200 OK\r\nConnection: close\r\nCache-Control: no-store\r\n"
                   "Content-Type: application/json\r\n" + peer.headers + "Content-Length: " +
                   std::to_string(json.size()) + "\r\n\r\n" + json);
      finish(peer);
    }
  }

  void reset(Peer &peer) {
    if (peer.transport == Transport::Events) {
      append(peer, chunk("id: " + cursor(latest) + "\nevent: reset\ndata: {}\n\n"));
    } else {
      append(peer, "HTTP/1.1 409 Conflict\r\nConnection: close\r\n"
                   "Cache-Control: no-store\r\n" + peer.headers + "Content-Length: 0\r\n\r\n");
      finish(peer);
    }
  }

  void join(Peer &peer) {
    if (peer.transport == Transport::WebSocket) {
      queueEvent(peer, "open");
      return;
    }
    if (peer.cursor.empty()) return;
    uint64_t previous = 0;
    const auto *end = peer.cursor.data() + peer.cursor.size();
    if (!peer.cursor.starts_with(epoch)) {
      reset(peer);
      return;
    }
    const auto *begin = peer.cursor.data() + epoch.size();
    auto parsed = std::from_chars(begin, end, previous);
    if (parsed.ec != std::errc() || parsed.ptr != end || previous > latest ||
        (!history.empty() && previous < history.front().sequence - 1)) {
      reset(peer);
      return;
    }
    for (const auto &message : history)
      if (message.sequence > previous && message.topic == peer.event.topic) send(peer, message);
  }

  void queueEvent(Peer &peer, std::string kind, std::string payload = {},
                  Opcode opcode = Opcode::Text) {
    std::lock_guard lock(mutex);
    if (kind == "message" && events.size() >= maxActions) {
      closeCode(peer, 1013);
      return;
    }
    Event event = peer.event;
    event.kind = std::move(kind);
    event.binary = opcode == Opcode::Binary;
    if (event.binary) event.bytes = std::move(payload);
    else event.text = std::move(payload);
    events.push_back(std::move(event));
    ready.notify_one();
  }

  void invoke(std::stop_token stop) {
    for (;;) {
      Event event;
      {
        std::unique_lock lock(mutex);
        ready.wait(lock, [&] { return stop.stop_requested() || !events.empty(); });
        if (events.empty()) return;
        event = std::move(events.front());
        events.pop_front();
      }
      std::optional<Reply> reply;
      try {
        if (event.kind != "message" || !*event.cancelled) reply = handler(event);
      } catch (...) {
        reply = Reply{Opcode::Close, {char(1011 >> 8), char(1011 & 255)}};
      }
      std::lock_guard lock(mutex);
      if (event.kind == "close") {
        --admitted;
      } else if (reply && !*event.cancelled && deliveries.size() < maxActions) {
        deliveries.push_back({std::move(event.peer), std::move(*reply)});
      } else if (reply && deliveries.size() >= maxActions) {
        *event.cancelled = true;
      }
    }
  }

  void parseFrames(Peer &peer) {
    while (!peer.closing && peer.input.size() >= 2) {
      auto *data = reinterpret_cast<const unsigned char *>(peer.input.data());
      const auto flag = data[1] & 127;
      const size_t extension = flag < 126 ? 0 : flag == 126 ? 2 : 8;
      if (peer.input.size() < 2 + extension) return;
      uint64_t size = extension ? 0 : flag;
      for (size_t i = 0; i < extension; ++i) size = (size << 8) | data[2+i];
      if (!(data[1] & 128) || (extension == 2 && size < 126) ||
          (extension == 8 && size <= 65535)) return closeCode(peer, 1002);
      if (size > maxPayload) return closeCode(peer, 1009);
      const auto total = size_t(6 + extension + size);
      if (peer.input.size() < total) return;
      httplib::detail::BufferStream stream;
      stream.write(peer.input.data(), total);
      peer.input.erase(0, total);
      Opcode opcode;
      bool final;
      std::string payload;
      if (httplib::ws::impl::read_websocket_frame(stream, opcode, payload, final, true,
                                                  maxPayload) != httplib::ws::impl::FrameRead::Ok)
        return closeCode(peer, 1002);
      if (opcode == Opcode::Ping) {
        append(peer, frame(Opcode::Pong, payload));
      } else if (opcode == Opcode::Close) {
        if (payload.size() == 1) return closeCode(peer, 1002);
        if (payload.size() >= 2) {
          const auto code = (uint16_t(uint8_t(payload[0])) << 8) | uint8_t(payload[1]);
          if (code < 1000 || code >= 5000 || code == 1004 || code == 1005 ||
              code == 1006 || (code >= 1015 && code < 3000)) return closeCode(peer, 1002);
          try { unicodeOffsets(payload.substr(2), false); }
          catch (const DataError &) { return closeCode(peer, 1007); }
        }
        return finish(peer, payload);
      } else if (opcode != Opcode::Pong) {
        if (opcode == Opcode::Continuation && peer.fragmented) {
          if (payload.size() > maxPayload - peer.fragments.size()) return closeCode(peer, 1009);
          peer.fragments += payload;
          if (!final) continue;
          payload = std::move(peer.fragments);
          opcode = peer.fragmentOpcode;
          peer.fragmented = false;
        } else if (!peer.fragmented && (opcode == Opcode::Text || opcode == Opcode::Binary)) {
          if (!final) {
            peer.fragments = std::move(payload);
            peer.fragmentOpcode = opcode;
            peer.fragmented = true;
            continue;
          }
        } else return closeCode(peer, 1002);
        if (opcode == Opcode::Text) {
          try { unicodeOffsets(payload, false); }
          catch (const DataError &) { return closeCode(peer, 1007); }
        }
        queueEvent(peer, "message", std::move(payload), opcode);
      }
    }
  }

  static ssize_t write(Peer &peer) {
#ifdef MSG_NOSIGNAL
    return ::send(peer.fd, peer.output.data(), peer.output.size(), MSG_NOSIGNAL);
#else
    return ::send(peer.fd, peer.output.data(), peer.output.size(), 0);
#endif
  }

  void service(Peer &peer, short flags, Clock::time_point now) {
    if (flags & (POLLERR | POLLNVAL | POLLHUP)) peer.dead = true;
    if (peer.dead) return;
    if (*peer.event.cancelled || now >= peer.deadline) {
      if (peer.closing) { peer.dead = true; return; }
      if (peer.transport == Transport::WebSocket) closeCode(peer, 1001);
      else {
        if (peer.transport == Transport::Poll)
          append(peer, "HTTP/1.1 204 No Content\r\nConnection: close\r\nCache-Control: no-store\r\n"+peer.headers+"\r\n");
        finish(peer);
      }
    }
    if (!peer.closing && peer.transport == Transport::Events && now >= peer.pulse) {
      append(peer, chunk(": heartbeat\n\n"));
      peer.pulse = now + 5s;
    }
    if (!peer.closing && flags & POLLIN) {
      char input[4096];
      auto count = ::recv(peer.fd, input, sizeof(input), 0);
      if (count == 0 || (count < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
        peer.dead = true;
      } else if (count > 0) {
        if (peer.transport != Transport::WebSocket) peer.dead = true;
        else {
          peer.input.append(input, size_t(count));
          parseFrames(peer);
        }
      }
    }
    if (peer.dead) return;
    if (!peer.output.empty() && flags & POLLOUT) {
      auto count = write(peer);
      if (count > 0) {
        peer.output.erase(0, size_t(count));
        peer.stalled = now + 5s;
      } else if (count < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
        peer.dead = true;
    }
    if ((peer.output.empty() && peer.closing) ||
        (!peer.output.empty() && now >= peer.stalled)) peer.dead = true;
  }

  void disconnect(Peer &peer) {
    *peer.event.cancelled = true;
    ::close(peer.fd);
    if (peer.transport == Transport::WebSocket) queueEvent(peer, "close");
    else {
      std::lock_guard lock(mutex);
      --admitted;
    }
  }

  void run(std::stop_token stop) {
    std::vector<pollfd> fds;
    while (!stop.stop_requested()) {
      std::vector<Peer> added;
      std::deque<Message> pending;
      std::deque<Delivery> replies;
      {
        std::lock_guard lock(mutex);
        added.swap(incoming);
        pending.swap(messages);
        replies.swap(deliveries);
      }
      for (auto &peer : added) {
        join(peer);
        if (peer.transport == Transport::WebSocket) parseFrames(peer);
        peers.push_back(std::move(peer));
      }
      for (auto &message : pending) {
        message.sequence = ++latest;
        for (auto &peer : peers)
          if (peer.event.topic == message.topic) send(peer, message);
        if (history.size() == historySize) history.pop_front();
        history.push_back(std::move(message));
      }
      for (auto &reply : replies) {
        auto found = std::ranges::find_if(peers, [&](const Peer &peer) {
          return peer.event.peer == reply.peer;
        });
        if (found == peers.end() || found->closing) continue;
        if (reply.reply.opcode == Opcode::Close) finish(*found, reply.reply.payload);
        else append(*found, frame(reply.reply.opcode, reply.reply.payload));
      }
      fds.clear();
      for (const auto &peer : peers)
        fds.push_back({peer.fd, short(POLLIN | (peer.output.empty() ? 0 : POLLOUT)), 0});
      const int result = ::poll(fds.data(), nfds_t(fds.size()), 20);
      auto now = Clock::now();
      for (size_t i = 0; i < peers.size(); ++i)
        service(peers[i], result < 0 ? 0 : fds[i].revents, now);
      std::erase_if(peers, [&](Peer &peer) {
        if (!peer.dead) return false;
        disconnect(peer);
        return true;
      });
    }
    for (auto &peer : peers) {
      if (peer.transport == Transport::WebSocket) closeCode(peer, 1001);
      else finish(peer);
      if (!peer.output.empty()) write(peer);
      disconnect(peer);
    }
    // No regular workers are still accepting handoffs when stop() is called.
    for (auto &peer : incoming) ::close(peer.fd);
  }

public:
  explicit Hub(Handler onEvent) : handler(std::move(onEvent)) {
    network = std::jthread([this](std::stop_token stop) { run(stop); });
    callbacks = std::jthread([this](std::stop_token stop) { invoke(stop); });
  }

  ~Hub() { stop(); }

  void stop() {
    if (network.joinable()) {
      network.request_stop();
      network.join();
    }
    if (callbacks.joinable()) {
      {
        std::lock_guard lock(mutex);
        callbacks.request_stop();
      }
      ready.notify_one();
      callbacks.join();
    }
  }

  bool publish(const std::string &topic, const std::string &body) {
    if (!topicName(topic) || body.size() > maxPayload) return false;
    std::lock_guard lock(mutex);
    if (messages.size() >= maxActions) return false;
    messages.push_back({topic, body});
    return true;
  }

  bool subscribe(httplib::Stream &stream, Transport transport, Event event, std::string last,
                 std::string response, std::string headers, Clock::time_point expires) {
    std::lock_guard lock(mutex);
    if (admitted >= maxPeers) return false;
    const int fd = stream.socket();
    const auto flags = ::fcntl(fd, F_GETFL);
    if (flags == -1) return false;
#ifdef SO_NOSIGPIPE
    const int enabled = 1;
    if (::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled)) == -1) return false;
#endif
    size_t buffered = 0;
    const auto *bytes = stream.buffered_data(buffered);
    if (buffered && transport != Transport::WebSocket) return false;
    if (::fcntl(fd, F_SETFL, flags | O_NONBLOCK) == -1) return false;
    const auto now = Clock::now();
    event.peer = peerId();
    event.cancelled = std::make_shared<std::atomic<bool>>(false);
    incoming.push_back({fd, transport, std::move(event), buffered ? std::string(bytes, buffered) : "",
                        std::move(response), std::move(last), "", std::move(headers), false, false, false, Opcode::Text,
                        std::min(expires, now + (transport == Transport::Poll ? 25s : 3600s)),
                        now + 5s, now + 5s});
    ++admitted;
    return true;
  }
};

}
