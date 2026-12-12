#include "wallhaven_keyring.h"
#include "online.h"
#include <libsecret/secret.h>
#include <thread>
#include <chrono>
namespace ballpaper {
namespace {
const SecretSchema schema = {"dev.ballpaper.Wallhaven", SECRET_SCHEMA_NONE,
  {{"account", SECRET_SCHEMA_ATTRIBUTE_STRING}, {nullptr, SECRET_SCHEMA_ATTRIBUTE_STRING}}};
struct Cancellation {
  GCancellable* value = g_cancellable_new();
  std::jthread watcher;
  explicit Cancellation(const std::atomic_bool* alive) : watcher([this,alive](std::stop_token stop){
    for(int i=0;i<600 && !stop.stop_requested();++i) {
      if(alive && !*alive){g_cancellable_cancel(value);return;}
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    if(!stop.stop_requested())g_cancellable_cancel(value);
  }) {}
  ~Cancellation(){watcher.request_stop();watcher.join();g_object_unref(value);}
};
void check(GError* error) {
  if(!error)return;
  g_error_free(error);
  throw std::runtime_error("Cannot access the desktop keyring. Enable or unlock a Secret Service keyring, then try again.");
}
}
std::string wallhavenApiKey(const std::atomic_bool* alive) {
  const auto settings=loadWallhavenSettings();
  if(!settings.value("connected",false))return {};
  const auto account=settings.value("username","");
  Cancellation cancel(alive);GError* error=nullptr;
  char* secret=secret_password_lookup_sync(&schema,cancel.value,&error,"account",account.c_str(),nullptr);
  check(error);
  if(!secret)throw std::runtime_error("Wallhaven key is missing from the desktop keyring. Reconnect in Wallhaven → Account.");
  std::string result(secret);secret_password_free(secret);return result;
}
void storeWallhavenApiKey(const std::string& account,const std::string& key,const std::atomic_bool* alive) {
  if(key.empty() || key.size()>256 || key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")!=std::string::npos)
    throw std::runtime_error("Enter the API key from your Wallhaven account settings.");
  Cancellation cancel(alive);GError* error=nullptr;
  const bool ok=secret_password_store_sync(&schema,SECRET_COLLECTION_DEFAULT,"Ballpaper · Wallhaven",key.c_str(),cancel.value,&error,"account",account.c_str(),nullptr);
  check(error);if(!ok)throw std::runtime_error("The desktop keyring did not save the Wallhaven key.");
}
void removeWallhavenApiKey(const std::string& account,const std::atomic_bool* alive) {
  Cancellation cancel(alive);GError* error=nullptr;
  secret_password_clear_sync(&schema,cancel.value,&error,"account",account.c_str(),nullptr);check(error);
}
}
