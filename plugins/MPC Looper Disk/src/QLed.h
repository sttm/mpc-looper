#pragma once
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>

// One owner per loaded Looper library. Only compare the owner pointer;
// never dereference another instance, even during host teardown.
struct QLed {
    inline static std::atomic<QLed*> owner{nullptr};
    bool owns()const{return owner.load()==this;}
    void claim(){owner.store(this);}
    void relinquish(){auto* expected=this;owner.compare_exchange_strong(expected,nullptr);}
    QLed()=default;
    QLed(const QLed&)=delete;
    using Clock=std::chrono::steady_clock;
    Clock::time_point release{};
    int fd=-1, device=-1;
    bool pressed=false,waiting=false;
    void stop(){
        if(fd>=0)::close(fd);
        fd=-1;waiting=pressed=false;
    }
    ~QLed(){relinquish();stop();}
    void start(){
        stop();
        char name[64]={};
        FILE* p=fopen("/sys/bus/usb/devices/1-1/product","r");
        if(p){if(!fgets(name,sizeof name,p))name[0]=0;fclose(p);}
        if(strcmp(name,"MPC Key 61\n")){return;}
        p=fopen("/sys/bus/usb/devices/1-1/devnum","r");
        if(!p)return;
        if(fscanf(p,"%d",&device)!=1)device=-1;
        fclose(p);
        if(device<1||device>127)return;
        fd=open("/sys/kernel/debug/usb/usbmon/1u",O_RDONLY|O_NONBLOCK|O_CLOEXEC);
    }
    int parse(char* line,Clock::time_point now){
        char action=0,dir=0;
        int dev=0,offset=0;
        if(sscanf(line,"%*s %*s %c B%c:1:%d:1 %*d %*d = %n",&action,&dir,&dev,&offset)!=3 ||
           dev!=device||!offset)return -1;
        char* state=nullptr;
        for(char* word=strtok_r(line+offset," \n",&state);word;word=strtok_r(nullptr," \n",&state)){
            if(strlen(word)!=8)continue;
            if(action=='C' && dir=='i'){
                if(!strcmp(word,"1990007f")){pressed=true;waiting=false;}
                if(pressed && (!strcmp(word,"19900000")||!strcmp(word,"18800000"))){
                    pressed=false;waiting=true;release=now;
                }
            }
            if(action=='S' && dir=='o' && waiting && now-release<std::chrono::milliseconds(150)
               && !strncmp(word,"1bb05",5) && word[5]>='a' && word[5]<='d' && !strcmp(word+6,"03")){
                waiting=false;return word[5]-'a';
            }
        }
        return -1;
    }
    int poll(){
        if(!owns()){stop();return -1;}
        if(fd<0)start();
        if(fd<0){relinquish();return -1;}
        auto now=Clock::now();
        int result=-1;
        for(int i=0;i<64;i++){
            char line[512];
            auto len=::read(fd,line,sizeof(line)-1);
            if(len<0&&(errno==EAGAIN||errno==EINTR))break;
            if(len<=0){stop();relinquish();return -1;}
            line[len]=0;
            int bank=parse(line,now);
            if(bank>=0)result=bank;
        }
        return owns()?result:-1;
    }
};
