#pragma once
#include "QLed.h"
#include <mutex>

// Worker-only arbitration. The USB bank indicator is global, but a display
// request for the LOOPS/SETUP label must come from just one plugin instance.
struct QActive {
    using Clock=QLed::Clock;
    inline static std::mutex lock;
    inline static QLed reader;
    inline static QActive* first=nullptr;
    inline static Clock::time_point deadline{},nextRead{};
    inline static int target=-1;
    QActive* next=nullptr;
    bool joined=false, sent=false;
    std::atomic<unsigned> responses{0};
    std::atomic<int> selected{-1};
    FILE* log=nullptr;
    unsigned lines=0;
    QActive()=default;
    QActive(const QActive&)=delete;
    ~QActive(){leave();if(log)fclose(log);}
    void leave(){
        if(!joined)return;
        std::lock_guard<std::mutex> guard(lock);
        auto** link=&first;
        while(*link!=this)link=&(*link)->next;
        *link=next;
        joined=false;
        target=-1;
        selected.store(-1);
        if(!first){reader.stop();reader.relinquish();}
    }
    void join(){
        if(joined)return;
        next=first;first=this;joined=true;
        target=-1;
        reader.claim();
    }
    static void begin(int n,Clock::time_point now){
        target=n;
        deadline=now+std::chrono::milliseconds(125);
        for(auto* p=first;p;p=p->next){
            p->sent=false;
            p->responses.store(0);
            p->selected.store(-1);
        }
    }
    static void finish(Clock::time_point now){
        QActive* winner=nullptr;
        int count=0;
        bool valid=now<deadline+std::chrono::milliseconds(100);
        for(auto* p=first;p;p=p->next){
            const auto response=p->responses.load();
            if(!p->sent || (response&2))valid=false;
            if(response&1){winner=p;++count;}
        }
        if(!valid || count!=1)winner=nullptr;
        if(winner)winner->selected.store(target);
        for(auto* p=first;p;p=p->next){
            if(p->log && p->lines++<256){
                fprintf(p->log,"bank=%d display=%u replies=%d selected=%d\n",target+1,p->responses.load(),count,p==winner);
                fflush(p->log);
            }
        }
        target=-1;
    }
    // Return 1 to request a fresh label, -1 if unavailable.
    int tick(const std::string& path){
        if(!joined&&!log){
            log=fopen(path.c_str(),"w");
            if(log){fputs("Active Only 0715: display bit 1 visible label, bit 2 control\n",log);fflush(log);}
        }
        std::lock_guard<std::mutex> guard(lock);
        join();
        auto now=Clock::now();
        if(now>=nextRead){
            nextRead=now+std::chrono::milliseconds(25);
            int n=reader.poll();
            if(!reader.owns()){reader.claim();target=-1;return -1;}
            if(n>=0)begin(n,now);
        }
        if(target<0)return 0;
        if(now>=deadline){finish(now);return 0;}
        if(sent)return 0;
        sent=true;
        responses.store(0);
        return 1;
    }
};
