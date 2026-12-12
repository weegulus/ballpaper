#include "settings.h"
#include "theme_targets.h"
#include "noctalia_favorites.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <cstdio>
#include <array>

namespace ballpaper {
namespace {
void validateSettings(const ThemeSettings& settings) {
  for (const auto& target : settings.targets)
    if (target != "noctalia" && target != "hellwal") throw std::runtime_error("Unknown theme target: " + target);
  if (settings.style != "comfort" && settings.style != "classic" && settings.style != "neon" && settings.style != "monochrome")
    throw std::runtime_error("Unknown Hellwal style");
}
double luminance(const std::string& hex) {
  double result = 0;
  for (int i = 0; i < 3; ++i) {
    double channel = std::stoi(hex.substr(1 + i * 2, 2), nullptr, 16) / 255.;
    channel = channel <= .04045 ? channel / 12.92 : std::pow((channel + .055) / 1.055, 2.4);
    result += channel * (i == 0 ? .2126 : i == 1 ? .7152 : .0722);
  }
  return result;
}
std::string blend(const std::string& background, const std::string& foreground, double amount) {
  unsigned channels[3];
  for (int i = 0; i < 3; ++i) {
    const auto a = std::stoi(background.substr(1 + i * 2, 2), nullptr, 16);
    const auto b = std::stoi(foreground.substr(1 + i * 2, 2), nullptr, 16);
    channels[i] = static_cast<unsigned>(std::lround(a + (b - a) * amount));
  }
  char hex[8]; std::snprintf(hex, sizeof(hex), "#%02x%02x%02x", channels[0], channels[1], channels[2]);
  return hex;
}
struct Hsl { double hue, saturation, lightness; };
Hsl toHsl(const std::string& hex) {
  const double r = std::stoi(hex.substr(1, 2), nullptr, 16) / 255.;
  const double g = std::stoi(hex.substr(3, 2), nullptr, 16) / 255.;
  const double b = std::stoi(hex.substr(5, 2), nullptr, 16) / 255.;
  const double high = std::max({r, g, b}), low = std::min({r, g, b});
  const double delta = high - low, lightness = (high + low) / 2.;
  if (delta == 0) return {0, 0, lightness};
  double hue = high == r ? std::fmod((g - b) / delta, 6.) : high == g ? (b - r) / delta + 2. : (r - g) / delta + 4.;
  if (hue < 0) hue += 6.;
  return {hue, delta / (1. - std::abs(2. * lightness - 1.)), lightness};
}
std::string fromHsl(Hsl color) {
  const double chroma = (1. - std::abs(2. * color.lightness - 1.)) * color.saturation;
  const double x = chroma * (1. - std::abs(std::fmod(color.hue, 2.) - 1.));
  const double m = color.lightness - chroma / 2.;
  const std::array<std::array<double, 3>, 6> sectors{{{chroma,x,0}, {x,chroma,0}, {0,chroma,x}, {0,x,chroma}, {x,0,chroma}, {chroma,0,x}}};
  const auto& rgb = sectors[static_cast<int>(color.hue) % 6];
  char hex[8];
  std::snprintf(hex, sizeof(hex), "#%02x%02x%02x",
    static_cast<unsigned>(std::lround((rgb[0] + m) * 255.)),
    static_cast<unsigned>(std::lround((rgb[1] + m) * 255.)),
    static_cast<unsigned>(std::lround((rgb[2] + m) * 255.)));
  return hex;
}
std::string surfaceTone(const std::string& accent, double lightness) {
  auto tone = toHsl(accent);
  tone.saturation = std::min(tone.saturation, .55);
  tone.lightness = lightness;
  return fromHsl(tone);
}
double contrastRatio(const std::string& a, const std::string& b) {
  const auto x = luminance(a), y = luminance(b);
  return (std::max(x, y) + .05) / (std::min(x, y) + .05);
}
// Noctalia uses accents as both fills and heading/icon text. Preserve their hue
// and saturation, adjusting only lightness until they work on every shell surface.
std::string readableAccent(const std::string& accent, const std::array<std::string, 3>& surfaces, bool dark) {
  auto readable = [&](const std::string& value) {
    return std::ranges::all_of(surfaces, [&](const auto& surface) { return contrastRatio(value, surface) >= 4.5; });
  };
  if (readable(accent)) return accent;
  auto tone = toHsl(accent);
  const double original = tone.lightness, endpoint = dark ? 1. : 0.;
  for (int step = 1; step <= 255; ++step) {
    tone.lightness = original + (endpoint - original) * step / 255.;
    auto candidate = fromHsl(tone);
    if (readable(candidate)) return candidate;
  }
  return dark ? "#ffffff" : "#000000";
}
// Prefer a palette colour for text; use black/white if neither endpoint is legible.
std::string onColor(const std::string& background, const std::string& low, const std::string& high) {
  const double bg = luminance(background);
  auto contrast = [bg](const std::string& value) {
    const double fg = luminance(value);
    return (std::max(bg, fg) + .05) / (std::min(bg, fg) + .05);
  };
  std::string best = contrast(low) > contrast(high) ? low : high;
  if (contrast(best) < 4.5) best = contrast("#000000") > contrast("#ffffff") ? "#000000" : "#ffffff";
  return best;
}
}
fs::path themeSettingsPath() { return settingsPath("theme.toml"); }
Json themeSettingsJson(const ThemeSettings& settings) {
  return {{"version", 1}, {"targets", settings.targets}, {"follow_wallpaper", settings.followWallpaper}, {"style", settings.style},
          {"noctalia_saved_palettes", settings.noctaliaSavedPalettes}};
}
ThemeSettings loadThemeSettings() {
  ThemeSettings settings;
  const auto value = readSettings(themeSettingsPath());
  if (value.value("version", 1) != 1) throw std::runtime_error("Unsupported theme settings version");
  settings.targets = value.value("targets", settings.targets);
  settings.followWallpaper = value.value("follow_wallpaper", false);
  settings.style = value.value("style", "comfort");
  settings.noctaliaSavedPalettes = value.value("noctalia_saved_palettes", false);
  validateSettings(settings);
  return settings;
}
void saveThemeSettings(const ThemeSettings& settings) {
  validateSettings(settings);
  writeSettings(themeSettingsPath(), themeSettingsJson(settings));
}
fs::path noctaliaPalettePath() {
  if (const auto* base = std::getenv("NOCTALIA_CONFIG_HOME"); base && *base)
    return fs::path(base) / "noctalia/palettes/ballpaper.json";
  if (const auto* base = std::getenv("XDG_CONFIG_HOME"); base && *base)
    return fs::path(base) / "noctalia/palettes/ballpaper.json";
  const auto* home = std::getenv("HOME");
  if (!home || !*home) throw std::runtime_error("HOME is not set");
  return fs::path(home) / ".config/noctalia/palettes/ballpaper.json";
}
Json noctaliaPalette(const Json& palette) {
  validatePalette(palette);
  if (palette.value("generator", "") != "hellwal") throw std::runtime_error("Generate a Hellwal palette first");
  Json result = Json::object();
  // Noctalia's original custom format is also accepted by newer format-versioned readers.
  for (const auto* mode : {"dark", "light"}) {
    auto color = [&](int i) { return palette.at("colors").at("color" + std::to_string(i)).at(mode).at("color").get<std::string>(); };
    const auto background = color(0), foreground = color(15);
    auto on = [&](const std::string& value) { return onColor(value, background, foreground); };
    auto& variant = result[mode];
    const bool dark = std::string_view(mode) == "dark";
    // Keep the wallpaper's background character, but constrain brightness by mode.
    // The primary hue supplies most of the surface tint, with restrained saturation.
    auto base = toHsl(background);
    base.lightness = std::clamp(base.lightness, dark ? .04 : .92, dark ? .10 : .98);
    base.saturation = std::min(base.saturation, .55);
    const auto surface = blend(fromHsl(base), surfaceTone(color(4), dark ? .13 : .95), .75);
    const auto container = blend(fromHsl(base), surfaceTone(color(4), dark ? .20 : .89), .80);
    const auto hover = blend(container, surfaceTone(color(4), dark ? .27 : .82), .65);
    const std::array<std::string, 3> surfaces{surface, container, hover};
    for (const auto& [role, index] : std::vector<std::pair<std::string, int>>{
        {"Primary", 4}, {"Secondary", 5}, {"Tertiary", 6}, {"Error", 1}}) {
      const auto accent = readableAccent(color(index), surfaces, dark);
      variant["m" + role] = accent; variant["mOn" + role] = on(accent);
    }
    const auto text = readableAccent(foreground, surfaces, dark);
    variant["mSurface"] = surface; variant["mOnSurface"] = text;
    variant["mSurfaceVariant"] = container; variant["mOnSurfaceVariant"] = text;
    variant["mHover"] = hover; variant["mOnHover"] = text;
    variant["mOutline"] = blend(container, text, .30); variant["mShadow"] = "#000000";
    auto& terminal = variant["terminal"];
    terminal = {{"background", background}, {"foreground", foreground}, {"cursor", color(4)},
      {"cursorText", on(color(4))}, {"selectionBg", color(4)}, {"selectionFg", on(color(4))}};
    const char* names[] = {"black", "red", "green", "yellow", "blue", "magenta", "cyan", "white"};
    for (int i = 0; i < 8; ++i) {
      terminal["normal"][names[i]] = color(i); terminal["bright"][names[i]] = color(i + 8);
    }
  }
  return result;
}
void applyThemeTargets(const Json& palette, const std::vector<std::string>& targets, const std::atomic_bool* alive) {
  if (targets.empty()) throw std::runtime_error("Choose a theme target first");
  validateSettings({.targets = targets});
  std::string errors;
  for (const auto& target : targets) {
    if (alive && !*alive) return;
    try {
      if (target == "hellwal") applyPalette(palette, alive);
      else if (target == "noctalia") {
        writeState(noctaliaPalettePath(), noctaliaPalette(palette));
        const auto reply = runTool({"noctalia", "msg", "color-scheme-set", "custom", "ballpaper"}, std::chrono::seconds(5), alive);
        if (reply.code || reply.output.starts_with("error:"))
          throw std::runtime_error("Palette saved; Noctalia refresh failed. Is Noctalia running? " + (reply.error + reply.output).substr(0, 160));
      }
    } catch (const std::exception& e) { if (!errors.empty()) errors += "; "; errors += target + ": " + e.what(); }
  }
  if (!errors.empty()) throw std::runtime_error(errors);
}
ThemeFollower::ThemeFollower() : worker([this] { run(); }) {}
ThemeFollower::~ThemeFollower() {
  { std::lock_guard lock(mutex); stopping = true; if (active) *active = false; queued.reset(); }
  wake.notify_one(); worker.join();
}
void ThemeFollower::applied(const fs::path& wallpaper, std::uint64_t requestId) {
  std::lock_guard lock(mutex);
  // All outputs in one apply share an id; a slow older output cannot replace a newer theme.
  if (requestId <= latestRequest) return;
  latestRequest = requestId;
  if (active) *active = false;
  queued.reset(); error.clear();
  try {
    auto settings = loadThemeSettings();
    if (!settings.noctaliaSavedPalettes && (!settings.followWallpaper || settings.targets.empty())) return;
    auto alive = std::make_shared<std::atomic_bool>(true);
    queued = Job{wallpaper, std::move(settings), alive}; active = alive;
    wake.notify_one();
  } catch (const std::exception& e) { error = e.what(); }
}
Json ThemeFollower::status() const {
  std::lock_guard lock(mutex);
  return {{"busy", busy || queued.has_value()}, {"wallpaper", lastWallpaper}, {"error", error}};
}
void ThemeFollower::run() {
  for (;;) {
    std::unique_lock lock(mutex);
    wake.wait(lock, [this] { return stopping || queued.has_value(); });
    if (stopping) return;
    auto job = std::move(*queued); queued.reset(); busy = true;
    lock.unlock();
    std::string failure;
    bool published = false;
    auto current = [&] { return *job.alive && loadThemeSettings() == job.settings; };
    if (job.settings.noctaliaSavedPalettes) {
      try {
        const auto preset = loadNoctaliaFavorite(job.wallpaper, job.alive.get());
        if (preset && current()) {
          applyNoctaliaFavorite(*preset, job.alive.get(), current);
          published = *job.alive;
        }
      } catch (const std::exception& e) { failure = e.what(); }
    }
    auto targets = job.settings.targets;
    // Saved favourites own Noctalia completely, including when no preset matches.
    if (job.settings.noctaliaSavedPalettes) std::erase(targets, "noctalia");
    try {
      if (job.settings.followWallpaper && !targets.empty() && current()) {
        auto palette = generatePalette(job.wallpaper, job.settings.style, job.alive.get());
        // Re-read before publication: disabling follow or changing targets invalidates in-flight work.
        if (*job.alive && loadThemeSettings() == job.settings) {
          // One shared palette for automatic exports, the editor and CLI Apply now.
          // Previously only the target file changed, so Apply now restored an old palette.
          std::ifstream saved(palettePath());
          if (saved) {
            try { selectPaletteMode(palette, Json::parse(saved).value("mode", "dark")); }
            catch (const std::exception&) { /* A damaged old palette must not block a fresh generation. */ }
          }
          if (*job.alive) {
            writeState(palettePath(), palette);
            applyThemeTargets(palette, targets, job.alive.get());
            published = *job.alive;
          }
        }
      }
    } catch (const std::exception& e) { if (!failure.empty()) failure += "; "; failure += e.what(); }
    lock.lock(); busy = false;
    if (*job.alive) {
      error = failure;
      if (published) lastWallpaper = job.wallpaper.string();
    }
  }
}
}
