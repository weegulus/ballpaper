  fs::path displayFavouritePath(const CurrentWallpaper& row,const Json& config,const Json& settings,
                               const fs::path& library) {
    if(!isCachedWallhaven(row.item.path))return row.item.path;
    return wallhavenDownloadDirectory(config,row.bucket,settings,library)/
        fs::path(row.item.path).filename();
  }
  void loadDisplayAnnotations(std::vector<CurrentWallpaper>& rows,const fs::path& library) {
    const auto annotations=loadLibraryAnnotations(),config=loadBuckets(),settings=loadWallhavenSettings();
    for(auto& row:rows) {
      row.item.metadata.update(libraryAnnotation(annotations,row.item.path));
      if(!isCachedWallhaven(row.item.path))continue;
      try {
        const auto kept=displayFavouritePath(row,config,settings,library);
        row.item.metadata["favorite"]=fs::is_regular_file(kept) &&
            libraryAnnotation(annotations,kept).value("favorite",false);
      }catch(...){} // A display can still be shown when its download destination is ambiguous.
    }
  }
  bool currentWallpapersPage=false,currentWallpapersLoading=false;
  std::string greeterCommand;
  int backgroundTargetChoice=0;
  void openBackgroundSettings() { openAutomation("backgrounds"); }
  struct ScreenLibrary {
    std::string target,bucket,previousQuery;
    Json previousFilters;
    GalleryView previousView;
    bool forRule;
  };
  std::optional<ScreenLibrary> screenLibrary;
  void openScreenLibrary(const std::string& target) {
    if(busy || choosingFiles || screenLibrary)return;
    const bool forRule=automationPage=="rule";
    if(forRule) {
      commitAutomationField();
      if(!automationEdit.empty())return;
    }
    if(selectionMode)toggleSelection();
    screenLibrary=ScreenLibrary{target,"all",remote?localQuery:query,libraryFilters,gallery.view,forRule};
    gallery.preview=false;status.clear();items.clear();filtered.clear();
    localLibrary();
    query.clear();filter();
  }
  void closeScreenLibrary() {
    const bool forRule=screenLibrary->forRule;
    query=std::move(screenLibrary->previousQuery);
    libraryFilters=std::move(screenLibrary->previousFilters);
    gallery.setView(screenLibrary->previousView);
    screenLibrary.reset();
    gallery.preview=false;editingSearch=libraryTools=false;libraryEdit.clear();
    items.clear();filter();rescan();
    if(forRule){automationPage="rule";status.clear();invalidate();}
    else openAutomation("screens");
  }
  void backgroundImageButtons(float x,float y,float width,const std::string& target) {
    const float fileWidth=std::min(140.F,width*.36F);
    primaryButton(x,y,width-fileWidth-8,"Choose from Library",[this,target]{openScreenLibrary(target);});
    button(x+width-fileWidth,y,fileWidth,"Choose file…",[this,target]{chooseBackgroundFile(target);});
  }
  void chooseBackgroundFile(const std::string& target) {
    choose(target=="greeter"?"Choose login screen image":"Choose lock screen image",false,false,[this,target](const auto& paths){
      Item item;item.path=paths.front().string();item.name=paths.front().filename().string();
      setExternalBackground(std::move(item),target);
    });
  }
  void confirmLoginBackground(const std::string& name,std::function<void()> apply) {
    openDialog({"Change login image for all users?",name,{
      {"Cancel",92,ButtonTone::Normal,{}},
      {"Set login image",152,ButtonTone::Primary,std::move(apply)}},{}});
  }
  void copyBackgroundText(std::string content) {
    work([this,content=std::move(content)]{
      const auto result=runTool({"wl-copy","--type","text/plain","--",content},std::chrono::seconds(3),&alive);
      if(result.code)throw std::runtime_error("Could not copy: "+result.error.substr(0,180));
      return std::string("Copied. Review and apply the instructions outside Ballpaper.");
    });
  }
  void applyPreparedGreeter() {
    work([this]{
      const auto result=setBackgroundImage(backgroundImagePath("greeter"),"greeter",alive);
      if(!result.value("published",false))throw std::runtime_error("Run the one-time permission command first, then try again.");
      return std::string("Login image updated. It appears when your configured greeter next loads it.");
    });
  }
  std::map<std::string,fs::file_time_type> screenPreviewTimes;
  void toggleScreenRules(const std::string& target,bool on) {
    auto apply=[this,target,on]{
      try {
        configureBackgroundAutomation(target,on);
        if(on)startAutomation();
        status=on?"Screen rules enabled.":"Screen rules paused. The last image is retained.";
      }catch(const std::exception& e){status=e.what();}
      invalidate();
    };
    if(target=="greeter" && on)openDialog({"Allow automatic login images?","Current and future rule images will be public to all users.",{
      {"Cancel",92,ButtonTone::Normal,{}},{"Allow updates",144,ButtonTone::Primary,apply}},{}});
    else apply();
  }
  void renderScreenSchedules(float left,float area,float h) {
    for(int i=0;i<2;++i)button(left+i*(area+8)/2,80,(area-8)/2,i?"Login screen":"Lock screen",
      [this,i]{backgroundTargetChoice=i;pageScroll=0;status.clear();invalidate();},backgroundTargetChoice==i);
    const bool login=backgroundTargetChoice==1;
    const std::string target=login?"greeter":"lockscreen";
    Json entry=Json::object();
    try{entry=backgroundTargetsStatus().at(target);}catch(const std::exception& e){status=e.what();}
    const bool enabled=entry.value("enabled",false),ready=enabled && entry.value("updates_ready",true);
    const bool automatic=entry.value("automatic",false);
    const auto live=automationStatus.value("backgrounds",Json::object()).value(target,Json::object());
    const auto active=live.value("schedule_rule","");
    const auto& rules=scheduleSettings["rules"];
    std::vector<int> rows;
    for(std::size_t i=0;i<rules.size();++i)if(rules[i].value("target","desktop")==target)rows.push_back(i);
    const float x=left+16,inner=area-32,right=x+inner;
    const float firstCard=296,hookHeight=96,rulesHeight=132+rows.size()*80,updatesHeight=152;
    const float rulesTop=firstCard+(login?updatesHeight:hookHeight)+12;
    const float updatesTop=login?firstCard:rulesTop+rulesHeight+12;
    beginScroll(130,h-54,(login?rulesTop+rulesHeight:updatesTop+updatesHeight)+20);
    surface(*root,left,138,area,146,rgbHex(appColours.palette.container),12);
    const float preview=std::min({216.F,inner*.33F,inner-332}),body=x+preview+16;
    rect(*root,x,154,preview,114,rgbHex(appColours.palette.surface),9);
    const std::string path=entry.value(login?"published_image":"image","");
    std::error_code ec;
    // The export is atomically renamed into place. Keep the periodic mtime
    // check as a fallback when the directory or file watch is unavailable.
    if(!login && !lockPreviewWatch && fs::is_directory(fs::path(path).parent_path(),ec)) {
      lockPreviewWatch=previewWatcher.watch(path,[this,path]{
        screenPreviewTimes.erase(path);
        if(automationPage=="screens" && backgroundTargetChoice==0)invalidate();
      },FileWatcher::WatchTrigger::WriteCompleted);
    }
    const auto stamp=fs::last_write_time(path,ec);
    if(!ec && screenPreviewTimes[path]!=stamp){invalidateThumbnail(path);screenPreviewTimes[path]=stamp;}
    if(ec || !thumbnail(path,x,154,preview,114,9))icon(x+preview/2-14,197,"photo",28,muted);
    text(*root,body,154,!enabled?"Setup required":!ready?"Permission needed":ec?"No image yet":"Current image",17,ink,right-body-(enabled?80:0),TextEllipsize::End,FontWeight::SemiBold);
    paragraph(body,182,login?"Visible to everyone when the greeter next loads.":"Your locker loads this image when it opens or refreshes.",right-body,12,2);
    if(enabled) {
      button(right-74,148,74,"Setup…",[this]{openBackgroundSettings();},false,30);
      backgroundImageButtons(body,230,right-body,target);
    }else primaryButton(body,230,right-body,login?"Set up login screen…":"Set up lock screen…",[this]{openBackgroundSettings();});

    if(!login) {
      sectionCard(left,firstCard,area,hookHeight,"Auto update Lock Screen wallpaper");
      paragraph(x,firstCard+48,enabled?
        "Lock screen exports are enabled. When on, the lock screen follows desktop wallpaper changes.":
        "Lock screen exports are disabled. Enable them in Displays → Lock & Login → Lock screen.",inner,13,2);
      try {
        onOffPair(right,firstCard+10,lockScreenWallpaperHookEnabled(),[this](bool on){
          try{setLockScreenWallpaperHook(on);status.clear();}
          catch(const std::exception& e){status=e.what();}
          invalidate();
        });
      }catch(const std::exception& e){status=e.what();}
    }

    sectionCard(left,rulesTop,area,rulesHeight,"Screen rules");
    primaryButton(right-102,rulesTop+12,102,"New rule",[this,target]{editRule(-1,target);});
    button(right-214,rulesTop+12,104,"All rules",[this]{openAutomation("rules");});
    auto available=targetBuckets();std::erase(available,"all");
    std::vector<std::string> options{"Create a bucket…"};
    for(const auto& id:available)options.push_back(bucketConfig["buckets"][id]["name"]);
    menuButton(x,rulesTop+60,154,"Reserve bucket…",options,[this,target,available](int at){
      if(!at){automationPage.clear();openBuckets();beginBucketEdit("create",target);return;}
      try{
        bucketConfig=changeBuckets({{"action","reserve"},{"bucket",available[at-1]},{"target",target}});
        status="Bucket reserved. Choose New rule to schedule it.";
      }catch(const std::exception& e){status=e.what();}
      invalidate();
    });
    const auto ids=targetBuckets(target);
    std::vector<std::string> names;
    for(const auto& id:ids)names.push_back(bucketConfig["buckets"][id]["name"]);
    if(ids.empty())text(*root,x+166,rulesTop+72,"Reserve a bucket or use a file.",12,muted,inner-166);
    else menuButton(x+162,rulesTop+60,inner-162,"Edit reserved buckets ("+std::to_string(ids.size())+")…",names,[this,ids](int at){
      selectedBucket=ids[at];automationPage.clear();openBuckets();
    });
    text(*root,x,rulesTop+108,rows.empty()?"Add a rule to rotate images or select one by time of day.":"First match wins. Change priority in All rules.",12,muted,inner);
    float y=rulesTop+138;
    for(int i:rows){
      const auto& rule=rules[i];
      const auto id=rule.value("id","");
      text(*root,x,y,(rule.value("enabled",true)?"":"Off · ")+id,14,id==active?accent:ink,inner-86);
      text(*root,x,y+22,describeSchedule(rule["when"]),12,muted,inner-86);
      text(*root,x,y+42,ruleResult(rule),12,muted,inner-86);
      button(right-76,y+10,76,"Edit",[this,i]{editRule(i);});
      y+=80;
    }

    sectionCard(left,updatesTop,area,updatesHeight,"Automatic updates");
    if(ready || automatic)onOffPair(right,updatesTop+10,automatic,[this,target](bool on){toggleScreenRules(target,on);});
    std::string detail=!ready?"Complete Setup to use automatic updates.":!automatic?"Off · the last image stays in place.":
      !scheduleSettings.value("enabled",true)?"Rules are off in Automation → Rules.":!automationOnline?"Waiting for the wallpaper service…":
      !live.value("error","").empty()?live.value("error",""):active.empty()?"No matching rule. The last image stays in place.":
      (live.value("pending",false)?"Preparing · ":"Active · ")+active;
    text(*root,x,updatesTop+49,detail,13,automatic?accent:muted,inner);
    const bool canAdvance=automatic && !active.empty() && live.value("bucket",false);
    const bool noHint=live.value("cadence","")=="unlock" && !live.value("lock_hint_available",false);
    paragraph(x,updatesTop+74,login?"Prepare the next login image while signed in. Choose Once per session to change it once per sign-in.":
      noHint?"Lock state unavailable. Choose Daily, use Next image or run ballpaperctl backgrounds next lockscreen after unlocking.":
      "After unlock prepares the next image if your locker reports locks to logind. Choose Daily or Repeat for other lockers.",inner-(canAdvance?112:0),12,4);
    if(canAdvance)button(right-104,updatesTop+82,104,"Next image",[this,target]{
      work([target]{
        const auto result=request({{"command","background-next"},{"target",target}});
        if(!result.value("ok",false))throw std::runtime_error(result.value("error","Cannot advance screen"));
        return std::string("Next image queued.");
      });
    });
    endScroll();text(*root,left,h-38,status,12,muted,area);
  }
  void renderBackgroundSettings(float left,float area,float h) {
    displayTabs(left,area);
    for(int i=0;i<2;++i)button(left+i*(area+8)/2,134,(area-8)/2,i?"Login screen":"Lock screen",[this,i]{backgroundTargetChoice=i;pageScroll=0;status.clear();invalidate();},backgroundTargetChoice==i);
    const bool login=backgroundTargetChoice==1;
    const std::string target=login?"greeter":"lockscreen";
    Json entry;
    try{entry=backgroundTargetsStatus().at(target);}catch(const std::exception& e){status=e.what();entry=Json::object();}
    const auto consumer=entry.value("consumer",std::string{});
    const std::vector<std::string> ids=login?std::vector<std::string>{"","regreet","sddm","noctalia-greeter","custom"}:std::vector<std::string>{"","swaylock","hyprlock","noctalia","custom"};
    const std::vector<std::string> names=login?std::vector<std::string>{"Choose your greeter…","ReGreet","SDDM","Noctalia Greeter","Other greeter"}:std::vector<std::string>{"Choose your locker…","swaylock","Hyprlock","Noctalia","Other locker"};
    const auto found=std::ranges::find(ids,consumer);const int selected=found==ids.end()?0:found-ids.begin();
    const auto format=entry.value("format","file");
    std::string guide;
    if(selected)try{guide=backgroundSetup(consumer=="custom"?(login?"custom-greeter":"custom-lockscreen"):consumer=="noctalia-greeter" && format=="nixos"?"noctalia-greeter-nixos":consumer);}catch(const std::exception& e){status=e.what();}
    const int lines=std::max(8,static_cast<int>(std::count(guide.begin(),guide.end(),'\n')+guide.size()/std::max(20.F,area/7)+2));
    const float afterGuide=466+lines*18+24;
    beginScroll(182,h-64,selected?afterGuide+(login?620:456):410);
    button(left+area-128,194,128,"Screen rules…",[this]{openAutomation("screens");});
    dropdownButton(left,194,area-136,names,selected,[this,target,ids](int at){
      if(!at)return;
      try{configureBackgroundConsumer(target,ids[at]);status="Consumer selected. Apply the instructions below before enabling exports.";}
      catch(const std::exception& e){status=e.what();}pageScroll=0;invalidate();
    });
    if(!selected) {
      paragraph(left,258,login?"Choose the greeter that displays your login screen. Ballpaper does not assume your distribution or greeter.":"Choose the program that locks your session. Exporting an image alone does not configure that program to display it.",area,14,5);
      endScroll();text(*root,left,h-38,status,11,muted,area);return;
    }
    if(consumer=="noctalia-greeter")dropdownButton(left,246,area,{"Edit greeter.toml","Managed through NixOS"},format=="nixos"?1:0,[this,target,consumer](int at){
      try{configureBackgroundConsumer(target,consumer,at?"nixos":"file");}catch(const std::exception& e){status=e.what();}invalidate();
    });
    text(*root,left,consumer=="noctalia-greeter"?286:254,entry.value("enabled",false)?
      (entry.value("exported",false)?"Image exported · updates enabled":"No image selected · choose an image below"):
      (entry.value("exported",false)?"Updates off · the last image is retained":"Setup has not been confirmed"),12,muted,area);
    text(*root,left,306,"1. Configure the background once",17,ink,area);
    paragraph(left,344,consumer=="noctalia"?"Run these commands in your terminal with Noctalia running. They select Ballpaper's image, disable desktop capture, and refresh the image after future changes.":"Merge these settings into the file named below, keeping your existing authentication settings. Ballpaper does not edit your locker or greeter configuration.",area,12,4);
    button(left,410,area,consumer=="noctalia"?"Copy setup commands":"Copy configuration",[this,guide]{copyBackgroundText(guide);});
    paragraph(left,466,guide,area,12,lines);
    float y=afterGuide;
    if(login) {
      text(*root,left,y,"2. Allow image updates once",17,ink,area);
      paragraph(left,y+34,entry.value("updates_ready",false)?"The dedicated image directory is writable. Explicit login image selections can update it without another permission command.":"Authorize once to create a public image directory for your account. Use the terminal command if your desktop has no polkit agent.",area,12,4);
      if(!entry.value("updates_ready",false)) {
        primaryButton(left,y+112,(area-8)/2,"Authorize with polkit…",[this]{authorizeLogin();});
        button(left+(area+8)/2,y+112,(area-8)/2,"Terminal command…",[this]{
        try{greeterCommand=greeterSetupCommand();openAutomation("greeter-command");}catch(const std::exception& e){status=e.what();invalidate();}
        });
      }
      y+=164;
    }
    const bool enabled=entry.value("enabled",false);
    button(left,y,area,enabled?(login?"Disable login image updates":"Disable lock screen image updates"):"I applied the configuration · enable exports",[this,target,enabled]{
      try{configureBackgroundTarget(target,!enabled);status=enabled?"Image updates disabled. The last image and external settings are retained.":"Exports enabled. Choose an image below to finish setup.";}
      catch(const std::exception& e){status=e.what();}invalidate();
    });
    paragraph(left,y+48,"Enabling confirms you applied the settings above; it does not create an image or verify the external configuration.",area,11,3);
    y+=110;
    text(*root,left,y,login?"3. Choose the login image":"2. Choose the lock screen image",17,ink,area);
    paragraph(left,y+34,"Choose a single image here. To rotate a collection, open Screen rules above. Desktop timers run independently.",area,12,4);
    if(enabled)backgroundImageButtons(left,y+112,area,target);
    else text(*root,left,y+122,"Enable image updates above before choosing an image.",12,muted,area);
    y+=172;
    if(login && enabled && entry.value("exported",false) && entry.value("updates_ready",false)) {
      button(left,y,area,"Apply prepared login image…",[this]{confirmLoginBackground("Use the previously exported login image.",[this]{applyPreparedGreeter();});});
      y+=54;
    }
    paragraph(left,y,"Disabling stops future image updates. It keeps the last image and your locker or greeter settings. To stop displaying that image, choose a different background in your locker or greeter, or undo the copied configuration. This does not disable locking or login.",area,12,8);
    endScroll();text(*root,left,h-38,status,11,muted,area);
  }
  void authorizeLogin() {
    work([this]{
      authorizeGreeterUpdates(alive);
      DeferredCall::callLater([this]{if(alive && automationPage=="greeter-command"){backgroundTargetChoice=1;openBackgroundSettings();}});
      return std::string("Permission granted. Login images can now be published.");
    });
  }
  void renderGreeterCommand(float left,float area,float h) {
    displayTabs(left,area);
    beginScroll(134,h-64,700);
    text(*root,left,146,"One-time permission setup",20,ink,area);
    paragraph(left,184,"Authorize with polkit or run the command below to create a publicly readable image directory for your account. Later changes need no password.",area,13,4);
    primaryButton(left+(area+8)/2,280,(area-8)/2,"Authorize with polkit…",[this]{authorizeLogin();});
    button(left,280,(area-8)/2,"Copy setup command",[this]{copyBackgroundText(greeterCommand);});
    paragraph(left,338,greeterCommand,area,12,8);
    paragraph(left,506,"Configure your greeter to read: "+publicGreeterImage().string(),area,12,4);
    button(left,602,area,"Return to login setup",[this]{backgroundTargetChoice=1;openBackgroundSettings();});
    endScroll();text(*root,left,h-38,status,11,muted,area);
  }
  void setExternalBackground(Item item,std::string target,bool confirmed=false) {
    try{
      if(!backgroundTargetsStatus().at(target).value("enabled",false)) {
        if(screenLibrary)closeScreenLibrary();
        backgroundTargetChoice=target=="greeter"?1:0;openBackgroundSettings();status="Choose your consumer and complete its one-time configuration first.";return;
      }
    }catch(const std::exception& e){status=e.what();invalidate();return;}
    if(target=="greeter" && !confirmed) {
      confirmLoginBackground(item.name,[this,item]{setExternalBackground(item,"greeter",true);});return;
    }
    if(screenLibrary)closeScreenLibrary();
    work([this,item,target]{
      const auto path=downloadOnlineItem(item,&alive);
      const auto result=setBackgroundImage(path,target,alive);
      if(target=="greeter" && !result.value("published",false))DeferredCall::callLater([this,command=result.at("command").get<std::string>()]{
        if(!alive)return;
        greeterCommand=command;openAutomation("greeter-command");
      });
      return target=="greeter"?(result.value("published",false)?std::string("Login image updated for the configured greeter."):std::string("Image prepared. Complete the one-time permission setup."))
                             :std::string("Lock screen image exported for the configured locker.");
    });
  }
  std::uint64_t currentGeneration=0;
  std::vector<CurrentWallpaper> currentRows;
  void refreshCurrentWallpapers() {
    if(currentWallpapersLoading)return;
    currentWallpapersLoading=true;const auto generation=++currentGeneration;
    status="Reading current wallpapers…";invalidate();
    launch([this,generation,library=directory]{
      std::vector<CurrentWallpaper> rows;std::string error;
      try{
        rows=currentWallpapers(request({{"command","status"}}));
        loadDisplayAnnotations(rows,library);
      }catch(const std::exception& e){error=e.what();}
      if(!alive)return;
      DeferredCall::callLater([this,generation,rows=std::move(rows),error]() mutable {
        if(!alive || generation!=currentGeneration)return;
        currentWallpapersLoading=false;currentRows=std::move(rows);
        if(currentWallpapersPage)status=error;
        invalidate();
      });
    });
  }
  void openCurrentWallpapers() {
    if(selectionMode)toggleSelection();
    bucketsPage=layerSettings=colors=about=libraryTools=false;
    automationPage.clear();libraryEdit.clear();whEdit.clear();
    editingPath=editingSearch=libraryReveal=false;closeDropdown();
    currentWallpapersPage=true;pageScroll=0;refreshCurrentWallpapers();invalidate();
  }
  void keepCurrentWallpaper(CurrentWallpaper row) {
    const auto library=directory;
    work([this,row,library]{
      const auto path=keepWallpaper(row.item,row.bucket,false,library,&alive);
      const auto config=loadBuckets();
      DeferredCall::callLater([this,config]{if(alive){bucketConfig=config;if(!remote)rescan();invalidate();}});
      return "Saved: "+path.string();
    });
  }
  void toggleDisplayFavourite(CurrentWallpaper row) {
    const auto library=directory;
    work([this,row,library]{
      const auto target=displayFavouritePath(row,loadBuckets(),loadWallhavenSettings(),library);
      const bool favorite=!(fs::is_regular_file(target) &&
          libraryAnnotation(loadLibraryAnnotations(),target).value("favorite",false));
      if(favorite)keepWallpaper(row.item,row.bucket,true,library,&alive);
      else editLibraryAnnotation(target,{{"favorite",false}});
      const auto config=loadBuckets();
      DeferredCall::callLater([this,row,favorite,config]{
        if(!alive)return;
        bucketConfig=config;
        for(auto* rows:{&currentRows,&automationWallpapers})for(auto& shown:*rows)
          if(shown.item.path==row.item.path && (!isCachedWallhaven(shown.item.path) || shown.bucket==row.bucket))
            shown.item.metadata["favorite"]=favorite;
        if(libraryDisplay && libraryDisplay->item.path==row.item.path && libraryDisplay->bucket==row.bucket) {
          libraryDisplay->item.metadata["favorite"]=favorite;
          if(libraryItem && libraryItem->path==row.item.path)libraryItem->metadata["favorite"]=favorite;
        }
        if(!remote)rescan();
        invalidate();
      });
      return std::string(favorite?"Favourite saved.":"Favourite removed.");
    });
  }
  void displayFavouriteButton(float x,float y,const CurrentWallpaper& row) {
    const bool active=row.item.metadata.value("favorite",false);
    const auto hint=active?"Remove favourite":isCachedWallhaven(row.item.path)?"Favourite and keep":"Add to favourites";
    squareIconButton(x,y,active?"heart-filled":"heart",hint,[this,row]{toggleDisplayFavourite(row);},active);
  }
  void wallpaperDetails(Item item,const std::string& bucket={}) {
    try {
      item=restoreWallhavenItem(std::move(item));
      if(item.metadata.value("provider","")=="Wallhaven")openWallhavenDetails(item,false,bucket);
      else openLibraryTools(item);
    }catch(const std::exception& e){status=e.what();invalidate();}
  }
  void wallpaperMenu(std::size_t index,float x,float y) {
    if(index>=filtered.size() || busy || screenLibrary)return;
    selectFromPointer(index);
    Item item=items[filtered[index]];
    try{item=restoreWallhavenItem(std::move(item));}catch(const std::exception& e){status=e.what();invalidate();return;}
    const auto bucket=bucketConfig.at("active_bucket").get<std::string>();
    const bool wallhaven=item.metadata.value("provider","")=="Wallhaven";
    Json annotation;
    try{annotation=libraryAnnotation(loadLibraryAnnotations(),item.path);}
    catch(const std::exception& e){status=e.what();invalidate();return;}
    std::vector<std::string> labels{"Details"};
    if(wallhaven)labels.push_back("Download");
    if(wallhaven || fs::is_regular_file(item.path))labels.push_back(isCachedWallhaven(item.path)?"Favourite & keep":annotation.value("favorite",false)?"Remove favourite":"Favourite");
    const int portalAt=labels.size();
    const bool portalAvailable=!isVideo(item.path) && item.metadata.value("provider","")!="YouTube";
    if(portalAvailable)labels.push_back("Set via desktop portal…");
    const int backgroundsAt=labels.size();labels.push_back("Lock screen / login background…");
    dropdown=Dropdown{{x,y,280,0,{}},labels,[this,item,bucket,wallhaven,annotation,portalAt,portalAvailable,backgroundsAt,x,y](int at){
      if(at==backgroundsAt) {
        dropdown=Dropdown{{x,y,280,0,{}},{"Set lock screen background","Set login background…","Configure backgrounds…"},[this,item](int target){
          if(target==2)openBackgroundSettings();else setExternalBackground(item,target?"greeter":"lockscreen");
        }};dropdown->actions=true;invalidate();return;
      }
      if(portalAvailable && at==portalAt){
        dropdown=Dropdown{{x,y,240,0,{}},{"Desktop background","Lock screen","Both"},[this,item](int target){
          const std::string destination=target==0?"background":target==1?"lockscreen":"both";
          work([this,item,destination]{
            const auto path=downloadOnlineItem(item,&alive);
            return std::string(setPortalWallpaper(path,destination,alive)?"Wallpaper set through the desktop portal.":"Portal request cancelled.");
          });
        }};dropdown->actions=true;invalidate();return;
      }
      if(at==0){wallpaperDetails(item,bucket);return;}
      if(wallhaven && at==1){keepWallhaven(item,false,bucket);return;}
      if(isCachedWallhaven(item.path)){keepWallhaven(item,true,bucket);return;}
      try{editLibraryAnnotation(item.path,{{"favorite",!annotation.value("favorite",false)}});status="Favourite updated.";if(!remote)rescan();}
      catch(const std::exception& e){status=e.what();}invalidate();
    }};
    dropdown->actions=true;
    gallery.setHover({});invalidate();
  }
  void renderCurrentWallpapers(float left,float area,float h) {
    text(*root,left,59,"View and save the wallpaper currently shown on each display.",12,muted,area);
    displayTabs(left,area);
    button(left+area-84,80,84,currentWallpapersLoading?"Reading…":"Refresh",[this]{refreshCurrentWallpapers();});
    beginScroll(134,h-70,150+currentRows.size()*192);
    if(currentRows.empty()){
      paragraph(left,150,currentWallpapersLoading?"Reading your displays…":"No wallpapers to show. Set a wallpaper or start a schedule, then refresh.",area,15,3);
      if(!currentWallpapersLoading)primaryButton(left,220,152,"Browse wallpapers",[this]{showLibrary();});
    }
    for(std::size_t i=0;i<currentRows.size();++i) {
      const auto row=currentRows[i];const auto& item=row.item;const float y=144+i*192;
      if(y+180<scrollTop+pageScroll || y>scrollBottom+pageScroll)continue;
      surface(*root,left,y,area,180,rgbHex(appColours.palette.container),10);
      if(!thumbnail(item.path,left+12,y+12,128,88,8,256,true))icon(left+60,y+40,isVideo(item.path)?"player-play":"photo",24,muted);
      text(*root,left+154,y+14,row.output+(row.workspace.empty()?"":" · "+row.workspace),21,ink,area-166,TextEllipsize::End,FontWeight::SemiBold);
      text(*root,left+154,y+49,item.name,16,ink,area-166);
      const auto bucket=bucketConfig.at("buckets").value(row.bucket,Json::object()).value("name",row.bucket);
      text(*root,left+154,y+76,"Bucket: "+bucket,13,muted,area-166);
      const bool wallhaven=item.metadata.value("provider","")=="Wallhaven" || isCachedWallhaven(item.path);
      const float width=area-72,cell=wallhaven?(width-8)/2:width;
      button(left+12,y+122,cell,"Additional Settings",[this,row]{openLibraryTools(row.item,row);});
      if(wallhaven)button(left+20+cell,y+122,cell,"Download",[this,row]{keepCurrentWallpaper(row);});
      displayFavouriteButton(left+area-52,y+121,row);
    }
    endScroll();text(*root,left,h-38,status,11,muted,area);
  }
