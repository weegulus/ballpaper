#include "ipc.h"
#include "library.h"
#include "schedule.h"
#include "providers.h"
#include "palette_library.h"
#include "playback_policy.h"
#include "look_pack.h"
#include "decoder.h"
#include "settings.h"
#include "buckets.h"
#include "wallhaven_storage.h"
#include "wallpaper_actions.h"
#include "wallpaper_portal.h"
#include "background_targets.h"
#include "theme.h"
#include "theme_model.h"
#include "noctalia_transfer.h"
#include "theme_targets.h"
#include "appearance.h"
#include "app_palette.h"
#include <fstream>
#include <iostream>

int main(int argc, char** argv) {
  using namespace ballpaper;
  const std::string help = "Usage: ballpaperctl status | outputs | stop [OUTPUT]\n"
    "       ballpaperctl apply FILE [--output NAME] [--mode cover|contain|stretch|center]\n"
    "       ballpaperctl portal FILE [--set-on background|lockscreen|both]\n"
    "       ballpaperctl backgrounds status | setup swaylock|hyprlock|regreet|sddm|noctalia|noctalia-greeter\n"
    "       ballpaperctl backgrounds enable|disable lockscreen|greeter\n"
    "       ballpaperctl backgrounds automatic lockscreen|greeter on|off | next lockscreen|greeter\n"
    "       ballpaperctl backgrounds select lockscreen|greeter CONSUMER\n"
    "       ballpaperctl backgrounds set|export lockscreen|greeter FILE\n"
    "       ballpaperctl backgrounds refresh-command [EXECUTABLE ARG...] (empty clears; {image} is the exported snapshot)\n"
    "       ballpaperctl current [show|download|favorite] [OUTPUT] (use '*' explicitly for all displays)\n"
    "       ballpaperctl look-pack export|check|import FILE.toml\n"
    "       ballpaperctl playback-policy show | set deduplicate_audio|pause_on_battery|mute_on_battery on|off | set pause_below_percent 0..100\n"
    "       ballpaperctl image effects FILE SETTINGS.toml | export FILE DESTINATION.png\n"
    "       ballpaperctl palettes list | save|load|remove NAME | bind FILE\n"
    "       ballpaperctl online bing [MARKET] | youtube QUERY | download ITEM.json | weather\n"
    "       ballpaperctl schedule list|check|enable|disable | import FILE.toml | location LAT LONG|none\n"
    "       ballpaperctl lock|unlock [OUTPUT] | history [list|previous|next|clear] [OUTPUT]\n"
    "       ballpaperctl pause|resume|mute|unmute [OUTPUT]\n       ballpaperctl volume 0..100 [OUTPUT]\n"
    "       ballpaperctl colors generate FILE [SCHEME] | schemes | builtins | builtin NAME | show | mode dark|light|auto | set ROLE '#RRGGBB' | apply [ballpaper|noctalia|hellwal]\n"
    "       ballpaperctl colors targets [noctalia hellwal|none] | follow on|off | style comfort|classic|neon|monochrome\n"
    "       ballpaperctl colors noctalia-saved on|off\n"
    "       ballpaperctl colors import-noctalia [SOURCE] [--state DIR] [--relocate OLD NEW]\n"
    "       ballpaperctl colors export-noctalia DIR | associations | relocate OLD NEW\n"
    "       ballpaperctl colors adjust MODE SCOPE hue|saturation|brightness|contrast VALUE\n"
    "       ballpaperctl colors reset MODE ROLE|adjustments | contrast|improve-contrast MODE FG BG\n"
    "       ballpaperctl appearance source builtin|noctalia | connect-noctalia\n"
    "       ballpaperctl buckets list | directory PATH | create NAME | rename BUCKET NAME | delete BUCKET | activate BUCKET\n"
    "       ballpaperctl buckets add|remove BUCKET FILE... | rotation BUCKET SECONDS [shuffle|name|name-desc|newest|oldest|manual]\n"
    "       ballpaperctl buckets add-folder|remove-folder BUCKET FOLDER... (includes subfolders)\n"
    "       ballpaperctl buckets same-wallpaper on|off\n"
    "       ballpaperctl buckets reserve BUCKET desktop|lockscreen|greeter\n"
    "       ballpaperctl buckets picker BUCKET default|slices|depth|wall|hex|sandy|hand|collection|fan\n"
    "       ballpaperctl library list [DIRECTORY] [FILTER.toml] | info FILE | favorite|hide FILE on|off | tags FILE TAG... | notes FILE TEXT\n"
    "       ballpaperctl buckets filter BUCKET FILTER.toml|none | reorder BUCKET FILE... | assign-output BUCKET OUTPUT | unassign-output OUTPUT\n"
    "       ballpaperctl workspaces transition MILLISECONDS (0–5000)\n"
    "       ballpaperctl workspaces enable|disable\n"
    "       ballpaperctl workspaces [assign-bucket WORKSPACE BUCKET | assign-image WORKSPACE FILE | clear WORKSPACE] [--output NAME]\n"
    "       ballpaperctl rotation pause|resume|next [OUTPUT]\n";
  try {
    if (argc < 2 || std::string(argv[1]) == "--help") { std::cout << help; return argc < 2 ? 1 : 0; }
    Json message{{"command", argv[1]}};
    const std::string command = argv[1];
    if(command=="backgrounds") {
      const std::string action=argc>=3?argv[2]:"status";
      if(action=="refresh-command") {
        std::vector<std::string> args;for(int i=3;i<argc;++i)args.push_back(argv[i]);
        configureBackgroundRefresh(args);std::cout<<backgroundTargetsStatus().dump(2)<<'\n';return 0;
      }
      if(action=="status" && argc<=3){std::cout<<backgroundTargetsStatus().dump(2)<<'\n';return 0;}
      if(action=="select" && argc==5){configureBackgroundConsumer(argv[3],argv[4]);std::cout<<backgroundTargetsStatus().dump(2)<<'\n';return 0;}
      if(action=="automatic" && argc==5 && (std::string(argv[4])=="on" || std::string(argv[4])=="off")) {
        configureBackgroundAutomation(argv[3],std::string(argv[4])=="on");
        std::cout<<backgroundTargetsStatus().dump(2)<<'\n';return 0;
      }
      if(action=="next" && argc==4) {
        const auto result=request({{"command","background-next"},{"target",argv[3]}});
        if(!result.value("ok",false))throw std::runtime_error(result.value("error","Cannot advance screen"));
        std::cout<<result.dump(2)<<'\n';return 0;
      }
      if(action=="setup" && argc==4){std::cout<<backgroundSetup(argv[3]);return 0;}
      if((action=="enable" || action=="disable") && argc==4) {
        configureBackgroundTarget(argv[3],action=="enable");std::cout<<backgroundTargetsStatus().dump(2)<<'\n';return 0;
      }
      if((action=="set" || action=="export") && argc==5) {
        std::atomic_bool alive=true;
        if(action=="set")std::cout<<setBackgroundImage(fs::absolute(argv[4]),argv[3],alive).dump(2)<<'\n';
        else std::cout<<Json{{"ok",true},{"exported_image",exportBackgroundImage(fs::absolute(argv[4]),argv[3],alive).string()},{"published",false}}.dump(2)<<'\n';
        return 0;
      }
      throw std::runtime_error(help);
    }
    if(command=="portal") {
      if(argc!=3 && !(argc==5 && std::string(argv[3])=="--set-on"))throw std::runtime_error(help);
      if(isVideo(argv[2]))throw std::runtime_error("The wallpaper portal supports still images only");
      std::atomic_bool alive=true;
      const bool applied=setPortalWallpaper(fs::absolute(argv[2]),argc==5?argv[4]:"background",alive);
      std::cout<<Json{{"ok",applied},{"cancelled",!applied}}.dump()<<'\n';return applied?0:1;
    }
    if(command=="current") {
      const std::string action=argc>=3?argv[2]:"show",output=argc>=4?argv[3]:"";
      if(argc>4 || (action!="show" && action!="download" && action!="favorite"))throw std::runtime_error(help);
      const auto items=selectCurrentWallpapers(request({{"command","status"}}),output,action!="show");
      const auto config=loadBuckets();const auto library=fs::path(config.value("directory",defaultLibrary().string()));
      Json rows=Json::array();
      for(const auto& item:items) {
        auto row=currentWallpaperJson(item);
        if(action!="show") {
          row["path"]=keepWallpaper(item.item,item.bucket,action=="favorite",library).string();
          row["action"]=action;
        }
        rows.push_back(std::move(row));
      }
      std::cout<<Json{{"ok",true},{"wallpapers",rows}}.dump(2)<<'\n';return 0;
    }
    #include "control_library.inc"
    if(command=="buckets") {
      if(argc<3)throw std::runtime_error(help);
      const std::string action=argv[2];Json op{{"action",action}};
      if(action=="list" && argc==3){std::cout<<loadBuckets().dump(2)<<'\n';return 0;}
      if(action=="filter" && argc==5){op["bucket"]=argv[3];op["filter"]=std::string(argv[4])=="none"?Json::object():readSettings(fs::absolute(argv[4]));}
      else if(action=="assign-output" && argc==5){op["bucket"]=argv[3];op["output"]=argv[4];}
      else if(action=="unassign-output" && argc==4)op["output"]=argv[3];
      else if(action=="reorder" && argc>=4){op["bucket"]=argv[3];op["paths"]=Json::array();for(int i=4;i<argc;++i)op["paths"].push_back(fs::absolute(argv[i]).lexically_normal().string());}
      else if(action=="directory" && argc==4)op["directory"]=argv[3];
      else if(action=="same-wallpaper" && argc==4 && (std::string(argv[3])=="on" || std::string(argv[3])=="off"))op["enabled"]=std::string(argv[3])=="on";
      else if(action=="create" && argc==4)op["name"]=argv[3];
      else if((action=="activate" || action=="delete") && argc==4)op["bucket"]=argv[3];
      else if(action=="reserve" && argc==5){op["bucket"]=argv[3];op["target"]=argv[4];}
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
        if(key.empty())throw std::runtime_error("Workspace not found; start Ballpaper under Umbriel, Niri or Hyprland first");
      }else key=Json::array({"name",argv[3]}).dump();
      Json op{{"action",action=="clear"?"unassign":"assign"},{"workspace",key}};
      if(action!="clear")op[action=="assign-bucket"?"bucket":"path"]=argv[4];
      std::cout<<changeBuckets(op).dump(2)<<'\n';return 0;
    }
    if(command=="look-pack") {
      if(argc!=4)throw std::runtime_error(help);
      const std::string action=argv[2];const auto path=fs::absolute(argv[3]);
      if(action=="export"){if(fs::exists(path))throw std::runtime_error("Destination already exists");writeSettings(path,makeLookPack());std::cout<<Json{{"path",path.string()}}.dump()<<'\n';return 0;}
      const auto pack=readSettings(path);
      if(action=="check"){validateLookPack(pack);std::cout<<Json{{"ok",true},{"sections",pack.at("settings").size()}}.dump()<<'\n';return 0;}
      if(action=="import"){const auto backup=importLookPack(pack);std::cout<<Json{{"ok",true},{"backup",backup.string()}}.dump()<<'\n';return 0;}
      throw std::runtime_error(help);
    }
    if(command=="playback-policy") {
      auto config=loadPlaybackPolicy();
      if(argc==5 && std::string(argv[2])=="set") {const std::string key=argv[3],value=argv[4];if(key=="pause_below_percent"){std::size_t n=0;const int number=std::stoi(value,&n);if(n!=value.size())throw std::runtime_error("Use a whole percentage");config[key]=number;}else {if(value!="on" && value!="off")throw std::runtime_error("Use on or off");config[key]=value=="on";}savePlaybackPolicy(config);}
      else if(argc!=2 && !(argc==3 && std::string(argv[2])=="show"))throw std::runtime_error(help);
      std::cout<<config.dump(2)<<'\n';return 0;
    }
    if(command=="image") {
      if(argc==5 && std::string(argv[2])=="export"){exportAdjustedImage(fs::absolute(argv[3]),fs::absolute(argv[4]),loadImageAdjustments(argv[3]));std::cout<<Json{{"path",fs::absolute(argv[4]).string()}}.dump(2)<<'\n';return 0;}
      if(argc==5 && std::string(argv[2])=="effects"){const auto settings=parseImageAdjustments(readSettings(fs::absolute(argv[4])));saveImageAdjustments(argv[3],settings);std::cout<<imageAdjustmentsJson(settings).dump(2)<<'\n';return 0;}
      throw std::runtime_error(help);
    }
    if(command=="palettes") {
      if(argc==3 && std::string(argv[2])=="list"){std::cout<<listNamedPalettes().dump(2)<<'\n';return 0;}
      if(argc!=4)throw std::runtime_error(help);
      const std::string action=argv[2];
      if(action=="load"){auto palette=loadNamedPalette(argv[3]);writeState(palettePath(),palette);std::cout<<palette.dump(2)<<'\n';return 0;}
      if(action=="remove"){removeNamedPalette(argv[3]);std::cout<<Json{{"ok",true}}.dump()<<'\n';return 0;}
      std::ifstream input(palettePath());if(!input)throw std::runtime_error("Save a palette first");const auto palette=Json::parse(input);
      if(action=="save")saveNamedPalette(argv[3],palette);else if(action=="bind")saveWallpaperPalette(fs::absolute(argv[3]),palette);else throw std::runtime_error(help);
      std::cout<<Json{{"ok",true}}.dump()<<'\n';return 0;
    }
    if(command=="online") {
      if(argc<3)throw std::runtime_error(help);
      const std::string provider=argv[2];
      const auto library=fs::path(loadBuckets().value("directory",defaultLibrary().string()));SearchResults results;
      if(provider=="bing" && argc<=4)results=searchBing(library,argc==4?argv[3]:"en-GB");
      else if(provider=="youtube" && argc==4)results=searchYouTube(argv[3],library);
      else if(provider=="download" && argc==4){
        const auto data=Json::parse(std::ifstream(argv[3]));
        Item item{data.at("path"),data.value("name",""),data.value("preview",""),data.at("url"),data.value("source",""),data.value("artist",""),data.value("metadata",Json::object())};
        const auto config=loadBuckets();
        const bool wallhaven=item.metadata.value("provider","")=="Wallhaven" || item.url.starts_with("https://w.wallhaven.cc/");
        const auto path=wallhaven?saveWallhavenItem(item,wallhavenDownloadDirectory(config,config.at("active_bucket"),loadWallhavenSettings(),library)):downloadOnlineItem(item);
        std::cout<<Json{{"path",path.string()}}.dump(2)<<'\n';return 0;
      }
      else if(provider=="weather" && argc==3){const auto config=loadSchedules();if(!config.contains("location"))throw std::runtime_error("Set schedule location first");std::cout<<refreshWeather(config["location"]).dump(2)<<'\n';return 0;}
      else throw std::runtime_error(help);
      Json rows=Json::array();for(const auto& item:results.items)rows.push_back({{"path",item.path},{"name",item.name},{"preview",item.preview},{"url",item.url},{"source",item.source},{"artist",item.artist},{"metadata",item.metadata}});std::cout<<rows.dump(2)<<'\n';return 0;
    }
    if(command=="schedule") {
      const std::string action=argc>=3?argv[2]:"list";
      if(action=="location" && (argc==4 || argc==5)){auto config=loadSchedules();if(argc==4 && std::string(argv[3])=="none")config.erase("location");else if(argc==5){std::size_t a=0,b=0;const auto lat=std::stod(argv[3],&a),lon=std::stod(argv[4],&b);if(a!=std::string(argv[3]).size() || b!=std::string(argv[4]).size())throw std::runtime_error("Use decimal coordinates");config["location"]={{"latitude",lat},{"longitude",lon}};}else throw std::runtime_error(help);saveSchedules(config);std::cout<<config.dump(2)<<'\n';return 0;}
      if(action=="list" && argc<=3){std::cout<<loadSchedules().dump(2)<<'\n';return 0;}
      if(action=="import" && argc==4){const auto config=readSettings(fs::absolute(argv[3]));saveSchedules(config);std::cout<<config.dump(2)<<'\n';return 0;}
      if((action=="enable" || action=="disable") && argc==3){auto config=loadSchedules();config["enabled"]=action=="enable";saveSchedules(config);std::cout<<config.dump(2)<<'\n';return 0;}
      if(action=="check" && argc==3){const auto config=loadSchedules();std::vector<std::string> outputs;try{for(const auto& row:request({{"command","outputs"}}).at("outputs"))outputs.push_back(row.at("name"));}catch(...){}const auto context=scheduleContext(config,outputs);Json result=Json::array();for(const auto& rule:config["rules"])result.push_back({{"id",rule.at("id")},{"matches",rule.value("enabled",true) && matchesSchedule(rule.at("when"),context)}});std::cout<<result.dump(2)<<'\n';return 0;}
      throw std::runtime_error(help);
    }
    if(command=="history" || command=="lock" || command=="unlock") {
      if(argc>(command=="history"?4:3))throw std::runtime_error(help);
      Json op{{"command",command},{"output",argc==(command=="history"?4:3)?argv[argc-1]:"*"}};
      if(command=="history")op["action"]=argc>=3?argv[2]:"list";
      const auto result=request(op);std::cout<<result.dump(2)<<'\n';return result.value("ok",false)?0:1;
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
      if(action=="schemes"){std::cout<<Json(generationSchemes()).dump(2)<<'\n';return 0;}
      if(action=="builtins"){std::cout<<Json(builtinThemeNames()).dump(2)<<'\n';return 0;}
      if(action=="associations"){std::cout<<importedThemeAssociations().dump(2)<<'\n';return 0;}
      if(action=="import-noctalia"){
        ThemeImportOptions opts;int i=3;if(i<argc && !std::string(argv[i]).starts_with("--"))opts.source=argv[i++];
        while(i<argc){std::string option=argv[i++];if(option=="--state" && i<argc)opts.state=argv[i++];else if(option=="--relocate" && i+1<argc){auto from=argv[i++];opts.relocate.emplace_back(from,argv[i++]);}else throw std::runtime_error("Use --state DIR or --relocate OLD NEW");}
        std::cout<<importNoctaliaThemes(opts).dump(2)<<'\n';return 0;
      }
      if(action=="export-noctalia" && argc==4){std::cout<<exportNoctaliaThemes(fs::absolute(argv[3])).dump(2)<<'\n';return 0;}
      if(action=="relocate" && argc==5){std::cout<<relocateThemeAssociations(argv[3],argv[4]).dump(2)<<'\n';return 0;}
      if(action=="builtin" && argc==4){writeState(palettePath(),builtinTheme(argv[3]));return 0;}
      Json palette;
      if (action == "generate") {
        if (argc < 4 || argc > 5) throw std::runtime_error(help);
        palette = upgradeTheme(generatePalette(fs::absolute(argv[3]), argc == 5 ? argv[4] : loadThemeSettings().style));
        if(fs::exists(palettePath())){auto previous=Json::parse(std::ifstream(palettePath()));if(previous.value("wallpaper","")==palette.value("wallpaper","") && previous.contains("theme")){regenerateTheme(previous,palette);palette=std::move(previous);}}
      } else {
        std::ifstream file(palettePath());
        if (!file) throw std::runtime_error("Generate or save a palette first");
        palette = upgradeTheme(Json::parse(file));
        if (action == "show" && argc == 3) { std::cout << palette.dump(2) << '\n'; return 0; }
        if(action=="adjust" && argc==7){const std::string mode=argv[3],scope=argv[4];auto settings=palette["theme"]["adjustments"].value(mode,Json::object()).value(scope,Json::object());settings[argv[5]]=std::stod(argv[6]);setThemeAdjustment(palette,mode,scope,settings);}
        else if(action=="reset" && argc==5){if(std::string(argv[4])=="adjustments")resetThemeAdjustments(palette,argv[3],"*");else resetThemeRole(palette,argv[3],argv[4]);}
        else if((action=="contrast" || action=="improve-contrast") && argc==6){if(action=="contrast"){std::cout<<Json{{"ratio",colourContrast(palette["colors"].at(argv[4]).at(argv[3]).at("color"),palette["colors"].at(argv[5]).at(argv[3]).at("color"))}}.dump()<<'\n';return 0;}improveThemeContrast(palette,argv[3],argv[4],argv[5]);}
        else if (action == "mode" && argc == 4) setThemePolicy(palette, argv[3]);
        else if (action == "set" && argc == 5) setPaletteRole(palette, argv[3], palette.value("mode", "dark"), argv[4]);
        else if (action == "apply" && (argc == 3 || argc == 4)) {
          auto targets = argc == 4 ? std::vector<std::string>{argv[3]} : loadThemeSettings().targets;
          // With no external targets selected, apply the portable theme to Ballpaper.
          if (targets.empty()) targets = {"ballpaper"};
          applyThemeTargets(palette, targets);
          std::cout << Json{{"ok", true}, {"applied", true},{"note",std::ranges::find(targets,"noctalia")!=targets.end()?"Noctalia derives some shell roles from fixed inputs; the portable theme preserves all roles.":""}}.dump(2) << '\n'; return 0;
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
  } catch (const BackgroundSuperseded&) {
    std::cout<<Json{{"ok",true},{"superseded",true},{"published",false}}.dump(2)<<'\n';
    return 0;
  } catch (const std::exception& e) { std::cerr << "ballpaperctl: " << e.what() << '\n'; return 1; }
}
