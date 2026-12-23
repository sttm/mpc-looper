#include "QActive.h"
#include <cassert>
int main(){
    {
        QActive a,b;
        a.join();b.join();
        auto test=[&](unsigned x,unsigned y,int left,int right){
            auto t=QActive::Clock::now();
            QActive::begin(2,t);
            a.sent=b.sent=true;
            a.responses=x;b.responses=y;
            QActive::finish(t+std::chrono::milliseconds(130));
            assert(a.selected==left&&b.selected==right);
        };
        test(1,0,2,-1); test(0,1,-1,2);
        test(0,0,-1,-1);test(1,1,-1,-1);test(3,0,-1,-1);
        QActive::begin(1,QActive::Clock::now());
        b.leave();
        assert(QActive::target==-1);
    }
    puts("PASS active-only arbitration, closed, ambiguous, bulk reads and teardown");
    QLed led;
    led.claim();
    {
        QLed second;
        second.claim();
        assert(second.owns() && !led.owns());
        assert(led.poll()==-1);
        led.relinquish();
        assert(second.owns());
    }
    assert(!QLed::owner.load());
    led.claim();
    assert(led.owns());
    led.relinquish();
    assert(!led.owns());
    led.device=2;
    auto now=QLed::Clock::now();
    auto packet=[&](bool input,const char* data){
        char b[128];
        snprintf(b,sizeof b,"ffff 2397000 %s:1:002:1 0 4 = %s\n",input?"C Bi":"S Bo",data);
        return led.parse(b,now);
    };
    assert(packet(true,"1990547f")==-1);
    assert(packet(true,"18805400")==-1);
    assert(packet(false,"1bb05a03")==-1);
    const char* lights[]={"1bb05b03","1bb05c03","1bb05d03","1bb05a03"};
    for(int n=0;n<4;++n){
        assert(packet(true,"1990007f")==-1);
        assert(packet(true,"19900000")==-1);
        assert(packet(false,"1bb03503")==-1);
        assert(packet(false,"1bb05a00")==-1);
        assert(packet(false,lights[n])==(n+1)%4);
        assert(packet(false,"1bb05d00")==-1);
    }
    packet(true,"1990007f");packet(true,"19900000");
    now+=std::chrono::milliseconds(200);
    assert(packet(false,"1bb05a03")==-1);
    puts("PASS Key 61 bank sequence, unrelated buttons, blink, off and late LED");
}
