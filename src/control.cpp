#include "ipc.h"
#include "buckets.h"
#include "theme.h"
#include "theme_targets.h"
#include "appearance.h"
#include "app_palette.h"
#include <fstream>
#include <iostream>

int main(int argc, char** argv) {
  using namespace ballpaper;
  const std::string help = "Usage: ballpaperctl status | outputs | stop [OUTPUT]\n"
    "       ballpaperctl apply FILE [--output NAME] [--mode cover|contain|stretch|center]\n"
    "       ballpaperctl pause|resume|mute|unmute [OUTPUT]\n       ballpaperctl volume 0..100 [OUTPUT]\n"
    "       ballpaperctl colors generate FILE [comfort|classic|neon|monochrome] | show | mode dark|light | set ROLE '#RRGGBB' | apply [noctalia|hellwal]\n"
    "       ballpaperctl colors targets [noctalia hellwal|none] | follow on|off | style comfort|classic|neon|monochrome\n"
    "       ballpaperctl colors noctalia-saved on|off\n"
    "       ballpaperctl appearance source builtin|noctalia | connect-noctalia\n"
    "       ballpaperctl buckets list | directory PATH | create NAME | rename BUCKET NAME | delete BUCKET | activate BUCKET\n"
    "       ballpaperctl buckets add|remove BUCKET FILE... | rotation BUCKET SECONDS [shuffle|name|name-desc|newest|oldest]\n"
    "       ballpaperctl buckets add-folder|remove-folder BUCKET FOLDER... (includes subfolders)\n"
    "       ballpaperctl buckets same-wallpaper on|off\n"
    "       ballpaperctl buckets picker BUCKET default|slices|depth|wall|hex|sandy|hand|collection|fan\n"
    "       ballpaperctl workspaces transition MILLISECONDS (0–5000)\n"
    "       ballpaperctl workspaces enable|disable\n"
    "       ballpaperctl workspaces [assign-bucket WORKSPACE BUCKET | assign-image WORKSPACE FILE | clear WORKSPACE] [--output NAME]\n"
    "       ballpaperctl rotation pause|resume|next [OUTPUT]\n";
  try {
    if (argc < 2 || std::string(argv[1]) == "--help") { std::cout << help; return argc < 2 ? 1 : 0; }
    Json message{{"command", argv[1]}};
    const std::string command = argv[1];
    if(command=="buckets") {
      if(argc<3)throw std::runtime_error(help);
      const std::string action=argv[2];Json op{{"action",action}};
      if(action=="list" && argc==3){std::cout<<loadBuckets().dump(2)<<'\n';return 0;}
      if(action=="directory" && argc==4)op["directory"]=argv[3];
      else if(action=="same-wallpaper" && argc==4 && (std::string(argv[3])=="on" || std::string(argv[3])=="off"))op["enabled"]=std::string(argv[3])=="on";
      else if(action=="create" && argc==4)op["name"]=argv[3];
      else if((action=="activate" || action=="delete") && argc==4)op["bucket"]=argv[3];
      else if(action=="picker" && argc==5){op["bucket"]=argv[3];op["view"]=argv[4];}
      else if(action=="rename" && argc==5){op["bucket"]=argv[3];op["name"]=argv[4];}
      else if((action=="add" || action=="remove" || action=="add-folder" || action=="remove-folder") && argc>=5){op["bucket"]=argv[3];op["paths"]=Json::array();for(int i=4;i<argc;++i)op["paths"].push_back(argv[i]);}
      else if(action=="rotation" && (argc==5 || argc==6)) {
        std::size_t used=0;const auto seconds=std::stoll(argv[4],&used);if(used!=std::string(argv[4]).size())throw std::runtime_error("Interval must be whole seconds");
        op["bucket"]=argv[3];op["seconds"]=seconds;if(argc==6)op["order"]=argv[5];
      }else throw std::runtime_error(help);
      std::cout<<changeBuckets(op).dump(2)<<'\n';return 0;
    }
    if(command=="workspaces" && argc>2) {
      const std::string action=argv[2];
      if((action=="enable" || action=="disable") && argc==3) {
        std::cout<<changeBuckets({{"action","workspace-enabled"},{"enabled",action=="enable"}}).dump(2)<<'\n';return 0;
      }
      if(action=="transition" && argc==4) {
        std::size_t used=0;const auto duration=std::stoll(argv[3],&used);
        if(used!=std::string(argv[3]).size())throw std::runtime_error("Duration must be whole milliseconds");
        std::cout<<changeBuckets({{"action","workspace-transition"},{"milliseconds",duration}}).dump(2)<<'\n';return 0;
      }
      const int expected=action=="clear"?4:5;
      if((action!="clear" && action!="assign-bucket" && action!="assign-image") || (argc!=expected && argc!=expected+2))throw std::runtime_error(help);
      std::string key;
      if(argc==expected+2) {
        if(std::string(argv[expected])!="--output")throw std::runtime_error(help);
        std::size_t used=0;const int index=std::stoi(argv[3],&used);
        if(used!=std::string(argv[3]).size() || index<1 || index>64)throw std::runtime_error("Workspace position must be 1–64 with --output");
        const auto snapshot=request({{"command","workspaces"}});
        for(const auto& row:snapshot.value("workspaces",Json::array()))
          if(row.contains("output") && row["output"]==argv[expected+1] && row.value("index",0)==index)key=workspaceKey(row);
        if(key.empty())throw std::runtime_error("Workspace not found; start Ballpaper under current Umbriel first");
      }else key=Json::array({"name",argv[3]}).dump();
      Json op{{"action",action=="clear"?"unassign":"assign"},{"workspace",key}};
      if(action!="clear")op[action=="assign-bucket"?"bucket":"path"]=argv[4];
      std::cout<<changeBuckets(op).dump(2)<<'\n';return 0;
    }
    if(command=="rotation") {
      if(argc<3 || argc>4)throw std::runtime_error(help);
      const auto result=request({{"command","rotation"},{"action",argv[2]},{"output",argc==4?argv[3]:"*"}});
      std::cout<<result.dump(2)<<'\n';return result.value("ok",false)?0:1;
    }
    if(command=="appearance") {
      if(argc==3 && std::string(argv[2])=="connect-noctalia")connectNoctaliaAppPalette();
      else if(argc==4 && std::string(argv[2])=="source") {
        auto settings=loadAppearance();settings.colourSource=argv[3];saveAppearance(settings);
      }else throw std::runtime_error(help);
      std::cout<<Json{{"ok",true},{"colour_source",loadAppearance().colourSource},{"palette",noctaliaAppPalettePath().string()}}.dump(2)<<'\n';return 0;
    }
    if (command == "colors") {
      if (argc < 3) throw std::runtime_error(help);
      const std::string action = argv[2];
      if (action == "targets" || action == "follow" || action == "style" || action == "noctalia-saved") {
        auto settings = loadThemeSettings();
        if (action == "targets" && argc > 3) {
          settings.targets.clear();
          if (argc != 4 || std::string(argv[3]) != "none")
            for (int i = 3; i < argc; ++i)
              if (std::find(settings.targets.begin(), settings.targets.end(), argv[i]) == settings.targets.end()) settings.targets.emplace_back(argv[i]);
        } else if (action == "follow" && argc == 4 && (std::string(argv[3]) == "on" || std::string(argv[3]) == "off")) {
          settings.followWallpaper = std::string(argv[3]) == "on";
        } else if (action == "noctalia-saved" && argc == 4 && (std::string(argv[3]) == "on" || std::string(argv[3]) == "off")) {
          settings.noctaliaSavedPalettes = std::string(argv[3]) == "on";
        } else if (action == "style" && argc == 4) settings.style = argv[3];
        else if (action != "targets" || argc != 3) throw std::runtime_error(help);
        if (argc > 3) saveThemeSettings(settings);
        std::cout << themeSettingsJson(settings).dump(2) << '\n'; return 0;
      }
      Json palette;
      if (action == "generate") {
        if (argc < 4 || argc > 5) throw std::runtime_error(help);
        palette = generatePalette(fs::absolute(argv[3]), argc == 5 ? argv[4] : "comfort");
      } else {
        std::ifstream file(palettePath());
        if (!file) throw std::runtime_error("Generate or save a palette first");
        palette = Json::parse(file); validatePalette(palette);
        if (action == "show" && argc == 3) { std::cout << palette.dump(2) << '\n'; return 0; }
        if (action == "mode" && argc == 4) selectPaletteMode(palette, argv[3]);
        else if (action == "set" && argc == 5) setPaletteRole(palette, argv[3], palette.value("mode", "dark"), argv[4]);
        else if (action == "apply" && (argc == 3 || argc == 4)) {
          auto targets = argc == 4 ? std::vector<std::string>{argv[3]} : loadThemeSettings().targets;
          // Preserve the original command's Hellwal-template behavior until targets are configured.
          if (targets.empty()) targets = {"hellwal"};
          applyThemeTargets(palette, targets);
          std::cout << Json{{"ok", true}, {"applied", true}}.dump(2) << '\n'; return 0;
        } else throw std::runtime_error(help);
      }
      writeState(palettePath(), palette);
      std::cout << Json{{"ok", true}, {"palette", palettePath().string()}, {"roles", palette["colors"].size()}}.dump(2) << '\n';
      return 0;
    }
    if (command == "apply") {
      if (argc < 3) throw std::runtime_error(help);
      message["path"] = fs::absolute(argv[2]).lexically_normal().string();
      message["output"] = "*"; message["mode"] = "cover";
      for (int i = 3; i < argc; ++i) {
        const std::string option = argv[i];
        if ((option != "--output" && option != "--mode") || i + 1 >= argc) throw std::runtime_error(help);
        message[option.substr(2)] = argv[++i];
      }
      if (!validMode(message["mode"])) throw std::runtime_error("Unknown image fit mode");
    } else if (command == "pause" || command == "resume" || command == "mute" || command == "unmute") {
      if (argc > 3) throw std::runtime_error(help);
      message = {{"command", "playback"}, {"property", command == "pause" || command == "resume" ? "pause" : "mute"},
        {"value", command == "pause" || command == "mute"}, {"output", argc == 3 ? argv[2] : "*"}};
    } else if (command == "volume") {
      if (argc < 3 || argc > 4) throw std::runtime_error(help);
      std::size_t used = 0; const int volume = std::stoi(argv[2], &used);
      if (used != std::string(argv[2]).size() || volume < 0 || volume > 100) throw std::runtime_error("Volume must be 0..100");
      message = {{"command", "playback"}, {"property", "volume"}, {"value", volume}, {"output", argc == 4 ? argv[3] : "*"}};
    } else if (command == "stop") {
      if (argc > 3) throw std::runtime_error(help);
      message["output"] = argc == 3 ? argv[2] : "*";
    } else if ((command != "status" && command != "outputs" && command != "workspaces") || argc != 2) throw std::runtime_error(help);
    auto response = request(message);
    std::cout << response.dump(2) << '\n';
    return response.value("ok", false) ? 0 : 1;
  } catch (const std::exception& e) { std::cerr << "ballpaperctl: " << e.what() << '\n'; return 1; }
}
