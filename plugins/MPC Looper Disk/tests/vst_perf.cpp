// External Linux VST2 harness. Run each binary in a fresh process with a private
// MPC_PLUGIN_FOLDER. All clocks, assertions, logs and samples live in the host.
#include "mpc_vst2_abi.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <thread>
#include <time.h>
#include <vector>

using namespace std::chrono_literals;
namespace fs=std::filesystem;
constexpr int Block=128, Rate=44100;
using Entry=AEffect*(*)(audioMasterCallback);
static void snapshot(const char* label){
    std::ifstream input("/proc/self/smaps_rollup");
    long rss=-1,anon=-1;
    for(std::string line;std::getline(input,line);){
        std::sscanf(line.c_str(),"Rss: %ld",&rss);
        std::sscanf(line.c_str(),"Anonymous: %ld",&anon);
    }
    assert(rss>=0&&anon>=0);
    auto count=[](const char* path){return long(std::distance(fs::directory_iterator(path),{}));};
    std::printf("%s rssKiB=%ld anonKiB=%ld fd=%ld tasks=%ld\n",label,rss,anon,count("/proc/self/fd"),count("/proc/self/task"));
}
struct Timing {double cpu,wall;};
static double nanos(clockid_t id){
    timespec t{};clock_gettime(id,&t);return t.tv_sec*1e9+t.tv_nsec;
}
struct Host {
    AEffect* e;
    std::array<float,Block> l{},r{},outL{},outR{};
    float* in[2]={l.data(),r.data()};
    float* out[2]={outL.data(),outR.data()};
    explicit Host(Entry entry,bool resume=true,audioMasterCallback host=nullptr):e(entry(host)){
        assert(e&&e->numParams>=118);
        dispatch(effOpen);dispatch(effSetSampleRate,0,Rate);dispatch(effSetBlockSize,Block);
        if(resume)dispatch(effMainsChanged,1);
        // A/B tasks exercise REC > PLAY explicitly, independent of the factory default.
        for(int n=0;n<4;++n)set(60+n,1);
        for(int i=0;i<Block;++i){l[i]=(i-64)/256.f;r[i]=(63-i)/512.f;}
    }
    ~Host(){dispatch(effMainsChanged,0);dispatch(effClose);}
    void dispatch(int op,long value=0,float f=0){e->dispatcher(e,op,0,value,nullptr,f);}
    void set(int i,float v){e->setParameter(e,i,v);}
    int state(int lane){return int(std::lround(12*e->getParameter(e,19+10*lane)));}
    void block(){e->processReplacing(e,in,out,Block);}
    void blocks(int n){for(int i=0;i<n;++i)block();}
    Timing timed(){
        double wall=nanos(CLOCK_MONOTONIC),cpu=nanos(CLOCK_THREAD_CPUTIME_ID);
        block();
        double cpuEnd=nanos(CLOCK_THREAD_CPUTIME_ID),wallEnd=nanos(CLOCK_MONOTONIC);
        return {(cpuEnd-cpu)/1000,(wallEnd-wall)/1000};
    }
    unsigned savedFrames(){
        void* data=nullptr;long size=e->dispatcher(e,effGetChunk,0,0,&data,0);
        const auto* start=static_cast<const unsigned char*>(data);
        const char tag[]="STTMDSK1";
        auto* p=std::search(start,start+size,tag,tag+8);
        assert(start+size-p>=52);
        unsigned frames;std::memcpy(&frames,p+48,4);return frames;
    }
};
static void memory(Entry entry){
    for(int instance=0;instance<5;++instance){
        {
            Host h(entry);h.set(2,0);h.blocks(100);
            if(!instance)snapshot("prepared");
            int cycles=instance==0?100:10;
            for(int cycle=1;cycle<=cycles;++cycle){
                int lane=(cycle-1)%4,rec=11+10*lane;
                h.set(rec,1);h.blocks(96);assert(h.state(lane)==2);
                h.set(rec,1);h.blocks(4);assert(h.state(lane)==3);
                std::this_thread::sleep_for(50ms);h.blocks(2);
                h.set(rec,1);h.blocks(4);assert(h.state(lane)==5);
                h.set(rec,1);h.blocks(106);std::this_thread::sleep_for(70ms);h.blocks(2);
                assert(h.state(lane)==3);
                h.set(rec+4,1);h.blocks(4);assert(h.state(lane)==0);
                if(!instance&&(cycle==10||cycle==50||cycle==100)){
                    std::printf("cycle %d ",cycle);snapshot("clear");
                }
            }
        }
        std::printf("instance %d ",instance+1);snapshot("closed");
    }
}
static void report(const char* label,const std::vector<Timing>& values){
    std::vector<double> cpu,wall;
    for(auto t:values){cpu.push_back(t.cpu);wall.push_back(t.wall);}
    for(auto* v:{&cpu,&wall})std::sort(v->begin(),v->end());
    size_t n=cpu.size(),p99=(n*99+99)/100-1;
    std::printf("%s blocks=%zu CPU_us p50=%.2f p99=%.2f max=%.2f wall_us p50=%.2f p99=%.2f max=%.2f\n",
        label,n,cpu[n/2],cpu[p99],cpu.back(),wall[n/2],wall[p99],wall.back());
}
static void performance(Entry entry){
    Host h(entry);h.set(1,0);h.set(2,0);h.set(18,1);h.blocks(100);
    constexpr int frames=Rate*64,blocks=frames/Block;
    static_assert(frames%Block==0);
    std::vector<Timing> seals,play;uint64_t reference=0;
    seals.reserve(5);play.reserve(5*512);
    for(int pass=0;pass<5;++pass){
        h.set(11,1);
        for(int i=0;i<blocks-1;++i){
            h.block();
            if(i%16==0)std::this_thread::sleep_for(2ms);
        }
        assert(h.state(0)==2);
        seals.push_back(h.timed());assert(h.state(0)==3);
        std::this_thread::sleep_for(100ms);
        uint64_t hash=14695981039346656037ull;
        for(int i=0;i<512;++i){
            play.push_back(h.timed());
            for(auto* channel:h.out)for(int j=0;j<Block;++j){
                uint32_t bits;std::memcpy(&bits,channel+j,4);
                hash=(hash^bits)*1099511628211ull;
            }
            if(i%8==0)std::this_thread::sleep_for(2ms);
        }
        assert(h.savedFrames()==frames);
        assert(h.e->getParameter(h.e,65)==0); // disk read misses
        if(pass)assert(hash==reference);
        reference=hash;
        h.set(15,1);h.blocks(8);assert(h.state(0)==0);
    }
    report("close 32 bars",seals);report("play",play);
    std::printf("saved_frames=%d playback_hash=%016llx\n",frames,(unsigned long long)reference);
}
// Save one real state with the old binary; replay the same chunk and disk
// sources through both binaries. Compare deterministic audio before Freeze.
static void interop(Entry entry,bool save,const char* path){
    Host h(entry);
    if(save){
        h.set(1,0);h.set(2,0);h.blocks(100);
        for(int n=0;n<2;++n){
            h.set(11+10*n,1);h.blocks(96);h.set(11+10*n,1);h.blocks(4);
            std::this_thread::sleep_for(100ms);h.blocks(2);
            assert(h.state(n)==3);
        }
        void* data=nullptr;
        long bytes=h.e->dispatcher(h.e,effGetChunk,0,0,&data,0);
        std::ofstream out(path,std::ios::binary);
        assert(bytes>0 && out.write(static_cast<const char*>(data),bytes));
        return;
    }
    std::ifstream input(path,std::ios::binary);
    std::vector<char> chunk{std::istreambuf_iterator<char>(input),{}};
    assert(!chunk.empty());
    for(int n=0;n<4;++n)h.set(60+n,0); // Restore the saved REC > PLAY over REC > DUB.
    h.e->dispatcher(h.e,effSetChunk,0,chunk.size(),chunk.data(),0);
    h.blocks(100);
    for(int n=0;n<4;++n)assert(h.e->getParameter(h.e,60+n)==1);
    assert(h.state(0)==3&&h.state(1)==3&&h.savedFrames()==96*Block);
    h.set(94,4.f/5);h.set(95,4.f/5);h.set(106,1);h.set(107,1);
    std::vector<Timing> live(32);
    uint64_t hash=14695981039346656037ull;
    for(auto& timing:live){
        timing=h.timed();
        for(auto* channel:h.out)for(int j=0;j<Block;++j){
            uint32_t bits;std::memcpy(&bits,channel+j,4);hash=(hash^bits)*1099511628211ull;
        }
    }
    std::printf("legacy recall + live reverse-half warp hash=%016llx\n",(unsigned long long)hash);
    report("live Warp transition",live);
}
// Count the actual automation calls seen by a host while audio is stopped.
static std::atomic<unsigned> parameterEvents{0},positionEvents{0};
static VstTimeInfo timeline{};
static VstIntPtr idleHost(AEffect*,VstInt32 op,VstInt32 index,VstIntPtr,void*,float){
    if(op==audioMasterVersion)return 2400;
    if(op==audioMasterGetTime)return reinterpret_cast<VstIntPtr>(&timeline);
    if(op==audioMasterAutomate){
        parameterEvents.fetch_add(1,std::memory_order_relaxed);
        if(index==20)positionEvents.fetch_add(1,std::memory_order_relaxed);
    }
    return 0;
}
static void idle(Entry entry,int observationBlocks){
    Host h(entry,true,idleHost);
    timeline.sampleRate=Rate;timeline.tempo=120;
    timeline.flags=kVstTempoValid|kVstTransportPlaying;
    h.set(1,0);h.set(2,0);h.set(18,0);h.blocks(100);
    h.set(11,1);h.blocks(100);h.set(11,1);h.blocks(2);
    assert(h.state(0)==3);
    auto run=[&](int count){
        auto start=std::chrono::steady_clock::now();
        for(int i=0;i<count;++i){
            h.block();
            if(timeline.flags&kVstTransportPlaying)timeline.samplePos+=Block;
            std::this_thread::sleep_until(start+std::chrono::nanoseconds((i+1)*1000000000LL*Block/Rate));
        }
    };
    auto observe=[&](const char* label){
        run(100);positionEvents.store(0);parameterEvents.store(0);snapshot("settled");
        run(observationBlocks);
        unsigned events=positionEvents.load();
        std::printf("%s blocks=%d position_events=%u all_events=%u\n",
                    label,observationBlocks,events,parameterEvents.load());
        snapshot("end");
        if(h.e->version>=710)assert(events==0);
    };
    h.set(13,1);observe("local STOP");assert(h.state(0)==4);
    h.set(11,1);run(100);assert(h.state(0)==3);
    timeline.flags=kVstTempoValid;observe("global STOP");assert(h.state(0)==9);
    timeline.flags|=kVstTransportPlaying;run(100);assert(h.state(0)==3);
}
// Host transport stays stopped throughout power transitions. Compare explicit
// VST suspension, silently discontinued callbacks, and a display-only pause.
static void standby(Entry entry,std::chrono::seconds suspendedFor){
    Host h(entry,true,idleHost);
    timeline={};timeline.tempo=120;timeline.sampleRate=Rate;timeline.flags=kVstTempoValid;
    auto pump=[&](int count){
        for(int i=0;i<count;++i){
            h.block();
            if(timeline.flags&kVstTransportPlaying)timeline.samplePos+=Block;
            std::this_thread::sleep_for(3ms);
        }
    };
    h.set(1,0);h.set(2,0);h.set(18,0);pump(80);
    for(bool recorded:{false,true}){
        if(recorded){
            h.set(2,0);
            timeline.flags|=kVstTransportPlaying;
            h.set(11,1);pump(120);h.set(11,1);pump(100);
            assert(h.state(0)==3&&h.savedFrames()==120*Block);
            timeline.flags=kVstTempoValid;pump(50);
        }
        std::vector<Timing> paused(2048);
        for(auto& timing:paused)timing=h.timed();
        report(recorded?"paused recorded":"paused empty",paused);
        h.set(1,1);h.block();assert(h.outL==h.l&&h.outR==h.r);h.set(1,0);
        for(int cycle=0;cycle<6;++cycle){
            int kind=cycle%3;
            const auto phase=h.e->getParameter(h.e,20);
            const int expected=recorded?9:0;
            assert(h.state(0)==expected);
            if(kind==0){h.dispatch(effStopProcess);h.dispatch(effMainsChanged,0);}
            std::this_thread::sleep_for(650ms); // Allow the last block and prior notifications to settle.
            parameterEvents.store(0);
            if(kind<2){
                h.set(2,(cycle%2)?0.f:1.f); // A changed control must wait for host processing to return.
                std::this_thread::sleep_for(200ms);
            }else pump(65);
            unsigned asleep=parameterEvents.load();
            if(h.e->version>=712)assert(asleep==0);
            parameterEvents.store(0);
            if(kind==0){
                h.dispatch(effSetSampleRate,0,Rate);h.dispatch(effSetBlockSize,Block);
                h.dispatch(effMainsChanged,1);h.dispatch(effStartProcess);
                std::this_thread::sleep_for(150ms);
            }
            unsigned beforeAudio=parameterEvents.load();
            if(h.e->version>=712)assert(beforeAudio==0);
            pump(80);
            if(kind==0&&h.e->version>=712)assert(parameterEvents.load()<20);
            assert(h.state(0)==expected&&h.e->getParameter(h.e,20)==phase);
            for(float sample:h.outL)assert(sample==0);
            if(recorded)assert(h.savedFrames()==120*Block);
            std::printf("recorded=%d scenario=%s asleep_events=%u before_audio=%u wake_total=%u\n",
                        recorded,kind==0?"suspend":kind==1?"gap":"callbacks",asleep,beforeAudio,parameterEvents.load());
        }
    }
    timeline.flags|=kVstTransportPlaying;pump(70);
    assert(h.state(0)==3&&std::any_of(h.outL.begin(),h.outL.end(),[](float v){return std::fabs(v)>.001f;}));
    uint64_t hash=14695981039346656037ull;
    for(int block=0;block<32;++block){
        h.block();
        for(auto channel:h.out)for(int i=0;i<Block;++i){
            uint32_t bits;std::memcpy(&bits,channel+i,sizeof(bits));hash=(hash^bits)*1099511628211ull;
        }
    }
    std::printf("PASS resume audio after global STOP on a bus, hash=%016llx\n",(unsigned long long)hash);
    // Let the existing idle cache expiry elapse with a real frozen disk source.
    h.set(94,4.f/5);h.set(106,1);
    auto waitFrozen=[&]{
        for(int i=0;i<2000&&h.e->getParameter(h.e,59)<1.f;++i)pump(1);
        assert(h.e->getParameter(h.e,59)==1.f);
    };
    waitFrozen();
    timeline.flags=kVstTempoValid;pump(50);
    h.dispatch(effStopProcess);h.dispatch(effMainsChanged,0);
    std::this_thread::sleep_for(suspendedFor);
    h.dispatch(effMainsChanged,1);h.dispatch(effStartProcess);pump(80);
    assert(h.state(0)==9&&h.savedFrames()==120*Block);
    timeline.flags|=kVstTransportPlaying;
    pump(100);waitFrozen();
    assert(h.state(0)==3&&std::any_of(h.outL.begin(),h.outL.end(),[](float v){return std::fabs(v)>.001f;}));
    std::printf("PASS recorded Warp/Reverse Half resumes after %lld s suspension\n",(long long)suspendedFor.count());
}
int main(int argc,char** argv){
    if(!std::getenv("MPC_PLUGIN_FOLDER")||argc<2||argc>4)return 2;
    bool stopped=argc==3&&(std::strcmp(argv[2],"idle")==0||std::strcmp(argv[2],"idle-soak")==0);
    bool longStandby=argc==3&&std::strcmp(argv[2],"standby-soak")==0;
    bool sleepTest=longStandby||(argc==3&&std::strcmp(argv[2],"standby")==0);
    if(argc==3&&!stopped&&!sleepTest)return 2;
    fs::create_directories(std::getenv("MPC_PLUGIN_FOLDER"));
    void* lib=dlopen(argv[1],RTLD_NOW);if(!lib)throw std::runtime_error(dlerror());
    auto entry=reinterpret_cast<Entry>(dlsym(lib,"VSTPluginMain"));assert(entry);
    if(sleepTest){standby(entry,longStandby?120s:4s);dlclose(lib);return 0;}
    if(stopped){
        int blocks=std::strcmp(argv[2],"idle-soak")==0?Rate*120/Block:7000;
        idle(entry,blocks);dlclose(lib);return 0;
    }
    if(argc==4){interop(entry,std::strcmp(argv[2],"save")==0,argv[3]);dlclose(lib);return 0;}
    {Host h(entry,false);auto time=h.timed();
     assert(h.outL==h.l&&h.outR==h.r);
     std::printf("cold CPU_us=%.2f wall_us=%.2f\n",time.cpu,time.wall);}
    snapshot("baseline");
    memory(entry);performance(entry);
    dlclose(lib);
}
