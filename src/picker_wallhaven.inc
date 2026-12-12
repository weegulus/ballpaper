// Picker members: Wallhaven uses the same controls, scrolling and bucket chooser as local pages.
  void openWallhaven(const std::string& page) {
    if(selectionMode)toggleSelection();
    ++whGeneration;remote=true;bucketsPage=layerSettings=colors=about=false;
    libraryReveal=viewMenu=editingPath=editingSearch=false;whEdit.clear();whDraft.clear();
    whPage=page;pageScroll=0;dropdown.reset();
    if(page=="search")query=whFilters.value("q","");
    if(page=="account")whUsername=whSettings.value("username","");
    status=page=="account"?"Public browsing works without an account.":page=="collections"?"Browse public collections or connect your own account.":page=="search"?"Choose filters, then Search. Save searches to reuse or link to buckets.":"Choose wallpapers, collections or saved searches.";
    invalidate();
  }
  std::string wallhavenField(const std::string& field) const {
    if(field=="username")return whUsername;
    if(field=="key")return whKey;
    if(field=="public")return whPublic;
    if(field=="name")return whSavedName;
    return whFilters.value(field,"");
  }
  void commitWallhavenField() {
    if(whEdit=="username")whUsername=whDraft;else if(whEdit=="key")whKey=whDraft;
    else if(whEdit=="public")whPublic=whDraft;else if(whEdit=="name")whSavedName=whDraft;
    else if(!whEdit.empty()){whFilters[whEdit]=whDraft;if(whEdit=="q")query=whDraft;}
    whDraft.clear();whEdit.clear();invalidate();
  }
  void wallhavenKeyboard(const KeyboardEvent& event) {
    if((event.modifiers&KeyMod::Ctrl) && (event.sym==XKB_KEY_v || event.sym==XKB_KEY_V)){paste();return;}
    if((event.modifiers&KeyMod::Ctrl) && (event.sym==XKB_KEY_a || event.sym==XKB_KEY_A)){replaceInput=true;return;}
    if(event.sym==XKB_KEY_Escape){whDraft.clear();whEdit.clear();}
    else if(event.sym==XKB_KEY_Return || event.sym==XKB_KEY_Tab)commitWallhavenField();
    else if(event.sym==XKB_KEY_BackSpace){if(replaceInput)whDraft.clear();else if(!whDraft.empty()){auto n=whDraft.size()-1;while(n && (static_cast<unsigned char>(whDraft[n])&0xc0)==0x80)--n;whDraft.erase(n);}replaceInput=false;}
    else if(event.utf32>=32 && event.utf32!=127 && !(event.modifiers&(KeyMod::Ctrl|KeyMod::Alt|KeyMod::Super))) {
      if(replaceInput){whDraft.clear();replaceInput=false;}char encoded[5]{};
      const int n=xkb_keysym_to_utf8(event.sym,encoded,sizeof(encoded));if(n>1 && whDraft.size()<1024)whDraft.append(encoded,n-1);
    }
    invalidate();
  }
  void wallhavenInput(float x,float y,float width,const std::string& field,const std::string& label) {
    text(*root,x,y,label,12,muted,width);
    auto value=whEdit==field?whDraft:wallhavenField(field);
    if(field=="key")value=std::string(value.size(),'*');
    button(x,y+22,width,value+(whEdit==field?"│":""),[this,field]{commitWallhavenField();whEdit=field;whDraft=wallhavenField(field);replaceInput=true;invalidate();},whEdit==field);
  }
  void wallhavenFilter(float x,float y,float width,const std::string& field,const std::vector<std::string>& values,const std::vector<std::string>& labels) {
    const auto at=std::ranges::find(values,whFilters.value(field,""));
    dropdownButton(x,y,width,labels,at==values.end()?0:at-values.begin(),[this,field,values](int i){commitWallhavenField();whFilters[field]=values[i];whFilters["seed"]="";invalidate();});
  }
  Json currentWallhavenSource() {
    commitWallhavenField();
    if(!whCollection.empty()){auto source=whCollection;source["limit"]=whLimit;return source;}
    auto filters=whFilters;filters["q"]=query;filters["seed"]="";
    return {{"kind","search"},{"label",whSavedName.empty()?(query.empty()?"Wallhaven discovery":query.substr(0,128)):whSavedName},
      {"filters",filters},{"limit",whLimit}};
  }
  void chooseWallhavenBucket(const Json& source,std::optional<Item> item={}) {
    try {
      if(!source.empty())validateWallhavenSource(source);
      bucketConfig=loadBuckets();whPendingSource=source;whPendingItem=std::move(item);
      bucketsPage=true;workspacePage=schedulePage=false;bucketEdit.clear();bucketMenu=true;pageScroll=0;
      if(!whBucketTarget.empty() && bucketConfig["buckets"].contains(whBucketTarget)){const auto id=whBucketTarget;whBucketTarget.clear();finishWallhavenBucket(id);}
      invalidate();
    }catch(const std::exception& e){status=e.what();invalidate();}
  }
  void finishWallhavenBucket(const std::string& id) {
    if(!whPendingSource.empty()) {
      const auto source=whPendingSource;
      if(!bucketOperation({{"action","link-wallhaven"},{"bucket",id},{"source",source}}))return;
      whPendingSource=Json::object();selectedBucket=id;bucketMenu=false;bucketStatus="Linked. Downloads refresh hourly; cached wallpapers work offline.";
      refreshWallhavenSource(source);startAutomation();invalidate();return;
    }
    if(!whPendingItem)return;
    const auto item=*whPendingItem;
    work([this,id,item]{
      const auto path=downloadWallhaven(item,&alive);
      auto updated=changeBuckets({{"action","add"},{"bucket",id},{"paths",Json::array({path.string()})}});
      DeferredCall::callLater([this,id,updated]{if(!alive)return;bucketConfig=updated;selectedBucket=id;whPendingItem.reset();bucketMenu=false;bucketStatus="Wallpaper added. Changes saved.";invalidate();});
      return std::string("Wallpaper added to bucket.");
    });
  }
  void saveWallhavenSearch() {
    commitWallhavenField();
    try {
      if(whSavedName.empty())throw std::runtime_error("Enter a name for this search.");
      auto config=loadWallhavenSettings();auto filters=whFilters;filters["q"]=query;filters["seed"]="";
      auto& searches=config["searches"];auto it=std::find_if(searches.begin(),searches.end(),[this](const auto& s){return s.value("name","")==whSavedName;});
      const Json entry{{"name",whSavedName},{"filters",filters}};
      if(it==searches.end())searches.push_back(entry);else *it=entry;
      saveWallhavenSettings(config);whSettings=config;status="Search saved.";
    }catch(const std::exception& e){status=e.what();}invalidate();
  }
  void browseWallhavenCollections(bool own=false) {
    commitWallhavenField();if(busy)return;
    if(!own && whPublic.starts_with("https://")) {
      try{whCollection=wallhavenCollectionLink(whPublic);whCollection["purity"]=whFilters.value("purity","100");searchRemote();}catch(const std::exception& e){status=e.what();invalidate();}return;
    }
    const auto user=own?whSettings.value("username",""):whPublic;
    if(user.empty()){status="Enter a username, or connect your account.";invalidate();return;}
    const auto generation=++whGeneration;
    work([this,user,own,generation]{
      WallhavenClient client(wallhavenApiKey(&alive),&alive);auto collections=client.collections(own?"":user);
      DeferredCall::callLater([this,user,collections,generation]{if(!alive || generation!=whGeneration)return;whCollections=collections;whCollectionUser=user;invalidate();});
      return std::string("Choose a collection to browse or link to a bucket.");
    });
  }
  void connectWallhaven() {
    commitWallhavenField();const auto user=whUsername,key=whKey;
    if(user.empty() || key.empty()){status="Enter your Wallhaven username and API key.";invalidate();return;}
    try {validateWallhavenSource({{"kind","collection"},{"username",user},{"id",1},{"label","Account"}});}
    catch(const std::exception& e){status=e.what();invalidate();return;}
    work([this,user,key]{
      auto config=loadWallhavenSettings();
      if(config.value("connected",false) && config.value("username","")!=user)throw std::runtime_error("Disconnect the current account before connecting another.");
      config["username"]=user;config["connected"]=true;
      const auto preferences=WallhavenClient(key,&alive).settings();
      auto filters=defaultWallhavenSearch();
      auto bits=[&](const char* name,const std::array<const char*,3>& choices){std::string b="000";const auto a=preferences.value(name,Json::array());for(int i=0;i<3;++i)if(std::find(a.begin(),a.end(),choices[i])!=a.end())b[i]='1';return b;};
      filters["categories"]=bits("categories",{"general","anime","people"});filters["purity"]=bits("purity",{"sfw","sketchy","nsfw"});
      const auto ratios=preferences.value("aspect_ratios",Json::array()),resolutions=preferences.value("resolutions",Json::array());
      if(!ratios.empty())filters["ratios"]=ratios[0];
      if(!resolutions.empty())filters["resolutions"]=resolutions[0];
      filters["topRange"]=preferences.value("toplist_range","1M");
      try{validateWallhavenSearch(filters);config["account_filters"]=filters;}catch(...){config["account_filters"]=defaultWallhavenSearch();}
      storeWallhavenApiKey(user,key,&alive);saveWallhavenSettings(config);
      DeferredCall::callLater([this,config]{if(!alive)return;whSettings=config;std::fill(whKey.begin(),whKey.end(),'\0');whKey.clear();invalidate();});
      return std::string("Connected. The API key is stored in your desktop keyring.");
    });
  }
  void openWallhavenDetails() {
    if(filtered.empty() || busy)return;
    const auto item=items[filtered[selected]];whDetailItem=item;whDetails=item.metadata;openWallhaven("details");
    const auto generation=whGeneration;
    work([this,item,generation]{
      auto details=WallhavenClient(wallhavenApiKey(&alive),&alive).details(item.metadata.at("id"));
      DeferredCall::callLater([this,details,generation]{if(!alive || generation!=whGeneration)return;whDetails=details;invalidate();});
      return std::string("Explore the tags, uploader and related wallpapers.");
    });
  }
  void wallhavenDiscover(const std::string& sorting,const std::string& q="") {
    whCollection=Json::object();whFilters["sorting"]=sorting;query=q;whFilters["q"]=q;searchRemote();
  }
  void openWallhavenLink(const std::string& url) {
    if(!url.starts_with("https://") && !url.starts_with("http://")){status="No web source is available.";invalidate();return;}
    work([this,url]{const auto result=runTool({"xdg-open",url},std::chrono::seconds(10),&alive);if(result.code)throw std::runtime_error("Could not open the browser.");return std::string("Opened in your browser.");});
  }
  void renderWallhaven(float left,float area,float h) {
    const std::array<std::string,5> pages{"discover","search","collections","saved","account"},labels{"Discover","Search","Collections","Saved","Account"};
    const float tab=(area-24)/3;
    for(int i=0;i<5;++i)button(left+(i%3)*(tab+8),80+(i/3)*46,tab,labels[i],[this,page=pages[i]]{openWallhaven(page);},whPage==pages[i]);
    const float half=(area-8)/2;
    if(whPage=="discover") {
      beginScroll(182,h-68,540);
      text(*root,left,194,"Find your next wallpaper",20,ink,area);
      const std::array<std::string,4> modes{"date_added","toplist","random","favorites"},names{"Latest wallpapers","Toplist","Random discovery","Most favourited"};
      for(int i=0;i<4;++i)iconButton(left+(i%2)*(half+8),240+(i/2)*54,half,"photo",names[i],[this,mode=modes[i]]{wallhavenDiscover(mode);});
      button(left,362,area,"Match my display…",[this]{const auto [width,height]=editorDisplay();whFilters.erase("resolutions");whFilters["atleast"]=std::to_string(static_cast<int>(width))+"x"+std::to_string(static_cast<int>(height));whCollection=Json::object();openWallhaven("search");});
      paragraph(left,420,"Browse collections, save searches and link them to buckets. Scheduled wallpapers keep working with your downloaded collection when offline.",area,14,4);
      endScroll();
    } else if(whPage=="search") {
      beginScroll(182,h-68,930);
      wallhavenInput(left,190,area,"q","Search · tags, keywords, @uploader or like:wallpaper-id");
      wallhavenFilter(left,270,half,"sorting",{"date_added","relevance","random","views","favorites","toplist"},{"Latest","Relevance","Random","Most viewed","Most favourited","Toplist"});
      wallhavenFilter(left+half+8,270,half,"topRange",{"1d","3d","1w","1M","3M","6M","1y"},{"Past day","Past 3 days","Past week","Past month","Past 3 months","Past 6 months","Past year"});
      text(*root,left,328,"Categories",13,ink,area);
      const float third=(area-16)/3;
      for(int i=0;i<3;++i) {
        const auto mask=whFilters.value("categories","111");
        button(left+i*(third+8),354,third,std::array{"General","Anime","People"}[i],[this,i]{auto bits=whFilters.value("categories","111");bits[i]=bits[i]=='1'?'0':'1';whFilters["categories"]=bits;invalidate();},mask[i]=='1');
      }
      wallhavenFilter(left,410,area,"purity",{"100","110","111"},{"SFW only","SFW + Sketchy","All ratings · API key required"});
      wallhavenInput(left,466,half,"atleast","Minimum resolution · e.g. 1920x1080");
      wallhavenInput(left+half+8,466,half,"ratios","Aspect ratio · e.g. 16x9");
      wallhavenFilter(left,546,half,"colors",{"","000000","ffffff","999999","cc0000","ff9900","ffff00","77cc33","0066cc","993399","ea4c88"},{"Any colour","Black","White","Grey","Red","Orange","Yellow","Green","Blue","Purple","Pink"});
      wallhavenFilter(left+half+8,546,half,"order",{"desc","asc"},{"Descending","Ascending"});
      button(left,604,half,busy?"Searching…":"Search",[this]{commitWallhavenField();whCollection=Json::object();searchRemote();},true);
      button(left+half+8,604,half,"Reset filters",[this]{whFilters=defaultWallhavenSearch();query.clear();whEdit.clear();invalidate();});
      wallhavenInput(left,668,area,"name","Saved search name");
      button(left,746,half,"Save search",[this]{saveWallhavenSearch();});
      button(left+half+8,746,half,"Link to bucket…",[this]{whCollection=Json::object();chooseWallhavenBucket(currentWallhavenSource());});
      renderWallhavenLimit(left,area,804);
      endScroll();
    } else if(whPage=="collections") {
      beginScroll(182,h-68,440+whCollections.size()*100);
      wallhavenInput(left,190,area,"public","Username or collection URL");
      button(left,266,half,busy?"Loading…":"Browse public",[this]{browseWallhavenCollections();},true);
      button(left+half+8,266,half,"My collections",[this]{browseWallhavenCollections(true);});
      renderWallhavenLimit(left,area,322);
      if(whCollections.empty())paragraph(left,406,"Enter a username to browse public collections, or connect your account to include your private collections.",area,14,3);
      for(std::size_t i=0;i<whCollections.size();++i) {
        const auto& entry=whCollections[i];const float y=414+i*100;
        surface(*root,left,y,area,90,rgbHex(appColours.palette.container),10);
        text(*root,left+12,y+10,entry.at("label"),15,ink,area-24);
        const Json source{{"kind","collection"},{"username",whCollectionUser},{"id",entry.at("id")},{"label",entry.at("label")},{"purity",whFilters.value("purity","100")},{"limit",whLimit}};
        button(left+12,y+42,half-16,"Browse · "+std::to_string(entry.value("count",0)),[this,source]{whCollection=source;searchRemote();});
        button(left+half+8,y+42,half-16,"Link to bucket…",[this,source]{chooseWallhavenBucket(source);});
      }
      endScroll();
    } else if(whPage=="saved") {
      const auto searches=whSettings.value("searches",Json::array());beginScroll(182,h-68,250+searches.size()*140);
      if(searches.empty())paragraph(left,200,"No saved searches yet. Set your filters in Search, give the search a name and save it here.",area,15,3);
      for(std::size_t i=0;i<searches.size();++i) {
        const auto entry=searches[i];const float y=194+i*140;
        surface(*root,left,y,area,128,rgbHex(appColours.palette.container),10);text(*root,left+12,y+12,entry.at("name"),15,ink,area-24);
        button(left+12,y+46,half-16,"Browse",[this,entry]{whFilters=entry.at("filters");whSavedName=entry.at("name");whCollection=Json::object();query=whFilters.value("q","");searchRemote();});
        button(left+half+8,y+46,half-16,"Link to bucket…",[this,entry]{chooseWallhavenBucket({{"kind","search"},{"label",entry.at("name")},{"filters",entry.at("filters")},{"limit",whLimit}});});
        button(left+12,y+88,half-16,"Edit",[this,entry]{whFilters=entry.at("filters");whSavedName=entry.at("name");query=whFilters.value("q","");openWallhaven("search");},false,28);
        button(left+half+8,y+88,half-16,"Remove",[this,entry]{try{auto config=loadWallhavenSettings();auto& list=config["searches"];list.erase(std::remove_if(list.begin(),list.end(),[&](const auto& s){return s.at("name")==entry.at("name");}),list.end());saveWallhavenSettings(config);whSettings=config;status="Search removed. Linked bucket sources are kept.";}catch(const std::exception& e){status=e.what();}invalidate();},false,28);
      }
      endScroll();
    } else if(whPage=="account") {
      beginScroll(182,h-68,680);
      const bool connected=whSettings.value("connected",false);
      text(*root,left,194,connected?"Connected as "+whSettings.value("username",""):"Connect your Wallhaven account",19,ink,area);
      wallhavenInput(left,240,area,"username","Wallhaven username");
      wallhavenInput(left,318,area,"key","API key · stored in your desktop keyring");
      button(left,396,half,busy?"Connecting…":"Connect",[this]{connectWallhaven();},true);
      button(left+half+8,396,half,"Get API key…",[this]{openWallhavenLink("https://wallhaven.cc/settings/account");});
      if(connected) {
        button(left,450,half,"Use account filters",[this]{whFilters=whSettings.value("account_filters",defaultWallhavenSearch());query=whFilters.value("q","");openWallhaven("search");});
        button(left+half+8,450,half,"Disconnect",[this]{work([this]{auto config=loadWallhavenSettings();removeWallhavenApiKey(config.value("username",""),&alive);config["connected"]=false;config.erase("account_filters");saveWallhavenSettings(config);DeferredCall::callLater([this,config]{if(!alive)return;whSettings=config;whKey.clear();invalidate();});return std::string("Disconnected. Cached wallpapers and linked sources are kept.");});});
      }
      paragraph(left,520,"Your account unlocks private collections and applies your Wallhaven blacklists. Create collections and manage favourites on Wallhaven; Ballpaper reads them without changing your account.",area,13,5);
      endScroll();
    } else if(whPage=="details" && whDetailItem)renderWallhavenDetails(left,area,h);
    text(*root,left,h-38,busy?"Working…":status,12,muted,area);
  }
  void renderWallhavenLimit(float left,float area,float y) {
    const std::vector<int> limits{24,120,240,480,960,2400};const auto at=std::ranges::find(limits,whLimit);
    dropdownButton(left,y,area,{"Keep up to 24 wallpapers","Keep up to 120 wallpapers","Keep up to 240 wallpapers","Keep up to 480 wallpapers","Keep up to 960 wallpapers","Keep up to 2400 wallpapers"},at==limits.end()?1:at-limits.begin(),[this,limits](int i){whLimit=limits[i];invalidate();});
    text(*root,left,y+48,"Linked sources refresh hourly and keep a local copy for offline use.",11,muted,area);
  }
  void renderWallhavenDetails(float left,float area,float h) {
    const auto tags=whDetails.value("tags",Json::array());beginScroll(182,h-68,650+tags.size()*44);
    const auto id=whDetails.value("id",whDetailItem->metadata.value("id",""));
    const auto poster=cachePath()/"wallhaven"/(id+".jpg");
    if(fs::exists(poster))thumbnail(poster.string(),left+area-148,190,148,96,8,256,true);
    text(*root,left,196,"Wallhaven · "+id,20,ink,area-160);
    text(*root,left,232,whDetails.value("resolution","")+" · "+whDetails.value("category","")+" · "+whDetails.value("purity",""),13,muted,area-160);
    text(*root,left,260,std::to_string(whDetails.value("favorites",0))+" favourites · "+std::to_string(whDetails.value("views",0))+" views · "+std::to_string(whDetails.value("file_size",0)/1024)+" KiB",12,muted,area-160);
    const float half=(area-8)/2;
    button(left,304,half,"← Back to results",[this]{openWallhaven("results");});
    button(left+half+8,304,half,"Add to bucket…",[this]{chooseWallhavenBucket(Json::object(),whDetailItem);});
    button(left,354,half,"More like this",[this,id]{wallhavenDiscover("relevance","like:"+id);});
    button(left+half+8,354,half,"Open on Wallhaven",[this,id]{openWallhavenLink("https://wallhaven.cc/w/"+id);});
    const auto uploader=whDetails.value("uploader",Json::object()).value("username","");
    if(!uploader.empty())button(left,404,half,"Uploader: "+uploader,[this,uploader]{wallhavenDiscover("date_added","@"+uploader);});
    if(!whDetailItem->artist.empty())button(left+half+8,404,half,"Original source",[this]{openWallhavenLink(whDetailItem->artist);});
    text(*root,left,466,"Colours",14,ink,area);
    const auto colors=whDetails.value("colors",Json::array());const float size=std::min(64.F,(area-32)/std::max(1.F,static_cast<float>(colors.size())));
    for(std::size_t i=0;i<colors.size();++i) {
      const auto color=colors[i].get<std::string>();if(color.size()!=7 || color[0]!='#')continue;
      button(left+i*(size+6),496,size,color,[this,color]{whFilters["colors"]=color.substr(1);wallhavenDiscover("toplist");});
    }
    text(*root,left,558,"Tags",14,ink,area);
    for(std::size_t i=0;i<tags.size();++i)button(left,590+i*44,area,tags[i].value("name","Tag"),[this,tag=tags[i]]{wallhavenDiscover("relevance","id:"+std::to_string(tag.at("id").get<long long>()));});
    endScroll();
  }
