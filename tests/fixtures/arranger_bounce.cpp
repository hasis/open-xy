#include <map>
#include <vector>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include "stock.hpp"
#include "arranger_bounce.hpp"
#include "arranger_state.hpp"
#include "arranger_transport.hpp"
void host_barrier() {}
void* fake_function(opxy::u32);
unsigned char* fake_memory(opxy::u32);
namespace opxy { namespace platform {
template<class F> F* fake_stock(u32 address) { return reinterpret_cast<F*>(fake_function(address)); }
template<class T> T* fake_at(Address address) { return reinterpret_cast<T*>(fake_memory(static_cast<u32>(address))); }
u32 fake_word(u32 address) { u32 n; std::memcpy(&n, fake_memory(address),4); return n; }
u32 fake_byte(u32 address) { return *fake_memory(address); }
u32 fake_bpm() { return 1200; }
}}
#define stock fake_stock
#define at fake_at
#define word fake_word
#define byte fake_byte
#define project_bpm_x10 fake_bpm
#include <arranger_bounce.cpp>
#undef stock
#undef at
#undef word
#undef byte
#undef project_bpm_x10
using opxy::u32;
namespace {
unsigned char editor_memory[128], path_memory[64];
std::map<u32,u32> globals;
opxy::arranger::Model model;
u32 milliseconds, gen=1, starts, ends, commits, forwarded, saves, queued_frames, spinner_closes;
bool spinner_active;
bool running, destination_ok=true, destination_working, begin_ok=true, start_ok=true;
u32 destination_result=1;
// Capture doubles: Song/Linear mode, the track's engine, the timeline cursor,
// the Linear destination's verdict, and what each assignment received.
bool linear_mode=true;
u32 engine_type=2, timeline=0, destination_reason=0, assigned_track=99, assigned_frames, assign_calls;
u32 placed_lane, placed_start, placed_length, placed_frames, placements;
std::vector<u32> assign_order;
std::vector<wire::Message> sent;
void require(bool yes,const char* label) { if(!yes){std::puts(label);std::exit(1);} }
u32 clock_ms(u32,u32){return milliseconds;}
u32 generation(){return gen;}
u32 get_editor(){return 0x1000;}
void set_state(u32,u32 n){store_word(0x1034,n);}
void saved(u32,u32){++forwarded;}
u32 engine(u32){return engine_type;}
void assign_file(u32 track,u32 region,const char*){assigned_track=track;require(region==0,"sampler region 0");assign_order.push_back(1);++assign_calls;}
void assign_parameter(u32 base,u32 track,u32 index,u32 value){
    require(base==0x86bd027c&&track==assigned_track&&index==52&&value==0x3ffffff8,"stock sampler completion parameter");assign_order.push_back(2);}
void assign_range(u32 track,u32 low,u32 high,opxy::i32 a,opxy::i32 b,u32 frames,u32 zero){
    require(track==assigned_track&&low==60&&high==60&&a==-1&&b==-1&&!zero,"stock sampler region range");
    assigned_frames=frames;assign_order.push_back(3);}
void close_spinner(){require(spinner_active,"only close an owned native save indicator"); spinner_active=false; ++spinner_closes;}
void native_range(const char*,u32 begin,u32 end,opxy::i32){queued_frames=end-begin;}
void save(u32,u32 frames){
    ++saves; spinner_active=true;
    const char path[]="/fat32/samples/user/bounce.wav";
    std::memcpy(path_memory,path,sizeof(path));
    store_word(0x1018,0x2000);store_word(0x1028,sizeof(path)-1);store_word(0x102c,64);
    sdk_arranger_bounce_save_range(path,0,frames,60);
}
void receive(wire::Kind kind,u32 a=0,u32 b=0,u32 c=0,u32 session=0){
    const wire::Message message={kind,session?session:cookie,{a,b,c}};
    sdk_arranger_bounce_receive(&message);
}
void request_start(){
    const u32 before=sent.size();
    require(sdk_arranger_bounce_request(0,2,false)==0,"request accepted");
    require(sent.size()==before,"no recorder request before exclusive dispatcher acknowledgement");
    sdk_arranger_bounce_dispatch(1);sdk_arranger_bounce_poll();
    require(sent.size()==before+1&&sent.back().kind==wire::Prepare,"prepare follows isolation");
    require(!running,"transport waits remote Ready");
}
void ready_start(){
    receive(wire::Ready,64,1);
    require(!running,"receive only publishes Ready");
    sdk_arranger_bounce_dispatch(1);sdk_arranger_bounce_poll();
    require(running&&state==2,"dispatcher starts after remote ready");
}
void stop_capture(){
    receive(wire::Progress,request.frames+128,400);
    running=false;sdk_arranger_bounce_dispatch(1);sdk_arranger_bounce_poll();
    require(sent.back().kind==wire::Stop,"stop request at clip boundary");
    receive(wire::Stopped,request.frames+192,402);sdk_arranger_bounce_poll();
    require(state==3&&saving,"save follows remote stop acknowledgement");
    require(queued_frames==request.frames+128,"save range removes acknowledged stopped preroll");
}
void write_result(bool ok=true,u32 hash=0){
    const char* path=reinterpret_cast<const char*>(path_memory);
    receive(wire::WriteResult,ok?1:0,queued_frames,hash?hash:path_hash(path));
}
void complete_save(){sdk_arranger_bounce_saved(0x1000,queued_frames);write_result();sdk_arranger_bounce_poll();}
void settle(){
    sdk_arranger_bounce_poll();
    require(active&&release_sent,"remote remains owned until release reply");
    require(spinner_active == saving,"native save indicator remains until writer and destination drain");
    receive(wire::Released);sdk_arranger_bounce_poll();
    sdk_arranger_bounce_dispatch(1);sdk_arranger_bounce_poll();
    require(!active,"release and dispatcher finish settle");
    require(!spinner_active && spinner_closes == saves,"every owned native save indicator closes exactly once on success, failure and cancellation");
}
void cancel_before_ready(){
    sdk_arranger_bounce_cancel();sdk_arranger_bounce_dispatch(1);sdk_arranger_bounce_poll();
    require(sent.back().kind==wire::Stop,"cancel sends remote Stop");
    receive(wire::Ready,64,1);sdk_arranger_bounce_dispatch(1);
    require(!running,"late Ready cannot start cancelled clip");
    receive(wire::Stopped,64,1);sdk_arranger_bounce_poll();settle();
}
}
namespace {
const u32 ticks96=0x86bd0080, playing=0x860c9b39;
opxy::capture::Take take(u32 track,u32 start,u32 length,u32 source=0,opxy::i32 offset=0){
    return opxy::capture::Take{source,track,start,length,offset};}
// Prepare goes out on the first poll; Go once stock's song position is a beat
// from the start (`stock_start` in stock's 96ths), naming the frames left.
void capture_start(const opxy::capture::Take& t,u32 stock_start){
    const u32 before=sent.size(), ticks=fake_word(ticks96);
    require(sdk_capture_begin(t)==0,"capture accepted");
    require(sdk_capture_report().status==1,"capture armed");
    sdk_arranger_bounce_poll();
    require(sent.size()==before+1&&sent.back().kind==wire::Prepare&&sent.back().args[0]==request.frames&&
        sent.back().args[1]==1+t.source&&sent.back().args[2]==0,"capture prepare names frames and source");
    store_word(ticks96,stock_start-97);sdk_arranger_bounce_poll();
    require(sent.size()==before+1,"no Go before the lead");
    store_word(ticks96,stock_start-96);sdk_arranger_bounce_poll();
    require(sent.size()==before+2&&sent.back().kind==wire::Go&&sent.back().args[0]==22050,
        "Go a beat ahead names the frames to the start at 120 BPM");
    sdk_arranger_bounce_poll();require(sent.size()==before+2,"one Go");
    store_word(ticks96,ticks);
}
// The slave punches in at frame `mark`, then stops itself once the take is in.
void capture_record(u32 mark){
    receive(wire::Ready,64,1,0);sdk_arranger_bounce_poll();
    require(state==1,"rolling recorder alone is not the punch-in");
    receive(wire::Progress,mark+640,9,mark+1);sdk_arranger_bounce_poll();
    require(state==2&&sdk_capture_report().status==2,"punch-in reported as recording");
    receive(wire::Stopped,mark+request.frames+64,30,mark+1);sdk_arranger_bounce_poll();
    require(state==3&&saving,"self-stopped take saves");
}
void captures(){
    using namespace opxy::capture;
    destination_ok=true;destination_working=false;destination_result=1;
    store_word(playing,1);store_word(ticks96,100);
    // Song: the take is assigned to the chosen sampler track, as stock completes a recording.
    linear_mode=false;
    capture_start(take(3,384,384),384);
    require(request.frames==88200,"one bar at 120 BPM is 88200 frames");
    require(sdk_arranger_bounce_busy(),"a capture holds the shared session");
    require(sdk_arranger_bounce_request(0,2,false)==1&&sdk_capture_begin(take(3,384,384))==busy,"one session at a time");
    sdk_arranger_bounce_dispatch(1);require(!starts||ends,"capture never drives the arranger transport");
    capture_record(4000);
    require(queued_frames==88200,"save range is exactly the take");
    complete_save();
    require(assigned_track==3&&assigned_frames==88200&&assign_order.size()==3&&assign_order[0]==1&&
        assign_order[1]==2&&assign_order[2]==3,"stock sampler completion order on the chosen track");
    settle();require(state==4&&sdk_capture_report().status==done,"song capture completes");
    require(sdk_capture_owned(),"status belongs to the capture");
    // Song refusals change nothing.
    engine_type=3;require(sdk_capture_begin(take(3,384,384))==not_sampler&&!active,"song destination must be a sampler");
    engine_type=2;
    require(sdk_capture_begin(take(3,110,384))==late,"start under the minimum lead");
    require(sdk_capture_begin(take(3,100+480+1,384))==late,"start beyond a bar and a beat");
    store_word(playing,0);require(sdk_capture_begin(take(3,384,384))==late,"stopped transport");store_word(playing,1);
    require(sdk_capture_begin(take(8,384,384))==invalid&&sdk_capture_begin(take(3,384,48))==invalid&&
        sdk_capture_begin(take(3,384,384,2))==invalid&&sdk_capture_begin(take(3,384,384,0,3000))==invalid,"invalid takes");
    require(sdk_capture_begin(take(3,384,10*384))==invalid,"a take beyond the recorder's 20 s at 120 BPM");
    // Calibration moves the saved range; an early end keeps whole bars only.
    capture_start(take(3,384,768,1,-100),384);
    receive(wire::Ready,64,1,0);receive(wire::Progress,6000,9,5001);sdk_arranger_bounce_poll();
    sdk_capture_end(384);
    require(request.frames==88200,"early end keeps the requested part");
    sdk_arranger_bounce_poll();require(sent.back().kind==wire::Stop,"early end stops the recorder");
    receive(wire::Stopped,5000+88200+64,40,5001);sdk_arranger_bounce_poll();
    require(saving&&trim_frames==4900&&queued_frames==88200,"offset moves the punch-in");
    complete_save();settle();require(state==4,"shortened take completes");
    // Stopping before the punch-in cancels.
    capture_start(take(3,384,384),384);
    receive(wire::Ready,64,1,0);sdk_capture_end(384);sdk_arranger_bounce_poll();
    require(sent.back().kind==wire::Stop,"cancel stops the waiting recorder");
    receive(wire::Stopped,64,1,0);sdk_arranger_bounce_poll();settle();
    require(state==5&&sdk_capture_report().status==opxy::capture::cancelled,"no punch-in, no take");
    // A start this side's song position reaches without a Go is late.
    require(sdk_capture_begin(take(3,384,384))==0,"capture accepted");sdk_arranger_bounce_poll();
    store_word(ticks96,384);sdk_arranger_bounce_poll();
    require(sent.back().kind==wire::Stop,"late capture stops the recorder");
    receive(wire::Stopped,0,0);sdk_arranger_bounce_poll();settle();store_word(ticks96,100);
    require(state==6&&sdk_capture_report().failure==late,"late punch-in identified");
    // A sampler replaced during the take is not assigned.
    capture_start(take(3,384,384),384);capture_record(4000);engine_type=3;complete_save();settle();
    require(state==6&&sdk_capture_report().failure==not_sampler,"destination checked again before assignment");
    engine_type=2;
    // Linear: the take lands like a bounce, as a new source and its clip at the punch-in's bar.
    linear_mode=true;timeline=17000;store_word(ticks96,5000);
    require(sdk_capture_transport().ticks96==850,"Linear song position is the timeline's");
    destination_reason=overlap;require(sdk_capture_begin(take(5,1152,384))==overlap&&!active,"Linear overlap refused before recording");
    destination_reason=locked;require(sdk_capture_begin(take(5,1152,384))==locked,"locked destination refused");
    destination_reason=pool_full;require(sdk_capture_begin(take(5,1152,384))==pool_full,"full source pool refused");
    destination_reason=0;
    capture_start(take(5,1152,384),5302);
    capture_record(3000);complete_save();
    require(placements==1&&placed_lane==5&&placed_start==23040&&placed_length==7680&&placed_frames==88200,
        "Linear placement at the take's timeline position and length");
    require(state==7,"Linear destination job holds the session");
    sdk_arranger_bounce_poll();settle();require(state==4,"Linear capture completes");
    // A destination taken while recording fails with its reason; the file stays.
    capture_start(take(5,1152,384),5302);capture_record(3000);destination_reason=overlap;complete_save();settle();
    require(state==6&&sdk_capture_report().failure==overlap,"late overlap identified");
    destination_reason=0;
    // A bounce afterwards keeps the capture's last report.
    require(sdk_arranger_bounce_request(0,2,false)==0&&!sdk_capture_owned()&&sdk_capture_report().failure==overlap,
        "a bounce does not overwrite the capture report");
    sdk_arranger_bounce_cancel();sdk_arranger_bounce_dispatch(1);sdk_arranger_bounce_poll();
    require(!active,"bounce cancelled before isolation");
}
}
unsigned char* fake_memory(u32 address){
    require(address!=0x842e2a18&&!(address>=0x8429d5b0&&address<0x8429d5f0)&&
        address!=0x84a50b7c&&address!=0x84a50b80,"master must not inspect slave recorder memory");
    if(address>=0x1000&&address<0x1080)return editor_memory+address-0x1000;
    if(address>=0x2000&&address<0x2040)return path_memory+address-0x2000;
    return reinterpret_cast<unsigned char*>(&globals[address]);
}
void* fake_function(u32 a){
#define F(address,function) if(a==address)return reinterpret_cast<void*>(&function)
    F(0x8d5be290,clock_ms);F(0x8d584224,generation);F(0x8c0a424c,get_editor);
    F(0x8d58781c,engine);F(0x8d5895dc,assign_file);F(0x8d5acf28,assign_parameter);F(0x8d589b8c,assign_range);
    F(0x8c0a46b4,set_state);F(0x8d4d8874,native_range);F(0x8c0a4bcc,save);F(0x8c0a44f0,saved);F(0x8d54a26c,close_spinner);
#undef F
    std::printf("unexpected master stock call %x\n",a);std::exit(1);
}
void sdk_arranger_bounce_send(u32 kind,u32 session,u32 a,u32 b,u32 c){
    sent.push_back(wire::Message{static_cast<wire::Kind>(kind),session,{a,b,c}});
}
opxy::arranger::Model& sdk_arranger_model(){return model;}
bool sdk_arranger_project_edit_ready(){return true;}
bool sdk_arranger_project_linear(){return linear_mode;}
u32 sdk_arranger_playback_position(){return timeline;}
u32 sdk_capture_destination_check(u32,u32,u32){return destination_reason;}
bool sdk_capture_destination_begin(u32 lane,u32 start,u32 length,const char*,u32 frames){
    placed_lane=lane;placed_start=start;placed_length=length;placed_frames=frames;++placements;return !destination_reason;}
bool sdk_arranger_bounce_destination_ready(u32,u32,bool){return destination_ok;}
bool sdk_arranger_bounce_destination_begin(u32,u32,bool,const char*,u32){++commits;return destination_ok;}
u32 sdk_arranger_bounce_destination_status(){return destination_result;}
bool sdk_arranger_bounce_destination_busy(){return destination_working;}
void sdk_arranger_bounce_destination_cancel(){}
bool sdk_arranger_bounce_begin(u32,u32,u32){++starts;running=false;return begin_ok;}
bool sdk_arranger_bounce_start(){running=start_ok;return start_ok;}
void sdk_arranger_bounce_stop(){running=false;}
void sdk_arranger_bounce_end(){++ends;running=false;}
bool sdk_arranger_bounce_transport_running(){return running;}
int main(){
    store_word(0x840a0524,0x8888);store_word(0x84039384,3);store_word(0x84039394,1234);require(model.insertAt(0,{0,0,0,1920,0,1920}),"clip");
    require(model.setMuted(0,true),"mute source instance");
    require(sdk_arranger_bounce_request(0,2,false)==5 && sdk_arranger_bounce_request(0,3,true)==5,
        "muted sampler and drum requests rejected even with replacement");
    require(model.clip(0)->muted && !active && sent.empty() && !starts && !commits,
        "muted refusal preserves state and never starts capture or destination work");
    require(model.setMuted(0,false),"unmute source instance");
    globals[0x860c6adc+0x305f]=1;
    require(sdk_arranger_bounce_request(0,2,false)==1,"reject native REC armed");globals[0x860c6adc+0x305f]=0;
    request_start();const u32 first_cookie=cookie;
    receive(wire::Ready,999,999,0,cookie+1);require(!ready,"wrong cookie Ready ignored");
    require(sdk_arranger_bounce_request(0,2,false)==1,"exclusive request");
    ready_start();stop_capture();
    sdk_arranger_bounce_saved(0x1000,queued_frames);sdk_arranger_bounce_poll();
    require(active&&state==3&&!commits,"native completion alone cannot prove writer success");
    write_result();sdk_arranger_bounce_poll();require(state==7&&commits==1,"two completions allow assignment");
    store_word(0x84039384,2);store_word(0x84039394,99999);
    settle();require(state==4&&ends==1,"success completes after both releases");
    require(fake_word(0x84039384)==3&&fake_word(0x84039394)==1234,"native mirror restored only after remote release");
    require(model.clip(0)&&model.clip(0)->length==1920,"source preserved");
    request_start();require(cookie!=first_cookie,"new session cookie");
    receive(wire::Stopped,999,99,0,first_cookie);receive(wire::Released,0,0,0,first_cookie);
    require(!stop_ack&&!released,"stale stop/release ignored");cancel_before_ready();require(state==5,"cancel before Ready");
    request_start();milliseconds+=3001;sdk_arranger_bounce_poll();sdk_arranger_bounce_dispatch(1);
    require(stop_sent&&!stop_ack&&active,"arming timeout drains remote start and stop");
    ArrangerBounceDiagnostic diagnostic{};sdk_arranger_bounce_diagnostic(&diagnostic);
    require(diagnostic.timeout_flags&0x80000000u,"timeout diagnostic latched");
    receive(wire::Stopped,0,0);sdk_arranger_bounce_poll();settle();require(state==6,"timeout fails after ack");
    request_start();ready_start();stop_capture();write_result(false);
    sdk_arranger_bounce_poll();require(state==3,"writer result alone cannot bypass native completion");
    sdk_arranger_bounce_saved(0x1000,queued_frames);sdk_arranger_bounce_poll();settle();
    require(state==6&&commits==1,"writer failure never assigns");
    require(sdk_arranger_bounce_failure()==3,"writer failure identified");
    request_start();ready_start();stop_capture();write_result(true,123);
    sdk_arranger_bounce_saved(0x1000,queued_frames);sdk_arranger_bounce_poll();settle();
    require(state==6&&commits==1,"foreign file fingerprint never assigns");
    require(sdk_arranger_bounce_failure()==4,"saved file mismatch identified");
    request_start();ready_start();
    running=false;sdk_arranger_bounce_dispatch(1);sdk_arranger_bounce_poll();
    receive(wire::Stopped,trim_frames+request.frames-1,400);sdk_arranger_bounce_poll();settle();
    require(state==6&&sdk_arranger_bounce_failure()==2,"short capture remains rejected and is identified");
    request_start();ready_start();stop_capture();destination_ok=false;complete_save();settle();
    require(state==6&&sdk_arranger_bounce_failure()==5,"destination rejection identified");
    destination_ok=true;
    request_start();ready_start();stop_capture();++gen;
    complete_save();settle();require(state==5&&commits==2,"project swap prevents assignment");
    request_start();receive(wire::Error,1);receive(wire::Released);
    sdk_arranger_bounce_dispatch(1);sdk_arranger_bounce_poll();receive(wire::Stopped);
    sdk_arranger_bounce_poll();settle();require(state==6,"rejected Prepare settles");
    request_start();ready_start();stop_capture();destination_working=true;destination_result=0;
    complete_save();require(state==7,"async destination holds session");
    sdk_arranger_bounce_cancel();sdk_arranger_bounce_poll();require(!release_sent,"pending destination blocks remote release");
    destination_working=false;sdk_arranger_bounce_poll();settle();require(state==5,"destination cancel settles");
    destination_result=1;
    const u32 before=sent.size();require(sdk_arranger_bounce_request(0,2,false)==0,"early cancel request");
    sdk_arranger_bounce_cancel();sdk_arranger_bounce_dispatch(1);sdk_arranger_bounce_poll();
    require(!active&&state==5&&sent.size()==before,"cancel before isolation never contacts remote");
    begin_ok=false;require(sdk_arranger_bounce_request(0,2,false)==0,"failed begin request");
    sdk_arranger_bounce_dispatch(1);sdk_arranger_bounce_poll();require(!active&&state==6,"failed exclusive begin settles locally");begin_ok=true;
    request_start();ready_start();stop_capture();sdk_arranger_bounce_cancel();sdk_arranger_bounce_poll();
    require(active&&release_sent,"cancel while writing requests remote drain");
    sdk_arranger_bounce_dispatch(1);sdk_arranger_bounce_poll();
    require(active&&!finish_requested,"master stays exclusive until remote writer drains");
    settle();require(state==5,"cancel waits remote release acknowledgement");
    request_start();ready_start();stop_capture();
    sdk_arranger_bounce_saved(0x1000,queued_frames-1);write_result();sdk_arranger_bounce_poll();settle();
    require(state==6,"mismatched native completion fails instead of hanging");
    request_start();receive(wire::Ready,63,1);sdk_arranger_bounce_dispatch(1);sdk_arranger_bounce_poll();
    receive(wire::Stopped,0,0);sdk_arranger_bounce_poll();settle();require(state==6,"invalid Ready rejected");
    request_start();receive(wire::Ready,64,1);milliseconds+=3001;sdk_arranger_bounce_poll();
    sdk_arranger_bounce_dispatch(1);receive(wire::Stopped,64,1);sdk_arranger_bounce_poll();settle();
    require(state==6,"Ready without dispatcher start still times out");
    request_start();ready_start();receive(wire::Progress,128,2);receive(wire::Progress,64,1);
    sdk_arranger_bounce_dispatch(1);sdk_arranger_bounce_poll();receive(wire::Stopped,128,2);
    sdk_arranger_bounce_poll();settle();require(state==6,"regressing Progress rejected");
    request_start();ready_start();stop_capture();receive(wire::Error,1);
    sdk_arranger_bounce_poll();settle();require(state==6,"save Error without native completion releases after remote drain");
    sdk_arranger_bounce_saved(0x1000,12);require(forwarded==1,"ordinary completion forwards");
    diagnostic_polls=65535;count(diagnostic_polls);require(diagnostic_polls==65535,"counter saturation");
    for(u32 tempo=200;tempo<=3000;tempo+=37)for(u32 ticks=0;ticks<260000;ticks+=191){
        const __UINT64_TYPE__ numerator=static_cast<__UINT64_TYPE__>(ticks)*26460000u;
        const u32 divisor=tempo*1920u;const __UINT64_TYPE__ exact=(numerator+divisor-1)/divisor;
        const u32 expected=exact>6000&&exact<=882000-4096?static_cast<u32>(exact):0;
        require(duration_frames(ticks,tempo)==expected,"exact rounded frame duration");
    }
    require(!duration_frames(0xffffffffu,200)&&!duration_frames(7680,0),"duration overflow rejected");
    captures();
    return 0;
}
