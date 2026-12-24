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
  struct Running {std::unique_ptr<Child> child;std::chrono::steady_clock::time_point deadline;};
  std::vector<Running> running;
  std::string error;
};
}
