#include "file_chooser.h"
#include <gio/gio.h>
#include <algorithm>
#include <chrono>
#include <future>
#include <iostream>
#include <stdexcept>
#include <thread>
using namespace ballpaper;
namespace {
std::atomic_bool ready=false,running=true,folderSeen=false,multipleSeen=false,requestSeen=false;
std::atomic_uint responseCode=0;
std::atomic_bool hold=false;
std::vector<std::string> fixturePaths;
void method(GDBusConnection* bus,const gchar* sender,const gchar*,const gchar*,const gchar*,GVariant* args,GDBusMethodInvocation* call,gpointer) {
  const char *parent,*title,*token;GVariant* options;
  g_variant_get(args,"(&s&s@a{sv})",&parent,&title,&options);
  gboolean flag=false;g_variant_lookup(options,"directory","b",&flag);folderSeen=flag;
  g_variant_lookup(options,"multiple","b",&flag);multipleSeen=flag;
  g_variant_lookup(options,"handle_token","&s",&token);
  std::string peer=sender;peer.erase(0,1);std::replace(peer.begin(),peer.end(),'.','_');
  const auto path="/org/freedesktop/portal/desktop/request/"+peer+"/"+token;
  g_dbus_method_invocation_return_value(call,g_variant_new("(o)",path.c_str()));
  g_variant_unref(options);requestSeen=true;
  if(hold)return;
  GVariantBuilder result,uris;g_variant_builder_init(&result,G_VARIANT_TYPE_VARDICT);g_variant_builder_init(&uris,G_VARIANT_TYPE("as"));
  if(fixturePaths.empty()) {
    g_variant_builder_add(&uris,"s","file:///tmp/space%20name.png");
    if(multipleSeen)g_variant_builder_add(&uris,"s","file:///tmp/second.png");
  } else for(const auto& file:fixturePaths) {
    auto* uri=g_filename_to_uri(file.c_str(),nullptr,nullptr);
    g_variant_builder_add(&uris,"s",uri);g_free(uri);
  }
  g_variant_builder_add(&result,"{sv}","uris",g_variant_builder_end(&uris));
  g_dbus_connection_emit_signal(bus,sender,path.c_str(),"org.freedesktop.portal.Request","Response",g_variant_new("(ua{sv})",responseCode.load(),&result),nullptr);
}
void require(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
}
int main(int argc,char** argv) {
  const bool serve=argc>2 && std::string(argv[1])=="--serve";
  if(serve)for(int i=2;i<argc;++i)fixturePaths.emplace_back(argv[i]);
  auto* testBus=g_test_dbus_new(G_TEST_DBUS_NONE);g_test_dbus_up(testBus);
  auto server=std::async(std::launch::async,[]{
    auto* context=g_main_context_new();g_main_context_push_thread_default(context);
    auto* bus=g_bus_get_sync(G_BUS_TYPE_SESSION,nullptr,nullptr);
    auto* info=g_dbus_node_info_new_for_xml("<node><interface name='org.freedesktop.portal.FileChooser'><method name='OpenFile'><arg type='s' direction='in'/><arg type='s' direction='in'/><arg type='a{sv}' direction='in'/><arg type='o' direction='out'/></method></interface></node>",nullptr);
    static const GDBusInterfaceVTable table{method,nullptr,nullptr,{}};
    const auto registration=g_dbus_connection_register_object(bus,"/org/freedesktop/portal/desktop",info->interfaces[0],&table,nullptr,nullptr,nullptr);
    auto* result=g_dbus_connection_call_sync(bus,"org.freedesktop.DBus","/org/freedesktop/DBus","org.freedesktop.DBus","RequestName",g_variant_new("(su)","org.freedesktop.portal.Desktop",0u),nullptr,G_DBUS_CALL_FLAGS_NONE,1000,nullptr,nullptr);
    g_variant_unref(result);ready=true;
    while(running){while(g_main_context_iteration(context,false)){}std::this_thread::sleep_for(std::chrono::milliseconds(2));}
    g_dbus_connection_unregister_object(bus,registration);g_dbus_node_info_unref(info);g_object_unref(bus);
    g_main_context_pop_thread_default(context);g_main_context_unref(context);
  });
  int code=0;
  try {
    while(!ready)std::this_thread::sleep_for(std::chrono::milliseconds(2));
    if(serve) {
      // A private portal for end-to-end UI tests; stdin EOF shuts it down.
      std::cout<<g_test_dbus_get_bus_address(testBus)<<std::endl;
      std::string line;std::getline(std::cin,line);
      running=false;server.get();g_test_dbus_down(testBus);g_object_unref(testBus);return 0;
    }
    std::atomic_bool alive=true;
    auto paths=chooseFiles("Add wallpapers",false,true,"/tmp",alive);
    require(multipleSeen&&!folderSeen&&paths.size()==2&&paths[0]=="/tmp/space name.png","Multiple-file portal response or URI decoding failed");
    paths=chooseFiles("Library folder",true,false,"/tmp",alive);
    require(folderSeen&&!multipleSeen&&paths.size()==1,"Folder chooser options failed");
    paths=chooseFiles("Bucket folders",true,true,"/tmp",alive);
    require(folderSeen&&multipleSeen&&paths.size()==2,"Multiple-folder chooser options failed");
    responseCode=1;require(chooseFiles("Cancelled",false,false,"/tmp",alive).empty(),"Cancel must return no paths");
    responseCode=2;bool failed=false;try{chooseFiles("Failed",false,false,"/tmp",alive);}catch(const std::exception&){failed=true;}
    require(failed,"Portal error must be reported");
    hold=true;requestSeen=false;
    auto pending=std::async(std::launch::async,[&]{return chooseFiles("Close with app",false,false,"/tmp",alive);});
    while(!requestSeen)std::this_thread::sleep_for(std::chrono::milliseconds(2));
    alive=false;require(pending.wait_for(std::chrono::seconds(1))==std::future_status::ready,"App close blocked on file chooser");pending.get();
    std::cout<<"Native chooser: files, folders, cancellation, errors and shutdown passed\n";
  }catch(const std::exception& e){std::cerr<<e.what()<<'\n';code=1;}
  running=false;server.get();g_test_dbus_down(testBus);g_object_unref(testBus);return code;
}
