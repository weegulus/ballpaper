#include "settings.h"
#include <toml++/toml.hpp>
#include <sstream>
#include <fstream>
#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>
#include <limits>
namespace ballpaper {
namespace {
Json decode(const toml::node& node) {
  if(const auto* table=node.as_table()) {
    Json value=Json::object();for(const auto& [key,child]:*table)value[std::string(key.str())]=decode(child);return value;
  }
  if(const auto* array=node.as_array()) {
    Json value=Json::array();for(const auto& child:*array)value.push_back(decode(child));return value;
  }
  if(node.is_string())return *node.value<std::string>();
  if(node.is_integer())return *node.value<int64_t>();
  if(node.is_floating_point())return *node.value<double>();
  if(node.is_boolean())return *node.value<bool>();
  throw std::runtime_error("Unsupported TOML value in settings");
}
toml::table table(const Json& value);
toml::array array(const Json& value);
template<class Add> void encode(const Json& value,Add add) {
  if(value.is_object())add(table(value));
  else if(value.is_array())add(array(value));
  else if(value.is_string())add(value.get<std::string>());
  else if(value.is_boolean())add(value.get<bool>());
  else if(value.is_number_integer()) {
    if(value.is_number_unsigned() && value.get<uint64_t>()>static_cast<uint64_t>(std::numeric_limits<int64_t>::max()))throw std::runtime_error("Integer is too large for TOML settings");
    add(value.get<int64_t>());
  }
  else if(value.is_number_float())add(value.get<double>());
  else throw std::runtime_error("Unsupported value in TOML settings");
}
toml::table table(const Json& value) {
  toml::table result;for(const auto& [key,child]:value.items())encode(child,[&](auto v){result.insert(key,std::move(v));});return result;
}
toml::array array(const Json& value) {
  toml::array result;for(const auto& child:value)encode(child,[&](auto v){result.push_back(std::move(v));});return result;
}
}
fs::path settingsPath(const fs::path& relative) {
  const auto path=configDirectory()/relative;
  auto legacy=path;legacy.replace_extension(".json");
  if(fs::exists(path) || !fs::exists(legacy))return path;
  // Separate from the edit lock: readers and writers may both trigger migration.
  const int fd=open((path.string()+".migration.lock").c_str(),O_CREAT|O_RDWR|O_CLOEXEC|O_NOFOLLOW,0600);
  if(fd<0)throw std::runtime_error("Cannot lock settings migration");
  struct Close {int fd;~Close(){close(fd);}} closeLock{fd};
  if(flock(fd,LOCK_EX)<0)throw std::runtime_error("Cannot lock settings migration");
  if(fs::exists(path) || !fs::exists(legacy))return path;
  if(fs::file_size(legacy)>16*1024*1024)throw std::runtime_error("Legacy settings file is too large");
  Json value;
  try {std::ifstream in(legacy);value=Json::parse(in);}
  catch(const Json::exception&){throw std::runtime_error("Invalid legacy settings: "+legacy.filename().string());}
  writeSettings(path,value);
  // Never replace an existing backup. With TOML present, JSON is never read again.
  const auto backup=fs::path(legacy.string()+".migrated");
  if(!fs::exists(backup))fs::rename(legacy,backup);
  return path;
}
Json parseSettings(std::string_view text) {
  if(text.size()>16*1024*1024)throw std::runtime_error("Settings file is too large");
  return decode(toml::parse(text));
}
Json readSettings(const fs::path& path) {
  if(!fs::exists(path))return Json::object();
  if(fs::file_size(path)>16*1024*1024)throw std::runtime_error("Settings file is too large");
  try{return decode(toml::parse_file(path.string()));}
  catch(const toml::parse_error&){throw std::runtime_error("Invalid TOML settings: "+path.filename().string());}
}
void writeSettings(const fs::path& path,const Json& settings) {
  if(!settings.is_object())throw std::runtime_error("Settings must be a table");
  std::ostringstream out;out<<table(settings);writeFileAtomic(path,out.str()+"\n");
}
}
