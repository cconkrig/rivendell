// Record the real JACK output in the isolated test server.
#include <jack/jack.h>
#include <jack/ringbuffer.h>
#include <sndfile.h>
#include <atomic>
#include <csignal>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <thread>
#include <time.h>
#include <vector>
#include <unistd.h>

static std::atomic<bool> running(true);
static std::atomic<unsigned long long> dropped(0);
static std::atomic<double> firstTime(0);
static jack_port_t *left,*right;
static jack_ringbuffer_t *ring;
static jack_ringbuffer_t *timings;
struct BlockTime {unsigned long long frame; double time;};
static unsigned long long callbackFrames=0;
static void stop(int){running=false;}
static int process(jack_nframes_t count,void *)
{
  timespec now;
  clock_gettime(CLOCK_MONOTONIC,&now);
  const double clock=now.tv_sec+now.tv_nsec/1e9;
  if(firstTime.load()==0) {
    firstTime=clock;
  }
  const float *l=(const float *)jack_port_get_buffer(left,count);
  const float *r=(const float *)jack_port_get_buffer(right,count);
  float interleaved[32768];
  if(count>16384 || jack_ringbuffer_write_space(ring)<count*2*sizeof(float)) {
    dropped+=count;
    return 0;
  }
  for(unsigned i=0;i<count;++i) {
    interleaved[2*i]=l[i];
    interleaved[2*i+1]=r[i];
  }
  jack_ringbuffer_write(ring,(const char *)interleaved,count*2*sizeof(float));
  BlockTime point={callbackFrames,clock};
  if(jack_ringbuffer_write_space(timings)>=sizeof(point)) {
    jack_ringbuffer_write(timings,(const char *)&point,sizeof(point));
  }
  else dropped+=count;
  callbackFrames+=count;
  return 0;
}
int main(int argc,char **argv)
{
  if(argc!=3) return 2;
  jack_status_t status;
  jack_client_t *client=jack_client_open("timed_pad_capture",JackNoStartServer,&status);
  if(!client) return 1;
  ring=jack_ringbuffer_create(16*1024*1024);
  timings=jack_ringbuffer_create(1024*1024);
  left=jack_port_register(client,"L",JACK_DEFAULT_AUDIO_TYPE,JackPortIsInput,0);
  right=jack_port_register(client,"R",JACK_DEFAULT_AUDIO_TYPE,JackPortIsInput,0);
  jack_set_process_callback(client,process,NULL);
  SF_INFO info={};
  info.samplerate=jack_get_sample_rate(client);
  info.channels=2;
  info.format=SF_FORMAT_WAV|SF_FORMAT_PCM_16;
  SNDFILE *file=sf_open(argv[1],SFM_WRITE,&info);
  if(!file || jack_activate(client)) return 1;
  if(jack_connect(client,"rivendell_0:playout_0L",jack_port_name(left)) ||
     jack_connect(client,"rivendell_0:playout_0R",jack_port_name(right))) return 1;
  signal(SIGTERM,stop);
  signal(SIGINT,stop);
  std::vector<float> data(32768);
  std::ofstream clockTrace(std::string(argv[2])+".blocks.jsonl");
  clockTrace<<std::setprecision(17);
  unsigned long long frames=0;
  while(running || jack_ringbuffer_read_space(ring)>0) {
    size_t size=jack_ringbuffer_read_space(ring);
    size-=size%(2*sizeof(float));
    if(size>data.size()*sizeof(float)) size=data.size()*sizeof(float);
    if(size) {
      jack_ringbuffer_read(ring,(char *)data.data(),size);
      frames+=sf_writef_float(file,data.data(),size/(2*sizeof(float)));
    }
    else usleep(1000);
    BlockTime point;
    while(jack_ringbuffer_read_space(timings)>=sizeof(point)) {
      jack_ringbuffer_read(timings,(char *)&point,sizeof(point));
      clockTrace<<"{\"frame\":"<<point.frame<<",\"monotonic\":"<<point.time<<"}\n";
    }
    if(!running) jack_deactivate(client);
  }
  sf_close(file);
  std::ofstream report(argv[2]);
  report<<std::setprecision(17)<<"{\"start_monotonic\":"<<firstTime.load()
    <<",\"frames\":"<<frames<<",\"sample_rate\":"<<info.samplerate
    <<",\"dropped_frames\":"<<dropped.load()<<"}\n";
  jack_client_close(client);
  jack_ringbuffer_free(ring);
  jack_ringbuffer_free(timings);
  return dropped.load()?1:0;
}
