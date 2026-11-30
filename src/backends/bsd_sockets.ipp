// vr::net::Tcp, Udp and resolve() over BSD sockets (decision D-051): lwIP on ESP32, the host's sockets in
// the native build. Included by verino_net.h only. Apache-2.0.
#pragma once
#include <cerrno>
#include <cstdio>
#include <cstring>

#if defined(ESP_PLATFORM)
#include "lwip/netdb.h"
#include "lwip/sockets.h"
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>

#include "verino_native.h"
#endif

namespace verino::net {
namespace detail_bsd {

// Waits up to ms for the socket. Native build: the simulated clock moves on by the time really waited, so
// timeouts written with millis() over Tcp/Udp end there too (the clock moves only when code moves it).
inline bool wait(int fd, bool for_write, uint32_t ms) {
  fd_set set;
  FD_ZERO(&set);
  FD_SET(fd, &set);
  timeval tv{static_cast<decltype(tv.tv_sec)>(ms / 1000), static_cast<decltype(tv.tv_usec)>((ms % 1000) * 1000)};
#if defined(ESP_PLATFORM)
  return select(fd + 1, for_write ? nullptr : &set, for_write ? &set : nullptr, nullptr, &tv) > 0;
#else
  const auto t0 = std::chrono::steady_clock::now();
  const bool ready = select(fd + 1, for_write ? nullptr : &set, for_write ? &set : nullptr, nullptr, &tv) > 0;
  const auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
  if (us > 0) verino::native::advance_us(uint32_t(us));
  return ready;
#endif
}
inline void non_blocking(int fd) { fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK); }

// host:port to an IPv4 address. getaddrinfo keeps its own timeout (lwIP: DNS_MAX_RETRIES x 1 s or so).
inline Err address(const char* host, uint16_t port, sockaddr_in* sa) {
  if (!host || !*host) return Err::Invalid;
  memset(sa, 0, sizeof(*sa));
  sa->sin_family = AF_INET;
  sa->sin_port = htons(port);
  if (inet_pton(AF_INET, host, &sa->sin_addr) == 1) return Err::Ok;
  addrinfo hints{};
  hints.ai_family = AF_INET;
  addrinfo* res = nullptr;
  const int r = getaddrinfo(host, nullptr, &hints, &res);
  if (r != 0 || !res) {
#ifdef EAI_AGAIN
    if (r == EAI_AGAIN) return Err::Timeout;
#endif
    return Err::Invalid;
  }
  sa->sin_addr = reinterpret_cast<sockaddr_in*>(res->ai_addr)->sin_addr;
  freeaddrinfo(res);
  return Err::Ok;
}

}  // namespace detail_bsd

inline Err resolve(const char* host, char* ip, size_t n, uint32_t) {
  if (!ip || n < 16 || !up()) return Err::Invalid;
  sockaddr_in sa;
  const Err e = detail_bsd::address(host, 0, &sa);
  if (e == Err::Ok) inet_ntop(AF_INET, &sa.sin_addr, ip, socklen_t(n));
  return e;
}

// --- Tcp ---
inline Err Tcp::connect(const char* host, uint16_t port, uint32_t timeout_ms) {
  if (h_ >= 0) return Err::Busy;
  if (!up()) return Err::Invalid;
  sockaddr_in sa;
  if (Err e = detail_bsd::address(host, port, &sa); e != Err::Ok) return e;
  const int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) return Err::Busy;
  detail_bsd::non_blocking(fd);
  int one = 1;
  setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
  if (::connect(fd, reinterpret_cast<sockaddr*>(&sa), sizeof(sa)) != 0) {
    int err = errno;
    if (err == EINPROGRESS && detail_bsd::wait(fd, true, timeout_ms)) {
      socklen_t len = sizeof(err);
      getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len);
    } else if (err == EINPROGRESS) {
      err = ETIMEDOUT;
    }
    if (err != 0) {
      ::close(fd);
      return Err::Timeout;
    }
  }
  h_ = fd;
  return Err::Ok;
}
inline size_t Tcp::write(const void* data, size_t n) {
  size_t done = 0;
  const char* p = static_cast<const char*>(data);
  while (h_ >= 0 && done < n) {
    const auto r = send(h_, p + done, n - done, 0);
    if (r > 0) {
      done += size_t(r);
    } else if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK) && detail_bsd::wait(h_, true, 5000)) {
      continue;
    } else {
      close();
    }
  }
  return done;
}
inline size_t Tcp::write(const char* text) { return write(text, strlen(text)); }
// FIONREAD where the stack has it (Linux; lwIP only with CONFIG_LWIP_SO_RCVBUF, off in ESP-IDF's defaults);
// otherwise a peek, which says how many bytes are there up to its 256-byte look.
inline size_t Tcp::available() {
  if (h_ < 0) return 0;
  int n = 0;
  if (ioctl(h_, FIONREAD, &n) == 0) return n > 0 ? size_t(n) : 0;
  char peek[256];
  const auto r = recv(h_, peek, sizeof(peek), MSG_PEEK | MSG_DONTWAIT);
  return r > 0 ? size_t(r) : 0;
}
inline size_t Tcp::read(void* buf, size_t n, uint32_t timeout_ms) {
  if (h_ < 0 || !n) return 0;
  if (timeout_ms && !available()) detail_bsd::wait(h_, false, timeout_ms);
  const auto r = recv(h_, buf, n, 0);
  return r > 0 ? size_t(r) : 0;
}
inline bool Tcp::connected() {
  if (h_ < 0) return false;
  char c;
  const auto r = recv(h_, &c, 1, MSG_PEEK | MSG_DONTWAIT);
  return r > 0 || (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK));
}
inline void Tcp::close() {
  if (h_ < 0) return;
  ::close(h_);
  h_ = -1;
}

// --- TcpServer ---
inline Err TcpServer::begin(uint16_t port) {
  if (h_ >= 0) return Err::Busy;
  if (!up()) return Err::Invalid;
  const int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) return Err::Busy;
  int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  sockaddr_in sa{};
  sa.sin_family = AF_INET;
  sa.sin_port = htons(port);
  sa.sin_addr.s_addr = htonl(INADDR_ANY);
  if (bind(fd, reinterpret_cast<sockaddr*>(&sa), sizeof(sa)) != 0 || listen(fd, 2) != 0) {
    ::close(fd);
    return Err::Busy;
  }
  detail_bsd::non_blocking(fd);
  h_ = fd;
  port_ = port;
  return Err::Ok;
}
inline Err TcpServer::accept(Tcp& client, uint32_t timeout_ms) {
  if (h_ < 0) return Err::Invalid;
  if (client.h_ >= 0) return Err::Busy;
  int fd = ::accept(h_, nullptr, nullptr);
  if (fd < 0 && timeout_ms && detail_bsd::wait(h_, false, timeout_ms)) fd = ::accept(h_, nullptr, nullptr);
  if (fd < 0) return Err::Timeout;
  detail_bsd::non_blocking(fd);
  int one = 1;
  setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
  client.h_ = fd;
  return Err::Ok;
}
inline void TcpServer::close() {
  if (h_ < 0) return;
  ::close(h_);
  h_ = -1;
}

// --- Udp ---
inline Err Udp::begin(uint16_t local_port) {
  if (h_ >= 0) return Err::Busy;
  if (!up()) return Err::Invalid;
  const int fd = socket(AF_INET, SOCK_DGRAM, 0);
  if (fd < 0) return Err::Busy;
  int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &one, sizeof(one));
  sockaddr_in sa{};
  sa.sin_family = AF_INET;
  sa.sin_port = htons(local_port);
  sa.sin_addr.s_addr = htonl(INADDR_ANY);
  if (bind(fd, reinterpret_cast<sockaddr*>(&sa), sizeof(sa)) != 0) {
    ::close(fd);
    return Err::Busy;
  }
  detail_bsd::non_blocking(fd);
  h_ = fd;
  return Err::Ok;
}
inline Err Udp::send(const char* host, uint16_t port, const void* data, size_t n) {
  if (h_ < 0 || !up()) return Err::Invalid;
  sockaddr_in sa;
  if (Err e = detail_bsd::address(host, port, &sa); e != Err::Ok) return e;
  const auto r = sendto(h_, data, n, 0, reinterpret_cast<sockaddr*>(&sa), sizeof(sa));
  return r >= 0 && size_t(r) == n ? Err::Ok : Err::Timeout;
}
inline size_t Udp::receive(void* buf, size_t n, uint32_t timeout_ms, char* from_ip, uint16_t* from_port) {
  if (h_ < 0) return 0;
  if (timeout_ms) detail_bsd::wait(h_, false, timeout_ms);
  sockaddr_in sa{};
  socklen_t len = sizeof(sa);
  const auto r = recvfrom(h_, buf, n, 0, reinterpret_cast<sockaddr*>(&sa), &len);
  if (r <= 0) return 0;
  if (from_ip) inet_ntop(AF_INET, &sa.sin_addr, from_ip, 16);
  if (from_port) *from_port = ntohs(sa.sin_port);
  return size_t(r);
}
inline void Udp::close() {
  if (h_ < 0) return;
  ::close(h_);
  h_ = -1;
}

}  // namespace verino::net
