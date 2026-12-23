#include "desktop_capture.h"
#include "screencopy-server.h"
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <thread>
#include <poll.h>
#include <unistd.h>
#include <wayland-client-core.h>
#include <wayland-server.h>
using namespace ballpaper;
using namespace std::chrono_literals;
void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
struct Server {
  wl_display* display=wl_display_create();
  std::atomic_bool running=true;
  std::atomic_int mode=0,copies=0;
  std::thread thread;
  std::string directory;
  static void destroy(wl_client*,wl_resource* resource){wl_resource_destroy(resource);}
  static void capture(wl_client* client,wl_resource* manager,std::uint32_t id,int cursor,wl_resource*) {
    auto& self=*static_cast<Server*>(wl_resource_get_user_data(manager));
    auto* frame=wl_resource_create(client,&zwlr_screencopy_frame_v1_interface,1,id);
    static const struct zwlr_screencopy_frame_v1_interface impl{
      .copy=[](wl_client*,wl_resource* resource,wl_resource* buffer){
        auto& server=*static_cast<Server*>(wl_resource_get_user_data(resource));++server.copies;
        auto* shm=wl_shm_buffer_get(buffer);
        if(!shm){zwlr_screencopy_frame_v1_send_failed(resource);return;}
        wl_shm_buffer_begin_access(shm);
        const auto stride=static_cast<std::size_t>(wl_shm_buffer_get_stride(shm));
        std::memset(wl_shm_buffer_get_data(shm),123,stride*wl_shm_buffer_get_height(shm));
        wl_shm_buffer_end_access(shm);
        zwlr_screencopy_frame_v1_send_flags(resource,ZWLR_SCREENCOPY_FRAME_V1_FLAGS_Y_INVERT);
        zwlr_screencopy_frame_v1_send_ready(resource,0,0,0);
      },.destroy=destroy,
    };
    wl_resource_set_implementation(frame,&impl,&self,nullptr);
    if(cursor || self.mode==1)zwlr_screencopy_frame_v1_send_failed(frame);
    else if(self.mode==2)return; // stalled compositor: cancellation must destroy the request
    else if(self.mode==3)zwlr_screencopy_frame_v1_send_buffer(frame,WL_SHM_FORMAT_RGB565,8,4,16);
    else if(self.mode==4)zwlr_screencopy_frame_v1_send_buffer(frame,WL_SHM_FORMAT_XRGB8888,0xffffffff,4,32);
    else zwlr_screencopy_frame_v1_send_buffer(frame,WL_SHM_FORMAT_XRGB8888,8,4,40); // padded rows
  }
  explicit Server(bool offer=true) {
    char path[]="/tmp/ballpaper-capture-test-XXXXXX";
    require(mkdtemp(path)!=nullptr,"No temporary runtime");directory=path;
    setenv("XDG_RUNTIME_DIR",path,1);unsetenv("WAYLAND_SOCKET");
    const auto* socket=wl_display_add_socket_auto(display);require(socket,"No server socket");setenv("WAYLAND_DISPLAY",socket,1);
    require(wl_display_init_shm(display)==0,"No SHM server");
    wl_global_create(display,&wl_output_interface,4,this,[](wl_client* client,void*,std::uint32_t version,std::uint32_t id){
      auto* output=wl_resource_create(client,&wl_output_interface,version,id);
      static const struct wl_output_interface impl{.release=destroy};
      wl_resource_set_implementation(output,&impl,nullptr,nullptr);
      wl_output_send_geometry(output,0,0,100,100,0,"test","test",0);
      wl_output_send_mode(output,WL_OUTPUT_MODE_CURRENT,8,4,60000);
      wl_output_send_scale(output,1);wl_output_send_name(output,"TEST-1");wl_output_send_description(output,"Test output");wl_output_send_done(output);
    });
    if(offer)wl_global_create(display,&zwlr_screencopy_manager_v1_interface,1,this,[](wl_client* client,void* data,std::uint32_t,std::uint32_t id){
      auto* manager=wl_resource_create(client,&zwlr_screencopy_manager_v1_interface,1,id);
      static const struct zwlr_screencopy_manager_v1_interface impl{.capture_output=capture,.destroy=destroy};
      wl_resource_set_implementation(manager,&impl,data,nullptr);
    });
    thread=std::thread([this]{while(running){wl_event_loop_dispatch(wl_display_get_event_loop(display),5);wl_display_flush_clients(display);}});
  }
  ~Server(){running=false;thread.join();wl_display_destroy_clients(display);wl_display_destroy(display);std::filesystem::remove_all(directory);}
};
void pump(WaylandConnection& connection,DesktopCapture& capture) {
  auto* display=connection.display();const auto deadline=std::chrono::steady_clock::now()+100ms;
  while(capture.pending() && std::chrono::steady_clock::now()<deadline) {
    require(wl_display_dispatch_pending(display)>=0,"Wayland dispatch failed");
    wl_display_flush(display);
    pollfd fd{wl_display_get_fd(display),POLLIN,0};
    if(poll(&fd,1,5)>0)require(wl_display_dispatch(display)>=0,"Wayland connection lost");
  }
}
int main() {
  try {
    for(bool offer:{false,true}) {
      Server server(offer);WaylandConnection connection;
      auto& capture=connection.extension<DesktopCapture>();require(connection.connect(),"No test connection");
      if(!offer){capture.start("TEST-1");require(!capture.pending() && !capture.take("TEST-1"),"Unavailable capture did not fail cleanly");continue;}
      for(int mode=0;mode<5;++mode) {
        server.mode=mode;const int previous=server.copies;
        capture.start("TEST-1");pump(connection,capture);
        if(mode==2){require(capture.pending(),"Stalled request unexpectedly finished");capture.cancel();}
        require(!capture.pending(),"Capture did not settle");const auto image=capture.take("TEST-1");
        if(mode==0)require(image && image->width==8 && image->height==4 && image->yInvert && image->bgra
          && image->pixels.size()==128 && image->pixels.front()==123 && image->pixels.back()==123,"SHM copy or padded rows wrong");
        else require(!image && server.copies==previous,"Failed, stalled or invalid capture copied a buffer");
        require(wl_display_roundtrip(connection.display())>=0,"Capture fallback broke the application's connection");
      }
    }
    std::cout<<"Capture success, padded SHM, unsupported protocol/format, malformed size, failure and cancellation passed\n";
    return 0;
  }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
