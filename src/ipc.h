#pragma once
#include "model.h"
#include <chrono>
#include <functional>
#include <poll.h>

namespace ballpaper {
Json request(const Json& message, const fs::path& path = socketPath());
// Stop only the current user's Ballpaper peer, retaining its saved state.
void stopServiceForRestart();
class Server {
public:
  explicit Server(std::function<Json(const Json&)> handler, fs::path path = socketPath());
  ~Server();
  Server(const Server&) = delete;
  Server& operator=(const Server&) = delete;
  void addFds(std::vector<pollfd>& fds);
  void dispatch(const std::vector<pollfd>& fds, std::size_t start);
  int timeout() const { return clients.empty() ? -1 : 1000; }
private:
  struct Client {
    int fd;
    std::string input, output;
    std::size_t sent = 0;
    std::chrono::steady_clock::time_point expires;
  };
  fs::path path;
  int lockFd = -1, socketFd = -1;
  std::vector<Client> clients;
  std::function<Json(const Json&)> handler;
};
}
