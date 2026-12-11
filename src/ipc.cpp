#include "ipc.h"
#include <cstring>
#include <signal.h>
#include <sys/syscall.h>
#include <fcntl.h>
#include <stdexcept>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace ballpaper {
namespace {
constexpr std::size_t maxMessage = 64 * 1024;
sockaddr_un address(const fs::path& path) {
  sockaddr_un addr{}; addr.sun_family = AF_UNIX;
  const auto name = path.string();
  if (name.size() >= sizeof(addr.sun_path)) throw std::runtime_error("Ballpaper socket path is too long");
  std::memcpy(addr.sun_path, name.c_str(), name.size() + 1);
  return addr;
}
}
Json request(const Json& message, const fs::path& path) {
  const auto addr = address(path);
  const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) throw std::runtime_error("Cannot create Ballpaper control socket");
  struct Close { int fd; ~Close() { close(fd); } } closer{fd};
  timeval timeout{5, 0};
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
  setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
  if (connect(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0)
    throw std::runtime_error("Ballpaper service is not running. Start ballpaperd first.");
  const auto bytes = message.dump() + "\n";
  if (bytes.size() > maxMessage) throw std::runtime_error("Control message is too large");
  std::size_t offset = 0;
  while (offset < bytes.size()) {
    const auto count = send(fd, bytes.data() + offset, bytes.size() - offset, MSG_NOSIGNAL);
    if (count < 0 && errno == EINTR) continue;
    if (count <= 0) throw std::runtime_error("Cannot send control request");
    offset += static_cast<std::size_t>(count);
  }
  std::string response;
  char buffer[4096];
  while (response.find('\n') == std::string::npos) {
    const auto count = recv(fd, buffer, sizeof(buffer), 0);
    if (count < 0 && errno == EINTR) continue;
    if (count <= 0) throw std::runtime_error("Ballpaper service did not respond");
    response.append(buffer, static_cast<std::size_t>(count));
    if (response.size() > maxMessage) throw std::runtime_error("Control response is too large");
  }
  return Json::parse(response.substr(0, response.find('\n')));
}
void stopServiceForRestart() {
  const auto addr=address(socketPath());
  const int socketFd=socket(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0);
  if(socketFd<0)throw std::runtime_error("Cannot contact the wallpaper service");
  struct Close {int fd;~Close(){close(fd);}} socketGuard{socketFd};
  if(connect(socketFd,reinterpret_cast<const sockaddr*>(&addr),sizeof(addr))!=0)return;
  ucred peer{};socklen_t size=sizeof(peer);
  if(getsockopt(socketFd,SOL_SOCKET,SO_PEERCRED,&peer,&size)!=0 || peer.uid!=geteuid())
    throw std::runtime_error("Cannot verify the wallpaper service owner");
  const int pidFd=syscall(SYS_pidfd_open,peer.pid,0);
  if(pidFd<0)throw std::runtime_error("Cannot open the wallpaper service process");
  Close processGuard{pidFd};
  const auto executable=fs::read_symlink("/proc/"+std::to_string(peer.pid)+"/exe").filename().string();
  if(executable!="ballpaperd" && executable!=".ballpaperd-wrapped" && executable!="papersd")
    throw std::runtime_error("The socket is not owned by a recognised Ballpaper service");
  if(syscall(SYS_pidfd_send_signal,pidFd,SIGTERM,nullptr,0)!=0)
    throw std::runtime_error("Could not stop the wallpaper service");
  pollfd process{pidFd,POLLIN,0};
  if(poll(&process,1,5000)<=0)throw std::runtime_error("The wallpaper service has not stopped yet. Try again.");
}
Server::Server(std::function<Json(const Json&)> callback, fs::path socketName) : path(std::move(socketName)), handler(std::move(callback)) {
  const auto addr = address(path);
  lockFd = open((path.string() + ".lock").c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
  if (lockFd < 0) throw std::runtime_error("Cannot create Ballpaper session lock");
  if (flock(lockFd, LOCK_EX | LOCK_NB) != 0) { close(lockFd); lockFd = -1; throw std::runtime_error("Ballpaper service already running in this session"); }
  socketFd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
  unlink(path.c_str());
  if (socketFd < 0 || bind(socketFd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0
      || chmod(path.c_str(), 0600) != 0 || listen(socketFd, 16) != 0) {
    if (socketFd >= 0) close(socketFd);
    close(lockFd); unlink(path.c_str());
    throw std::runtime_error("Cannot bind Ballpaper control socket");
  }
}
Server::~Server() {
  for (const auto& client : clients) close(client.fd);
  close(socketFd); unlink(path.c_str()); close(lockFd);
  // Keep the lock inode: unlinking a held lock permits competing services to race.
}
void Server::addFds(std::vector<pollfd>& fds) {
  fds.push_back({socketFd, POLLIN, 0});
  for (const auto& client : clients) fds.push_back({client.fd, static_cast<short>(client.output.empty() ? POLLIN : POLLOUT), 0});
}
void Server::dispatch(const std::vector<pollfd>& fds, std::size_t start) {
  const auto now = std::chrono::steady_clock::now();
  for (std::size_t i = clients.size(); i-- > 0;) {
    auto& client = clients[i];
    const short events = fds[start + i + 1].revents;
    bool done = now > client.expires || (events & (POLLERR | POLLNVAL));
    if (!done && (events & POLLIN)) {
      char buffer[4096];
      const auto count = recv(client.fd, buffer, sizeof(buffer), 0);
      if (count > 0) {
        client.input.append(buffer, static_cast<std::size_t>(count));
        if (client.input.size() > maxMessage) done = true;
        else if (const auto line = client.input.find('\n'); line != std::string::npos) {
          Json result;
          try { result = handler(Json::parse(client.input.substr(0, line))); }
          catch (const std::exception& e) { result = failure(e.what()); }
          client.output = result.dump() + "\n";
          if (client.output.size() > maxMessage) client.output = failure("Response exceeds message limit").dump() + "\n";
        }
      } else if (count == 0 || (errno != EAGAIN && errno != EINTR)) done = true;
    }
    if (!done && (events & POLLOUT)) {
      const auto count = send(client.fd, client.output.data() + client.sent, client.output.size() - client.sent, MSG_NOSIGNAL);
      if (count > 0) { client.sent += static_cast<std::size_t>(count); done = client.sent == client.output.size(); }
      else if (count < 0 && errno != EAGAIN && errno != EINTR) done = true;
    }
    if ((events & POLLHUP) && client.output.empty()) done = true;
    if (done) { close(client.fd); clients.erase(clients.begin() + static_cast<std::ptrdiff_t>(i)); }
  }
  if (fds[start].revents & POLLIN) {
    const int fd = accept4(socketFd, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
    if (fd >= 0) {
      if (clients.size() >= 16) close(fd);
      else clients.push_back({fd, {}, {}, 0, now + std::chrono::seconds(10)});
    }
  }
}
}
