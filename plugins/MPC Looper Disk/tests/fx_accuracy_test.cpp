#define LOOP4_TEST_DSP_COUNTER
#include "DiskFiles.h"
#include <cassert>
#include <iostream>
#include <chrono>
#include <cstdlib>
thread_local bool audio=false;
[[gnu::noinline]] void* operator new(std::size_t n){if(audio)std::abort();if(void* p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
[[gnu::noinline]] void operator delete(void* p)noexcept{std::free(p);}
[[gnu::noinline]] void operator delete(void* p,std::size_t)noexcept{std::free(p);}
static std::array<float,4> levels{{1,1,1,1}};
static void run(loop4::Engine& e,unsigned frames,float input=0){for(unsigned offset=0;offset<frames;offset+=128){audio=true;e.beginAudio();for(unsigned i=offset;i<std::min(frames,offset+128);++i){float l,r;e.frame(input,-input,l,r,i*2./e.rate,levels,false);assert(std::isfinite(l)&&std::isfinite(r));}e.endAudio();audio=false;}}
static float pcm(const std::vector<uint8_t>& data,unsigned index){auto* p=data.data()+44+size_t(index)*6;int32_t v=int32_t(p[0]|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16));if(v&0x800000)v|=int32_t(0xff000000u);return v/8388607.f;}
static double hz(const std::vector<float>& samples,unsigned rate){unsigned n=0;size_t first=samples.size()/3;for(size_t i=first+1;i<samples.size();++i)if(samples[i-1]<=0&&samples[i]>0)++n;return n*double(rate)/(samples.size()-first);}
int main(){
 auto root=std::filesystem::current_path()/"build/fx-accuracy-test";std::filesystem::create_directories(root);
 // Stored source samples follow the grid without a block-sized offset.
 for(unsigned sr:{8000u,44100u,48000u})for(double meter:{4.,3.,3.5})for(int quant:{0,1,2}){
  constexpr double bpm=120;unsigned press=173,unitFrames=unsigned((quant==2?meter:1)*60*sr/bpm);
  unsigned start=quant?((press+unitFrames-1)/unitFrames)*unitFrames:press;
  unsigned length=unsigned(std::llround(meter*60*sr/bpm));
  loop4::Engine e(sr,std::string(32,'a'),3,2);e.recordAction(0,1);e.playback(bpm,false,false);
  e.command(0,loop4::Rec,press*bpm/(60*sr),bpm,meter,quant,1);
  audio=true;for(unsigned i=press;i<start+length;++i){float input=i==start?.8f:i==start+1?.25f:i==start+length-1?-.6f:0.f,l,r;e.frame(input,-input,l,r,i*bpm/(60*sr),levels,false);}audio=false;
  auto pin=e.pin(0);assert(pin&&pin.buffer->length==length);assert(pin.buffer->l[0]==.8f&&pin.buffer->l[1]==.25f&&pin.buffer->l[length-1]==-.6f);
  auto file=root/"capture.wav";loop4::wav(file,*pin.buffer,sr);auto data=loop4::read(file);
  assert(std::fabs(pcm(data,0)-.8f)<2e-7f&&std::fabs(pcm(data,length-1)+.6f)<2e-7f);
 }
 std::cout<<"PASS 27 grid/capture/export impulse cases, first and last attacks preserved\n";
 constexpr unsigned sr=8000;std::vector<float> tone(sr);for(unsigned i=0;i<sr;++i)tone[i]=float(.2*std::sin(6.283185307179586*220*i/sr));
 for(bool warp:{false,true})for(int mode=0;mode<6;++mode){
  loop4::Engine e(sr,std::string(32,'b'),2,2);e.import(0,tone.data(),tone.data(),sr,120);e.playback(120,true,warp);assert(e.playFx(0,mode));e.all(true);
  std::vector<float> out(sr*3);audio=true;for(unsigned i=0;i<out.size();++i){float l,r;e.frame(0,0,l,r,0,levels,false);assert(std::isfinite(l)&&std::isfinite(r));out[i]=l;}audio=false;
  double expected=220*(warp?1:loop4::Engine::fxSpeed(mode));assert(std::fabs(hz(out,sr)-expected)<3);
 }
 std::cout<<"PASS all six modes, forward/reverse, pitch at Half/Double with and without Warp\n";
 // Reject FX during REC, ARMED, DUB and its unfinished immutable tail.
 {loop4::Engine e(sr,std::string(32,'c'),2,2);e.recordAction(0,1);e.command(0,loop4::Rec,0,120,4,0,0);assert(!e.playFx(0,3));run(e,1024,.1f);assert(!e.playFx(0,1));
  e.command(0,loop4::Rec,0,120,4,0,0);run(e,1);assert(e.playFx(0,1));e.command(0,loop4::Rec,0,120,4,0,0);assert(!e.slots[0].dubbing&&e.view(0).state==loop4::EditLocked);
  e.command(0,loop4::Stop,0,120,4,0,0);e.command(0,loop4::Rec,0,120,4,0,0);assert(e.slots[0].playing&&!e.slots[0].dubbing);
  assert(e.playFx(0,0));e.command(0,loop4::Rec,0,120,4,0,0);assert(e.slots[0].dubbing&&!e.playFx(0,3));run(e,128,.05f);
  e.command(0,loop4::Rec,0,120,4,0,0);assert(!e.playFx(0,3));run(e,1024);assert(!e.slots[0].dubbing&&e.playFx(0,3));
  double physical=loop4::AudioSource::wrap(e.slots[0].data[e.slots[0].current].length-1-e.slots[0].pos,1024);run(e,128);
  double next=loop4::AudioSource::wrap(1023-e.slots[0].pos,1024);assert(std::fabs(next-loop4::AudioSource::wrap(physical-128,1024))<1e-6);
 }
 std::cout<<"PASS editing interlocks, stopped playback and reverse position continuity\n";
 // Disk reverse prefetch traverses more pages than fit in the cache.
 {auto content=root/"Content";std::unique_ptr<loop4::Engine> e(loop4::makeDiskEngine(sr,std::string(32,'d'),4,content));std::vector<float> source(300000);
  for(unsigned i=0;i<source.size();++i)source[i]=float(int(i%1024)-512)/2048;
  e->import(0,source.data(),source.data(),unsigned(source.size()),120);e->diskStore()->start();assert(e->playFx(0,3));e->all(true);
  for(unsigned i=0;i<600000;i+=128){run(*e,128);std::this_thread::sleep_for(std::chrono::microseconds(500));}
  assert(e->diskStore()->readMisses()==0&&e->memoryBytes()==16u*1024*1024);
  auto pin=e->pin(0);auto file=root/"reverse.wav";loop4::wavDisk(file,*pin.buffer,sr,120,false,true);auto data=loop4::read(file);
  assert(std::fabs(pcm(data,0)-source.back())<2e-7f&&std::fabs(pcm(data,unsigned(source.size()-1))-source.front())<2e-7f);
  loop4::wavDisk(root/"half.wav",*pin.buffer,sr,60,false);data=loop4::read(root/"half.wav");assert(loop4::u32(data.data()+40)==source.size()*2*6);
 }
 std::cout<<"PASS reverse disk eviction/prefetch, fixed 16MiB, exact reversed WAV endpoints and Half duration\n";
}
