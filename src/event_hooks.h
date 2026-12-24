#pragma once
#include "process.h"
#include <memory>
namespace ballpaper {
void validateEventHooks(const Json& config);
bool lockScreenWallpaperHookEnabled();
void setLockScreenWallpaperHook(bool enabled);
class EventHooks {
public:
  void emit(const std::string& event,const std::string& output,const Json& assignment);
  void tick();
  Json status() const;
private:
  void reap();
  bool canStartLockScreen() const;
  void start(const std::vector<std::string>& args, bool lockScreen);
  struct Running {
    std::unique_ptr<Child> child;
    std::chrono::steady_clock::time_point deadline;
    bool lockScreen;
  };
  std::vector<std::string> pendingLockScreen;
  std::vector<Running> running;
  std::string error;
};
}
