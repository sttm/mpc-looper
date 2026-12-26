// stereo input -> four independent loops + optional dry monitor -> stereo sum.
// Disk/state work never runs in process(). Host notifications use a 20 Hz worker.
#include "mpc_plugin.h"
#include "DiskFiles.h"
#include "HostTimeline.h"
#include "QActive.h"
#include <thread>
#include <mutex>
#include <chrono>
#include <cstdio>
#include <memory>
#include <unordered_map>
#include <unistd.h>

namespace {
enum { Reserved,Monitor,Quantize,Metronome,AllPlay,AllStop,ExportAll,SaveSession,RestoreSession,Tempo,FileStatus,FirstSlot };
enum { REC,DUB,STOP,UNDO,CLEAR,EXPORT,LEVEL,LENGTH,STATUS,PROGRESS,Stride };
constexpr int ix(int bank,int field){return FirstSlot+bank*Stride+field;}
constexpr unsigned ExportBits=15,SaveBit=16,RestoreBit=32;
std::mutex ownerMutex;std::unordered_map<std::string,const void*> sessionOwners;
constexpr int SelectedLoop=FirstSlot+4*Stride,RecordSelected=SelectedLoop+1,SelectedLevel=SelectedLoop+2,NextLoop=SelectedLoop+3;
constexpr int LoopMode=NextLoop+1,SyncTempo=LoopMode+1,Warp=LoopMode+2,ExportMode=LoopMode+3,WarpState=LoopMode+4,RecAction=LoopMode+5,DiskState=RecAction+4,DiskMisses=DiskState+1,DiskErrors=DiskState+2,DiskLock=DiskState+3,DiskCache=DiskState+4;
constexpr int GroupFirst=DiskCache+1,GroupPlay=GroupFirst+4,GroupStop=GroupPlay+1,RestartLoops=GroupStop+1;
constexpr int LoopSyncFirst=RestartLoops+1,PlayModeFirst=LoopSyncFirst+4,ResumeMode=PlayModeFirst+4,StopModeFirst=ResumeMode+1;
constexpr int FaderMax=StopModeFirst+4,UiLevelFirst=FaderMax+1,FxFirst=UiLevelFirst+4,FxLockFirst=FxFirst+4;
constexpr int SlotSyncFirst=FxLockFirst+4,SlotWarpFirst=SlotSyncFirst+4,SlotQuantFirst=SlotWarpFirst+4;
constexpr int StartRecordFirst=SlotQuantFirst+8; // Four quantize and four drawer parameters precede Q4.
enum { UndoSelected=StartRecordFirst+4, ClearSelected, StopSelected, QFollow, ScreenLabel, ScreenControl, TempoModeFirst };
constexpr int ParameterCount=TempoModeFirst+4;
constexpr unsigned StartRecordBit=1u<<6; // Per-slot action mailbox, separate from REC/PLAY.
std::string newId(){static std::atomic<unsigned> sequence{0};char id[33];
    auto stamp=std::chrono::system_clock::now().time_since_epoch().count();
    std::snprintf(id,sizeof id,"%016llx%016llx",(unsigned long long)stamp,((unsigned long long)getpid()<<32)|sequence.fetch_add(1));return id;}
}
class MPCLooper final : public mpc::Plugin {
    std::atomic<loop4::Engine*> active_{nullptr},pending_{nullptr},retired_{nullptr};
    std::atomic<unsigned> readers_{0},rate_{44100},jobs_{0},asyncRate_{0};
    std::atomic<unsigned> audioBlocks_{0}; // Zero after an explicit host stop.
    std::atomic<bool> tempoEditEnded_{false};
    std::array<std::atomic<unsigned>,4> actions_{};
    QActive screen_;
    std::atomic<int> pendingFaderSelection_{-1};
    static inline thread_local bool syncing_=false;
    std::atomic<unsigned> groupActions_{0};
    std::array<std::atomic<unsigned>,(ParameterCount+31)/32> notify_{};
    std::atomic_flag swapping_=ATOMIC_FLAG_INIT;
    std::mutex prepareMutex_,messageMutex_;
    std::string message_="Ready / export to Content/Exports";
    std::string root_,instanceId_=newId();
    std::thread worker_,freezeWorker_;std::atomic<bool> running_{true};
    double beat_=0;HostTimeline timeline_;
    std::array<float,4> cachedGainDb_{{-1000,-1000,-1000,-1000}},cachedLinearGain_{{1,1,1,1}};
    unsigned exportSequence_=0,lastDiskMisses_=0;int statusHold_=0,diskMissHold_=0;
    struct Reader {
        MPCLooper& p;loop4::Engine* engine;
        explicit Reader(MPCLooper& owner):p(owner){p.readers_.fetch_add(1);engine=p.active_.load();}
        ~Reader(){p.readers_.fetch_sub(1);}
    };
    static mpc::PluginInfo identity(){mpc::PluginInfo i;i.name="MPC Looper";i.vendor="sttm";i.version=718;i.uniqueId=MPC_FOURCC('S','n','Y','q');i.isInstrument=false;i.numInputs=2;i.numOutputs=2;return i;}
    float faderCeiling()const{return getInt(FaderMax)?6.f:0.f;}
    // Called with syncing_ set. Keep the hardware choice in step with
    // individual toggle edits and projects saved before the mode existed.
    void syncModeUi(int n){
        const int mode=!getBool(SlotSyncFirst+n)?0:getBool(SlotWarpFirst+n)?2:1;
        if(getInt(TempoModeFirst+n)!=mode){
            set(TempoModeFirst+n,float(mode));
            mark(TempoModeFirst+n);
        }
    }
    void syncFaderUi(int n){
        bool previous=syncing_;syncing_=true;
        float value=(std::clamp(get(ix(n,LEVEL)),-60.f,faderCeiling())+60)/(60+faderCeiling());
        if(std::fabs(getNormalised(UiLevelFirst+n)-value)>1e-7f){setNormalised(UiLevelFirst+n,value);mark(UiLevelFirst+n);}
        syncing_=previous;
    }
    void selectFromFader(int n){
        bool previous=syncing_;syncing_=true;
        set(SelectedLoop,float(n));set(SelectedLevel,std::min(get(ix(n,LEVEL)),faderCeiling()));
        syncing_=previous;mark(SelectedLoop);mark(SelectedLevel);
    }
    void flushFaderSelection(){int n=pendingFaderSelection_.exchange(-1);if(n>=0&&n<4)selectFromFader(n);}
    // Telemetry is polled by the UI worker. Avoid rewriting an unchanged
    // normalized value and re-entering parameterChanged on every audio block.
    void telemetry(int index,float value){
        float normalized=param(index).toNormalised(value);
        if(getNormalised(index)!=normalized)setNormalised(index,normalized);
    }
    void mark(int i){notify_[size_t(i)/32].fetch_or(1u<<(i%32));}
    void message(const std::string& text){{std::lock_guard<std::mutex> lock(messageMutex_);message_=text;}set(FileStatus,1-get(FileStatus));mark(FileStatus);}
    void adopt(loop4::Engine& engine){std::lock_guard<std::mutex> lock(ownerMutex);
        auto found=sessionOwners.find(engine.sessionId);
        if(found!=sessionOwners.end()&&found->second!=this){engine.sessionId=instanceId_;return;}
        sessionOwners.erase(instanceId_);instanceId_=engine.sessionId;sessionOwners[instanceId_]=this;
    }
    void queueEngine(loop4::Engine* engine){delete pending_.exchange(engine);}
    void files(unsigned jobs){
        try {Reader reader(*this);auto* e=reader.engine;if(!e)throw std::runtime_error("Start audio first");
            if(jobs&RestoreBit){std::lock_guard<std::mutex> lock(prepareMutex_);auto path=std::filesystem::path(root_)/"Content/Sessions"/e->sessionId/"SessionDisk.loop4";if(!std::filesystem::exists(path))path=path.parent_path()/"Session.loop4";loop4::BackupInput backup(path);
                auto header=backup.read(0,12);
                bool oldLengthSchema=std::memcmp(header,"STLPSAV1",8)==0;
                if(!oldLengthSchema&&std::memcmp(header,"STLPSAV2",8)!=0)throw std::runtime_error("Invalid backup");
                unsigned stored=loop4::u32(header+8);if(stored<55||stored>unsigned(numParams())||backup.size()<12+size_t(stored)*4)throw std::runtime_error("Invalid backup settings");
                size_t offset=12+size_t(stored)*4;
                auto settings=backup.read(12,stored*4);
                std::vector<uint8_t> bytes(settings,settings+stored*4);
                for(unsigned i=0;i<stored;++i){float value=loop4::f32(bytes.data()+size_t(i)*4);if(!std::isfinite(value)||value<0||value>1)throw std::runtime_error("Invalid setting");}
                auto read=[&](size_t pos,size_t length){return backup.read(offset+pos,length);};
                auto restored=std::unique_ptr<loop4::Engine>(loop4::decodeDiskSource(read,backup.size()-offset,rate_.load(),4,std::filesystem::path(root_)/"Content"));
                if(stored<=unsigned(FxFirst))for(int n=0;n<4;++n)set(FxFirst+n,0);
                if(stored<=unsigned(Warp)){set(SyncTempo,0);set(Warp,0);set(ExportMode,1);}
                setNormalised(FaderMax,stored>unsigned(FaderMax)?loop4::f32(bytes.data()+size_t(FaderMax)*4):0.f);
                for(int i=0;i<int(stored);++i)if((i>=SlotSyncFirst&&i<SlotQuantFirst+4)||(i>=FxFirst&&i<FxFirst+4)||(i>=LoopSyncFirst&&i<StopModeFirst+4)||(i>=GroupFirst&&i<GroupFirst+4)||i==Monitor||i==Quantize||i==Metronome||i==SelectedLoop||i==SelectedLevel||i==SyncTempo||i==Warp||i==ExportMode||(i>=RecAction&&i<RecAction+4)||(i>=FirstSlot&&i<SelectedLoop&&((i-FirstSlot)%Stride==LEVEL||(i-FirstSlot)%Stride==LENGTH))){
                    float value=loop4::f32(bytes.data()+size_t(i)*4);
                    if(oldLengthSchema&&i>=FirstSlot&&i<SelectedLoop&&(i-FirstSlot)%Stride==LENGTH)set(i,std::round(value*4));
                    else setNormalised(i,value);
                }
                adopt(*restored);queueEngine(restored.release());message("Backup queued / audio restored next block");return;}
            if(e->editInProgress.load(std::memory_order_acquire))throw std::runtime_error("Finish REC/DUB and wait for disk commit");
            if(jobs&SaveBit){std::vector<uint8_t> data{'S','T','L','P','S','A','V','2'};loop4::put32(data,unsigned(numParams()));
                for(int i=0;i<numParams();++i)loop4::putFloat(data,getNormalised(i));
                loop4::encodeDisk(e,data,"Sessions/"+e->sessionId+"/Collected/"+loopdisk::token());loop4::writeAtomic(std::filesystem::path(root_)/"Content/Sessions"/e->sessionId/"SessionDisk.loop4",data);message("Session collected; save MPC project to retain collected references");}
            unsigned mask=jobs&ExportBits;if(!mask)return;
            std::array<loop4::Pin,4> pins;unsigned count=0;
            for(int n=0;n<4;++n)if(mask&(1u<<n)){pins[n]=e->pin(n);if(pins[n])++count;}
            if(!count)throw std::runtime_error("No recorded loops to export");
            auto stamp=std::chrono::system_clock::now().time_since_epoch().count();
            auto folder=std::filesystem::path(root_)/"Content/Exports"/(e->sessionId.substr(0,8)+"-"+std::to_string(stamp)+"-"+std::to_string(++exportSequence_));
            std::string manifest="MPC Looper WAV export\nOne original cycle per file. Position starts at the loop downbeat; different loop lengths are preserved.\n";
            bool current=getInt(ExportMode)==1;std::array<bool,4> synced{},warped{};for(int n=0;n<4;++n){synced[n]=getBool(SlotSyncFirst+n);warped[n]=current&&synced[n]&&getBool(SlotWarpFirst+n);}std::array<int,4> modes{};for(int n=0;n<4;++n)modes[n]=getInt(FxFirst+n);double targetBpm=std::clamp(double(get(Tempo)),20.,400.);
            manifest+=current?"Current playback / per-loop Sync and Warp\n":"Original capture tempo\n";
            for(int n=0;n<4;++n)if(pins[n]){auto& b=*pins[n].buffer;int mode=current?modes[n]:0;double bpm=current?(synced[n]?targetBpm:b.bpm)*loop4::Engine::fxSpeed(mode):b.bpm;unsigned frames=current?loop4::tempoFrames(b,bpm):b.length;
                char file[100];std::snprintf(file,sizeof file,"Loop-%d_%.2fbpm_%uframes.wav",n+1,bpm,frames);
                if(b.disk)loop4::wavDisk(folder/file,b,e->rate,bpm,warped[n],mode>=3,&running_);else if(current)loop4::wavTempo(folder/file,b,e->rate,bpm,warped[n],mode>=3);else loop4::wav(folder/file,b,e->rate);
                manifest+=std::string(file)+" / mode "+std::to_string(mode)+"\n";}
            loop4::writeAtomic(folder/"LOOPS.txt",std::vector<uint8_t>(manifest.begin(),manifest.end()));
            message("WAV "+std::to_string(count)+": Content/Exports/"+folder.filename().string());
        }catch(const std::exception& ex){message(std::string("File: ")+ex.what());}
    }
    void workFreeze(){
        // Nice is per-thread on Linux. Keep offline render behind the audio
        // host and the normal source disk worker.
        (void)::nice(10);
        loopdisk::BlockActivity activity;
        while(running_.load()){
            {
                Reader reader(*this);
                if(auto* engine=reader.engine;engine&&engine->diskStore()){
                    for(int n=0;n<4;++n)delete engine->slots[n].freeze.retired.exchange(nullptr);
                    for(int n=0;n<4;++n){
                        auto& lane=engine->slots[n].freeze;
                        if(lane.pending.load())continue;
                        int mode=getInt(FxFirst+n);
                        double hostTempo=std::clamp(double(get(Tempo)),20.,400.);
                        auto enabled=[&]{return running_.load()&&activity.recent(audioBlocks_.load(std::memory_order_relaxed))&&rate_.load()==engine->rate&&active_.load()==engine&&
                            !pending_.load()&&lane.wanted.load()&&getBool(SlotSyncFirst+n)&&
                            getBool(SlotWarpFirst+n);};
                        if(enabled())lane.idleSince={};
                        else {
                            if(lane.requestedSource){
                                bool paused=getBool(SlotWarpFirst+n)&&getBool(SlotSyncFirst+n)&&
                                    engine->slots[n].audible.load()>=0&&mode==lane.requestedMode;
                                if(paused){
                                    auto now=std::chrono::steady_clock::now();
                                    if(lane.idleSince==decltype(now){})lane.idleSince=now;
                                    if(now-lane.idleSince<std::chrono::seconds(3))continue;
                                }
                                lane.drop.store(true);lane.requestedSource=nullptr;
                            }
                            continue;
                        }
                        auto pin=engine->pin(n);
                        if(!pin||!pin.buffer->disk)continue;
                        auto& source=*pin.buffer;
                        unsigned generation=source.disk->generation.load();
                        double ratio=hostTempo/source.bpm*loop4::Engine::fxSpeed(mode);
                        if(std::fabs(ratio-1)<1e-8)continue;
                        if(lane.requestedSource==&source&&lane.requestedGeneration==generation&&
                           lane.requestedMode==mode&&lane.requestedRatio==ratio)continue;
                        int sourceIndex=int(&source-engine->slots[n].data.data());
                        auto cancelled=[&]{return !enabled()||getInt(FxFirst+n)!=mode||
                             get(Tempo)!=float(hostTempo)||engine->slots[n].audible.load()!=sourceIndex;};
                        // Debounce knob changes so intermediate values do not generate files.
                        std::this_thread::sleep_for(std::chrono::milliseconds(110));
                        if(cancelled())continue;
                        lane.requestedSource=&source;lane.requestedGeneration=generation;
                        lane.requestedMode=mode;lane.requestedRatio=ratio;
                        try{
                            auto cache=loop4::freezeDisk(*engine,source,ratio,mode,generation,cancelled);
                            if(cache&&!cancelled()){
                                lane.drop.store(false);
                                lane.pending.store(cache.release(),std::memory_order_release);
                            }
                        }catch(const std::exception&){}
                        if(cancelled())lane.requestedSource=nullptr;
                        break;
                    }
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(80));
        }
    }
    void work(){std::vector<float> previous(size_t(numParams()),-1);
        const std::string logPath=root_+"/Content/QActive-"+instanceId_+".log";
        unsigned lastNotifiedBlock=0;
        while(running_.load()){
            if(getBool(QFollow)){
                const int request=screen_.tick(logPath);
                if(request<0){
                    set(QFollow,0);mark(QFollow);
                    screen_.leave();
                }else if(request>0){
                    set(ScreenLabel,1-get(ScreenLabel));
                    set(ScreenControl,1-get(ScreenControl));
                }
            }else screen_.leave();
            if(unsigned requested=asyncRate_.exchange(0)){
                std::lock_guard<std::mutex> lock(prepareMutex_);
                if(rate_.load()==requested){
                    try{prepareEngine(requested);}
                    catch(const std::exception& ex){message(std::string("Prepare: ")+ex.what());}
                }
            }
            // Keep the retirement slot occupied until pre-swap readers are done.
            // New readers can only acquire active_, and the audio thread never waits.
            if(retired_.load() && readers_.load()==0)delete retired_.exchange(nullptr);
            unsigned job=jobs_.exchange(0);
            if(job&63u)files(job&63u);
            {Reader reader(*this);if(reader.engine&&reader.engine->takeMemoryIssue())message("RAM limit / buffering: shorten loop; completed source kept");}
            if(tempoEditEnded_.exchange(false))message("Tempo/mode changed: unfinished edit ended");
            const unsigned block=audioBlocks_.load(std::memory_order_acquire);
            if(block!=0&&block!=lastNotifiedBlock&&active_.load()){
                // Coalesce changes across standby. Keep undelivered forced updates
                // if the host suspends part-way through a bank of notifications.
                for(size_t bank=0;bank<notify_.size();++bank){
                    unsigned forced=notify_[bank].exchange(0);
                    const int end=std::min(numParams(),int((bank+1)*32));
                    for(int i=int(bank*32);i<end;++i){
                        const unsigned bit=1u<<(i%32);
                        float value=getNormalised(i);
                        if(value!=previous[size_t(i)]||(forced&bit)){
                            if(!audioBlocks_.load(std::memory_order_acquire)||!running_.load())break;
                            previous[size_t(i)]=value;
                            notifyHostParameterChanged(i);
                        }
                        forced&=~bit;
                    }
                    if(forced)notify_[bank].fetch_or(forced);
                }
            }
            lastNotifiedBlock=block;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    }
public:
    MPCLooper():mpc::Plugin(identity()){
        auto reserved=mpc::floatParam("reserved","Host",0,1,0);reserved.automatable=false;addParam(reserved);
        addParam(mpc::boolParam("monitor","Monitor",true));
        addParam(mpc::choiceParam("quantize","Quantize",{"Off","Beat","Bar"},2));
        auto legacyMetro=mpc::boolParam("metronome","Legacy (off)",false);legacyMetro.automatable=false;addParam(legacyMetro);
        for(const auto& p:std::array<std::pair<const char*,const char*>,5>{{{"all_play","All Play"},{"all_stop","All Stop"},{"export_all","Export All"},{"save_session","Save Session"},{"restore_session","Load Backup"}}})addParam(mpc::boolParam(p.first,p.second,false));
        auto tempo=mpc::floatParam("tempo","Info: Host BPM",20,400,120,"BPM",1);tempo.automatable=false;addParam(tempo);
        auto status=mpc::floatParam("file_status","Info: File Status",0,1,0);status.automatable=false;addParam(status);
        for(int n=0;n<4;++n){std::string prefix="loop"+std::to_string(n+1)+"_",label="L"+std::to_string(n+1)+" ";
            const char* ids[]={"rec","dub","stop","undo","clear","export"};const char* names[]={"Rec/Play","Overdub","Stop","Undo/Redo","Clear","Export WAV"};
            for(int k=0;k<6;++k)addParam(mpc::boolParam((prefix+ids[k]).c_str(),(label+names[k]).c_str(),false));
            addParam(mpc::floatParam((prefix+"level").c_str(),(label+"Level").c_str(),-60,6,0,"dB",1));
            addParam(mpc::choiceParam((prefix+"bars").c_str(),(label+"Length").c_str(),{"Free","1 bar","2 bars","4 bars","8 bars","16 bars","32 bars"},3));
            auto s=mpc::choiceParam((prefix+"status").c_str(),("Info: "+label+"State").c_str(),{"EMPTY","ARMED","REC","PLAY","STOP","DUB","FINISH","BUSY","TOO LONG","PAUSED","RAM LIMIT","DISK ERROR","SET NORMAL"},0);s.automatable=false;addParam(s);
            auto p=mpc::floatParam((prefix+"progress").c_str(),("Info: "+label+"Position").c_str(),0,1,0);p.automatable=false;addParam(p);
        }
        addParam(mpc::choiceParam("selected_loop","Selected Loop",{"Loop 1","Loop 2","Loop 3","Loop 4"},0));
        addParam(mpc::boolParam("record_selected","Record Selected",false));
        addParam(mpc::floatParam("selected_level","Selected Level",-60,6,0,"dB",1));
        addParam(mpc::boolParam("next_loop","Next Loop",false));
        // Keep index 55 and its range for old projects; it no longer changes the engine.
        auto count=mpc::choiceParam("loop_mode","Loop Count (fixed)",{"2 loops","4 loops"},1);count.automatable=false;addParam(count);
        addParam(mpc::boolParam("sync_tempo","Sync Tempo",true));
        addParam(mpc::boolParam("warp","Warp",false));
        addParam(mpc::choiceParam("export_mode","WAV Tempo",{"Original","Current Playback"},1));
        auto warpState=mpc::choiceParam("warp_state","Info: Tempo State",{"OFF","VARISPEED","PRIMING","WARP","FROZEN"},1);warpState.automatable=false;addParam(warpState);
        for(int n=0;n<4;++n)addParam(mpc::choiceParam(("loop"+std::to_string(n+1)+"_rec_action").c_str(),("L"+std::to_string(n+1)+" Rec Action").c_str(),{"REC > DUB","REC > PLAY"},0));
        auto diskState=mpc::choiceParam("disk_state","Info: Disk",{"READY","WRITING","BUFFERING","ERROR"},0);diskState.automatable=false;addParam(diskState);
        for(auto p:{mpc::floatParam("disk_read_misses","Info: Read Misses",0,1000000000,0),mpc::floatParam("disk_errors","Info: Disk Errors",0,1000000000,0),mpc::boolParam("disk_locked","Info: Cache Locked",false),mpc::floatParam("disk_cache_mib","Info: Audio Cache",0,32,0,"MiB",0)}){p.automatable=false;addParam(p);}
        for(int n=0;n<4;++n)addParam(mpc::boolParam(("group_loop"+std::to_string(n+1)).c_str(),("Group Loop "+std::to_string(n+1)).c_str(),n<2));
        addParam(mpc::boolParam("group_play","Group Play",false));
        addParam(mpc::boolParam("group_stop","Group Stop",false));
        addParam(mpc::boolParam("restart_loops","Restart Loops",false));
        for(int n=0;n<4;++n)addParam(mpc::boolParam(("loop"+std::to_string(n+1)+"_sync").c_str(),("L"+std::to_string(n+1)+" Loop Sync").c_str(),true));
        for(int n=0;n<4;++n)addParam(mpc::choiceParam(("loop"+std::to_string(n+1)+"_play_mode").c_str(),("L"+std::to_string(n+1)+" Play Mode").c_str(),{"MULTI","SINGLE"},0));
        addParam(mpc::choiceParam("resume_mode","Loop Sync Mode",{"PHASE","MEASURE"},0));
        for(int n=0;n<4;++n)addParam(mpc::choiceParam(("loop"+std::to_string(n+1)+"_stop_mode").c_str(),("L"+std::to_string(n+1)+" Stop Mode").c_str(),{"IMMEDIATE","BEAT","MEASURE"},0));
        addParam(mpc::choiceParam("fader_max","Fader Max",{"0 dB","+6 dB"},0));
        for(int n=0;n<4;++n)addParam(mpc::floatParam(("loop"+std::to_string(n+1)+"_fader").c_str(),("L"+std::to_string(n+1)+" Fader").c_str(),0,1,1,"dB",1));
        for(int n=0;n<4;++n)addParam(mpc::choiceParam(("loop"+std::to_string(n+1)+"_play_fx").c_str(),("L"+std::to_string(n+1)+" Play FX").c_str(),{"Normal","Half","Double","Reverse","Reverse Half","Reverse Double"},0));
        for(int n=0;n<4;++n){auto p=mpc::boolParam(("loop"+std::to_string(n+1)+"_fx_locked").c_str(),("L"+std::to_string(n+1)+" FX Locked").c_str(),false);p.automatable=false;addParam(p);}
        for(int n=0;n<4;++n)addParam(mpc::boolParam(("loop"+std::to_string(n+1)+"_tempo_sync").c_str(),("L"+std::to_string(n+1)+" Sync Tempo").c_str(),true));
        for(int n=0;n<4;++n)addParam(mpc::boolParam(("loop"+std::to_string(n+1)+"_warp").c_str(),("L"+std::to_string(n+1)+" Warp").c_str(),false));
        for(int n=0;n<4;++n)addParam(mpc::choiceParam(("loop"+std::to_string(n+1)+"_quantize").c_str(),("L"+std::to_string(n+1)+" Quantize").c_str(),{"Off","Beat","Bar"},2));
        // Native Parameter handles keep the drawer and its buttons in the same MPC data model.
        for(int n=0;n<4;++n){
            auto drawer=mpc::boolParam(("loop"+std::to_string(n+1)+"_drawer").c_str(),("L"+std::to_string(n+1)+" Settings").c_str(),false);
            drawer.automatable=false;
            addParam(drawer);
        }
        for(int n=0;n<4;++n)addParam(mpc::boolParam(("loop"+std::to_string(n+1)+"_start_rec").c_str(),("L"+std::to_string(n+1)+" Start Rec").c_str(),false));
        addParam(mpc::boolParam("undo_selected","Undo Selected",false));
        addParam(mpc::boolParam("clear_selected","Clear Selected",false));
        addParam(mpc::boolParam("stop_selected","Stop Selected",false));
        auto follow=mpc::boolParam("q_follow","Q-Link Follow",false);
        follow.automatable=false;
        addParam(follow);
        auto probe=mpc::floatParam("screen_label","Info: Screen Label",0,1,0);
        probe.automatable=false;addParam(probe);
        auto control=mpc::floatParam("screen_control","Info: Screen Control",0,1,0);
        control.automatable=false;addParam(control);
        // Append instead of reusing the four Start Rec IDs (existing Pad Grid maps).
        for(int n=0;n<4;++n){
            auto number=std::to_string(n+1);
            addParam(mpc::choiceParam(("loop"+number+"_tempo_mode").c_str(),
                ("L"+number+" Tempo Mode").c_str(),{"OFF","SYNC","SYNC + WARP"},1));
        }
        root_=mpc::detail::computePluginFolder();
        {std::lock_guard<std::mutex> lock(ownerMutex);sessionOwners[instanceId_]=this;}
        try{worker_=std::thread([this]{work();});}
        catch(...){std::lock_guard<std::mutex> lock(ownerMutex);sessionOwners.erase(instanceId_);throw;}
    }
    ~MPCLooper() override {running_.store(false);if(worker_.joinable())worker_.join();if(freezeWorker_.joinable())freezeWorker_.join();delete active_.load();delete pending_.load();delete retired_.load();std::lock_guard<std::mutex> lock(ownerMutex);sessionOwners.erase(instanceId_);}
    static unsigned sampleRateHz(double sr){
        return std::isfinite(sr)?unsigned(std::clamp(sr,8000.,96000.)):44100;
    }
    void prepareEngine(unsigned rate){
        // A state chunk can arrive before resume. Its source has priority over
        // an older active engine when the host subsequently supplies its rate.
        while(swapping_.test_and_set(std::memory_order_acquire))std::this_thread::yield();
        std::unique_ptr<loop4::Engine> queued(pending_.exchange(nullptr));
        Reader reader(*this);
        swapping_.clear(std::memory_order_release);
        auto* source=queued?queued.get():reader.engine;
        try{
            if(!source){
                queued.reset(loop4::makeDiskEngine(rate,instanceId_,4,std::filesystem::path(root_)/"Content"));
                queued->diskStore()->start();
            }else if(source->rate!=rate){
                std::vector<uint8_t> bytes;
                loop4::encodeDisk(source,bytes);
                queued.reset(loop4::decodeDisk(bytes.data(),bytes.size(),rate,4,std::filesystem::path(root_)/"Content"));
            }
            if(!freezeWorker_.joinable())freezeWorker_=std::thread([this]{workFreeze();});
        }catch(...){if(queued)queueEngine(queued.release());throw;}
        if(queued)queueEngine(queued.release());
    }
    void prepare(double sr,int) override {
        std::lock_guard<std::mutex> lock(prepareMutex_);
        unsigned rate=sampleRateHz(sr);
        rate_.store(rate);
        prepareEngine(rate);
    }
    void prepareFromAudio(double sr,int) override {
        unsigned rate=sampleRateHz(sr);
        rate_.store(rate);
        asyncRate_.store(rate);
    }
    void processingStopped() override {screen_.selected.store(-1);audioBlocks_.store(0,std::memory_order_release);}
    void reset() override {pendingFaderSelection_.store(-1);for(int n=0;n<4;++n)syncFaderUi(n);tempoEditEnded_.store(false);statusHold_=int(rate_.load()/5);for(auto& a:actions_)a.store(0);jobs_.store(0);groupActions_.store(0);
        auto release=[&](int i){if(getNormalised(i)!=0){set(i,0);mark(i);}};
        for(int i=GroupPlay;i<=RestartLoops;++i)release(i);
        for(int n=0;n<4;++n)for(int k=0;k<6;++k)release(ix(n,k));
        for(int i=AllPlay;i<=RestoreSession;++i)release(i);
        for(int n=0;n<4;++n)release(StartRecordFirst+n);
        release(RecordSelected);release(NextLoop);
        for(int index=UndoSelected;index<=StopSelected;++index)release(index);
    }
    void parameterChanged(int index,float value) override {
        // Keep the old parameter index for project compatibility; even a saved On is inert.
        if(index==QFollow){
            screen_.selected.store(-1);

            return;
        }
        if(index==ScreenLabel||index==ScreenControl||index==Metronome)return;
        if(index>=UndoSelected&&index<=StopSelected){
            if(value>=.5f){
                constexpr unsigned commands[]={loop4::Undo,loop4::Clear,loop4::Stop};
                flushFaderSelection();
                actions_[getInt(SelectedLoop)].fetch_or(commands[index-UndoSelected]);
            }
            return;
        }
        if(index>=StartRecordFirst&&index<StartRecordFirst+4){
            if(value>=.5f)actions_[index-StartRecordFirst].fetch_or(StartRecordBit);
            return;
        }
        if(index>=GroupPlay&&index<=RestartLoops){
            if(value>=.5f){unsigned mask=0;for(int n=0;n<4;++n)if(getBool(GroupFirst+n))mask|=1u<<n;
                groupActions_.fetch_or(index==RestartLoops?256u:index==GroupStop?mask<<4:mask);
            }
            return;
        }
        bool& syncing=syncing_;
        if(!syncing){
            // Legacy controls fan out on every write, including old MPCP chunk loads.
            // New chunks restore the appended individual values afterwards.
            if(index==SyncTempo||index==Warp||index==Quantize){
                syncing=true;
                if(index==Warp&&value>=.5f){set(SyncTempo,1);mark(SyncTempo);}
                if(index==SyncTempo&&value<.5f){set(Warp,0);mark(Warp);}
                for(int n=0;n<4;++n){
                    if(index==Quantize){set(SlotQuantFirst+n,value);mark(SlotQuantFirst+n);}
                    else {set(SlotSyncFirst+n,get(SyncTempo));set(SlotWarpFirst+n,get(Warp));mark(SlotSyncFirst+n);mark(SlotWarpFirst+n);syncModeUi(n);}
                }
                syncing=false;return;
            }
            if(index>=TempoModeFirst && index<ParameterCount){
                const int n=index-TempoModeFirst;
                const int mode=getInt(index);
                syncing=true;
                set(SlotSyncFirst+n,mode>0?1.f:0.f);
                set(SlotWarpFirst+n,mode==2?1.f:0.f);
                mark(SlotSyncFirst+n);mark(SlotWarpFirst+n);
                syncing=false;return;
            }
            if(index>=SlotSyncFirst&&index<SlotWarpFirst+4){
                syncing=true;
                if(index<SlotWarpFirst&&value<.5f){set(SlotWarpFirst+index-SlotSyncFirst,0);mark(SlotWarpFirst+index-SlotSyncFirst);}
                if(index>=SlotWarpFirst&&value>=.5f){set(SlotSyncFirst+index-SlotWarpFirst,1);mark(SlotSyncFirst+index-SlotWarpFirst);}
                syncModeUi((index-SlotSyncFirst)%4);
                syncing=false;return;
            }

            if(index>=UiLevelFirst&&index<UiLevelFirst+4){
                int n=index-UiLevelFirst;float db=-60.f+std::clamp(value,0.f,1.f)*(60.f+faderCeiling());
                syncing=true;set(ix(n,LEVEL),db);mark(ix(n,LEVEL));
                if(getInt(SelectedLoop)==n){set(SelectedLevel,db);mark(SelectedLevel);}
                syncing=false;pendingFaderSelection_.store(n);return;
            }
            if(index==FaderMax){
                syncing=true;
                for(int n=0;n<4;++n){if(get(ix(n,LEVEL))>faderCeiling()){set(ix(n,LEVEL),faderCeiling());mark(ix(n,LEVEL));}syncFaderUi(n);}
                set(SelectedLevel,get(ix(getInt(SelectedLoop),LEVEL)));mark(SelectedLevel);syncing=false;return;
            }

            if(index==LoopMode)return; // Legacy selector is inert; all four loops stay available.
            if(index==SelectedLoop){screen_.selected.store(-1);pendingFaderSelection_.store(-1);syncing=true;setNormalised(SelectedLevel,getNormalised(ix(getInt(SelectedLoop),LEVEL)));syncing=false;mark(SelectedLoop);mark(SelectedLevel);return;}
            if(index==SelectedLevel){flushFaderSelection();syncing=true;int bank=getInt(SelectedLoop);
                float db=std::min(value,faderCeiling());set(SelectedLevel,db);set(ix(bank,LEVEL),db);syncFaderUi(bank);
                syncing=false;mark(ix(bank,LEVEL));mark(SelectedLevel);return;}
            if(index>=FirstSlot&&index<SelectedLoop&&((index-FirstSlot)%Stride==LEVEL||(index-FirstSlot)%Stride==LENGTH)){
                int bank=(index-FirstSlot)/Stride;pendingFaderSelection_.store(-1);syncing=true;
                if(get(ix(bank,LEVEL))>faderCeiling()){set(ix(bank,LEVEL),faderCeiling());mark(ix(bank,LEVEL));}
                syncFaderUi(bank);set(SelectedLoop,float(bank));setNormalised(SelectedLevel,getNormalised(ix(bank,LEVEL)));syncing=false;mark(SelectedLoop);mark(SelectedLevel);return;
            }
        }
        bool action=(index>=AllPlay&&index<=RestoreSession)||index==RecordSelected||index==NextLoop||
            (index>=FirstSlot&&index<SelectedLoop&&(index-FirstSlot)%Stride<6);
        if(value<.5f){if(action&&getNormalised(index)!=0)setNormalised(index,0);return;}
        if(index==RecordSelected){flushFaderSelection();actions_[getInt(SelectedLoop)].fetch_or(loop4::Rec);return;}
        if(index==NextLoop){flushFaderSelection();syncing=true;set(SelectedLoop,float((getInt(SelectedLoop)+1)%(4)));setNormalised(SelectedLevel,getNormalised(ix(getInt(SelectedLoop),LEVEL)));syncing=false;mark(SelectedLoop);mark(SelectedLevel);return;}
        if(index>=FirstSlot){int n=(index-FirstSlot)/Stride,k=(index-FirstSlot)%Stride;if(n<4&&k<6)actions_[n].fetch_or(1u<<k);}
    }
    void saveExtraState(std::vector<uint8_t>& out) override {Reader reader(*this);loop4::encodeDisk(reader.engine,out);}
    void loadExtraState(const uint8_t* data,size_t size) override {
        try{std::lock_guard<std::mutex> lock(prepareMutex_);auto next=std::unique_ptr<loop4::Engine>(loop4::decodeDisk(data,size,rate_.load(),4,std::filesystem::path(root_)/"Content"));adopt(*next);queueEngine(next.release());}catch(const std::exception& ex){message(std::string("Load: ")+ex.what());}
    }
    bool formatValue(int index,float value,std::string& out) override {
        if(index==ScreenLabel||index==ScreenControl){
            screen_.responses.fetch_or(index==ScreenLabel?1u:2u);
            out=index==ScreenLabel?"ACTIVE ONLY":"-";
            return true;
        }
        if(index>=UiLevelFirst&&index<UiLevelFirst+4){char text[32];std::snprintf(text,sizeof text,"%.1f dB",double(-60.f+value*(60.f+faderCeiling())));out=text;return true;}if(index==LoopMode){out="4 loops";return true;}if(index==DiskLock){out=getBool(DiskLock)?"LOCKED":"PREFILLED";return true;}if(index==Metronome){out="DISABLED";return true;}if(index==FileStatus){std::lock_guard<std::mutex> lock(messageMutex_);out=message_;return true;}return false;}
    void process(mpc::ProcessContext& ctx) override {
        audioBlocks_.fetch_add(1,std::memory_order_release);
        if(screen_.selected.load()>=0){
            int n=screen_.selected.exchange(-1);
            if(n>=0 && getBool(QFollow) && getInt(SelectedLoop)!=n)selectFromFader(n);
        }
        flushFaderSelection();
        if(pending_.load()&&!retired_.load()&&!swapping_.test_and_set(std::memory_order_acquire)){
            if(auto* next=pending_.exchange(nullptr))retired_.store(active_.exchange(next));
            swapping_.clear(std::memory_order_release);
        }
        auto* e=active_.load();
        if(ctx.numInputs<1||ctx.numOutputs<1)return;
        if(!e||e->rate!=rate_.load()){
            bool monitor=getBool(Monitor);
            for(int ch=0;ch<ctx.numOutputs;++ch){
                auto* out=ctx.outputs[ch];
                const auto* in=ctx.inputs[std::min(ch,ctx.numInputs-1)];
                if(!out)continue;
                if(!monitor||!in)std::fill_n(out,ctx.numFrames,0.f);
                else if(in!=out)std::copy_n(in,ctx.numFrames,out);
            }
            return;
        }
        e->beginAudio();
        auto& t=ctx.transport;double bpm=t.valid&&t.tempoValid&&std::isfinite(t.bpm)?std::clamp(t.bpm,20.,400.):120;
        double bar=double(std::clamp(t.timeSigNumerator,1,32))*4/std::clamp(t.timeSigDenominator,1,32);
        bool hostPlaying=t.valid&&t.playing;
        bool clockRunning=!t.valid||hostPlaying;e->clockRunning(clockRunning);
        std::array<bool,4> syncs{},warps{};for(int n=0;n<4;++n){syncs[n]=getBool(SlotSyncFirst+n);warps[n]=getBool(SlotWarpFirst+n);}
        e->playback(bpm,syncs,warps);
        e->launchMode(getInt(ResumeMode)==1);
        for(int n=0;n<4;++n){int mode=getInt(FxFirst+n);if(!e->playFx(n,mode)){set(FxFirst+n,float(e->slots[n].fxMode));mark(FxFirst+n);}}
        for(int n=0;n<4;++n)e->loopOptions(n,getBool(LoopSyncFirst+n),getInt(PlayModeFirst+n)==1,getInt(StopModeFirst+n));
        e->enforceSingle();
        auto position=timeline_.update(t,unsigned(ctx.numFrames),e->rate);
        if(position.restart)e->restart(beat_);
        else if(position.anchor)beat_=position.beat;
        if(e->takeEditEnded()&&statusHold_<=0)tempoEditEnded_.store(true);
        if(statusHold_<=0){telemetry(Tempo,float(bpm));int selected=getInt(SelectedLoop);
            const auto& slot=e->slots[selected];
            telemetry(WarpState,!syncs[selected]?0.f:!warps[selected]?1.f:
                slot.freeze.usingCache?4.f:slot.warpPlayer->priming()?2.f:3.f);}
        double gridBeat=position.available?position.beat:beat_;
        // Bar-relative grids are chosen independently for each loop below.
        double measureGrid=position.available&&t.ppqValid&&std::isfinite(t.barStartPpq)?position.beat-t.barStartPpq:gridBeat;
        auto consume=[&](int i){if(getBool(i)){set(i,0);mark(i);return true;}return false;};
        consume(RecordSelected);consume(NextLoop);
        for(int index=UndoSelected;index<=StopSelected;++index)consume(index);
        unsigned group=groupActions_.exchange(0);
        consume(GroupPlay);consume(GroupStop);consume(RestartLoops);
        if(group&256u)e->restart(beat_);
        if(group&15u){bool measure=false;int quant=0;for(int n=0;n<4;++n)if(group&(1u<<n)){quant=std::max(quant,getInt(SlotQuantFirst+n));if(getBool(LoopSyncFirst+n)&&getInt(ResumeMode)==1)measure=true;}
            if(measure)quant=2;
            e->queueTransport(group&15u,true,beat_,quant==2?measureGrid:gridBeat,bar,quant);}
        auto stopTiming=[&](unsigned mask){int timing=0;for(int n=0;n<4;++n)if(mask&(1u<<n))timing=std::max(timing,getInt(StopModeFirst+n));return timing;};
        if(group&240u){unsigned mask=(group>>4)&15u;e->queueTransport(mask,false,beat_,stopTiming(mask)==2?measureGrid:(position.available?position.beat:beat_),bar,stopTiming(mask));}
        // Snapshot every independent touch intent before any slot is changed.
        std::array<unsigned,4> commandsSnapshot{};
        for(int n=0;n<4;++n)commandsSnapshot[n]=actions_[n].exchange(0);
        if(consume(AllPlay))e->all(true);
        if(consume(AllStop))e->queueTransport(15,false,beat_,stopTiming(15)==2?measureGrid:(position.available?position.beat:beat_),bar,stopTiming(15));
        unsigned fileJobs=0;
        if(consume(ExportAll))fileJobs|=ExportBits;
        if(consume(SaveSession))fileJobs|=SaveBit;
        if(consume(RestoreSession))fileJobs|=RestoreBit;
        std::array<float,4> levels{};
        for(int n=0;n<4;++n){unsigned commands=commandsSnapshot[n];
            for(int k=0;k<6;++k)if(commands&(1u<<k)){set(ix(n,k),0);mark(ix(n,k));}
            if(commands&(1u<<EXPORT))fileJobs|=1u<<n;
            e->recordAction(n,getInt(RecAction+n));
            unsigned core=commands&31u;int choice=getInt(ix(n,LENGTH)),bars=choice?1<<(choice-1):0;
            int quant=getInt(SlotQuantFirst+n);double commandGrid=quant==2?measureGrid:gridBeat;
            if((core&loop4::Stop)&&getInt(StopModeFirst+n)==2)commandGrid=measureGrid;
            else if((core&loop4::Stop)&&getInt(StopModeFirst+n)==1)commandGrid=position.available?position.beat:beat_;
            else if((core&loop4::Rec)&&e->slots[n].current>=0&&!e->slots[n].playing&&getInt(ResumeMode)==1)commandGrid=measureGrid;
            if(commands&StartRecordBit){
                set(StartRecordFirst+n,0);mark(StartRecordFirst+n);
                const auto& slot=e->slots[n];
                if(!core&&slot.current<0&&!slot.recording&&!slot.armRecord&&!slot.clearPending)
                    core=loop4::Rec;
            }
            if(core)e->command(n,core,beat_,bpm,bar,quant,bars,commandGrid);
            if((core&loop4::Clear)&&getInt(FxFirst+n)!=0){
                set(FxFirst+n,0);
                mark(FxFirst+n);
            }
            float db=std::min(get(ix(n,LEVEL)),faderCeiling());
            if(db!=cachedGainDb_[n]){cachedGainDb_[n]=db;cachedLinearGain_[n]=std::pow(10.f,db/20.f);}
            levels[n]=cachedLinearGain_[n];
        }
        const float* inL=ctx.inputs[0];const float* inR=ctx.numInputs>1?ctx.inputs[1]:inL;
        float* outL=ctx.outputs[0];float* outR=ctx.numOutputs>1?ctx.outputs[1]:outL;
        bool monitor=getBool(Monitor);double advance=bpm/(60*e->rate);
        // A stopped beat is constant for the entire block. Run its due commands
        // once, then only pass the dry input once the wet fade has completed.
        const bool paused=e->pausedAfterFade();
        const int engineFrames=paused?std::min(ctx.numFrames,1):ctx.numFrames;
        for(int i=0;i<engineFrames;++i){float l,r;float a=inL?inL[i]:0,b=inR?inR[i]:a;e->frame(a,b,l,r,beat_,levels,monitor);
            outL[i]=l;outR[i]=r;if(clockRunning)beat_+=advance;
        }
        for(int i=engineFrames;i<ctx.numFrames;++i){
            float left=monitor&&inL?loop4::Engine::clean(inL[i]):0.f;
            float right=monitor&&inR?loop4::Engine::clean(inR[i]):left;
            outL[i]=left;outR[i]=right;
        }
        e->endAudio();
        if(auto* disk=e->diskStore()){unsigned misses=disk->readMisses();if(misses!=lastDiskMisses_)diskMissHold_=int(e->rate/2);else diskMissHold_=std::max(0,diskMissHold_-ctx.numFrames);lastDiskMisses_=misses;
            if(statusHold_<=0){telemetry(DiskState,e->diskProblem()?3.f:e->pendingDiskCommits()?1.f:diskMissHold_>0?2.f:0.f);telemetry(DiskMisses,float(misses));telemetry(DiskErrors,float(disk->writeErrors()+disk->ioErrors()));telemetry(DiskLock,disk->locked()?1.f:0.f);telemetry(DiskCache,float(disk->cacheBytes()/1048576.));}}
        e->editInProgress.store(e->editing(),std::memory_order_release);
        if(fileJobs)jobs_.fetch_or(fileJobs);
        if(statusHold_>0)statusHold_-=ctx.numFrames;
        else for(int n=0;n<4;++n){
            auto v=e->view(n);
            telemetry(FxLockFirst+n,e->fxLocked(n)?1.f:0.f);
            telemetry(ix(n,STATUS),float(v.state));
            // Keep the display idle while the internal PHASE launch clock advances.
            telemetry(ix(n,PROGRESS),v.state==loop4::Stopped?0.f:std::round(v.progress*255)/255);
        }
    }
};
MPC_PLUGIN_ENTRY(MPCLooper)
