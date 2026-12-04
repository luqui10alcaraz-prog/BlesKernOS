/* Linux OSS playback bridge to the installed native PCM driver.
 * OSSv4 public ABI records; playback only, U8/S16_LE/FLOAT_LE, mono/stereo input.
 * Each open description owns 16 KiB. Continuous drivers retain S16 stereo;
 * clip-only native drivers keep the original U8 mono fallback. */
#define BK_OSS_QUEUE 16384U
#define BK_OSS_CHUNK 4410U
#define BK_OSS_STEREO_FRAMES (BK_OSS_QUEUE / 4U)
#define BK_OSS_STREAM_RATE 48000U
#define BK_OSS_STREAM_CHUNK 1024U
/* Two 100-Hz guest ticks. Wine's OSS producer keeps up to three reported
 * fragments ahead. A 10 ms fragment leaves little margin for timer and
 * DMA handoff jitter, even though the existing queue has space. */
#define BK_OSS_STREAM_FRAGMENT_HZ 50U
#define BK_OSS_U8 8U
#define BK_OSS_S16 16U
#define BK_OSS_FLOAT 0x4000U
static uint32_t linux_pcm_sample_bytes(uint32_t format) {
    return format==BK_OSS_FLOAT?4U:format==BK_OSS_S16?2U:1U;
}
/* Decode IEEE-754 without using kernel FPU state. Non-finite NaNs become
 * silence, infinities and out-of-range amplitudes saturate. */
static int32_t linux_pcm_float_sample(uint32_t bits) {
    uint32_t exponent=(bits>>23)&255U, fraction=bits&0x7fffffU;
    if(exponent==255U && fraction)return 0;
    if(exponent<120U)return 0;
    int32_t sample=exponent>=127U?128:(int32_t)((fraction|0x800000U)>>(143U-exponent));
    if(bits>>31)return -sample;
    return sample>127?127:sample;
}

typedef struct {
    char product[32],version[32]; int32_t versionnum; char options[128];
    int32_t numaudios,openedaudio[8],numsynths,nummidis,numtimers,nummixers;
    int32_t openedmidi[8],numcards,numaudioengines; char license[16],revision_info[256];
    int32_t filler[172];
} bk_oss_sysinfo;
typedef struct {
    int32_t dev; char name[64]; int32_t busy,pid,caps,iformats,oformats,magic;
    char cmd[64]; int32_t card_number,port_number,mixer_dev,legacy_device,enabled,flags;
    int32_t min_rate,max_rate,min_channels,max_channels,binding,rate_source;
    char handle[32]; uint32_t nrates,rates[20]; char song_name[64],label[16];
    int32_t latency; char devnode[32]; int32_t next_play_engine,next_rec_engine,filler[184];
} bk_oss_audioinfo;
_Static_assert(sizeof(bk_oss_sysinfo)==1248 && sizeof(bk_oss_audioinfo)==1180,"OSSv4 i386 ABI");
static volatile uint32_t linux_pcm_worker_started;
static uint32_t linux_pcm_stream_event;

static uint32_t linux_pcm_pending(linux_device *d, uint32_t played) {
    if (!d->pcm_stereo || !d->pcm_inflight) return d->pcm_inflight;
    int32_t remaining = (int32_t)(d->pcm_end - played);
    if (remaining <= 0) return d->pcm_inflight = 0;
    return (uint32_t)remaining < d->pcm_inflight ? (uint32_t)remaining : d->pcm_inflight;
}

static int16_t linux_pcm_saturate(int32_t sample) {
    if (sample > 32767) return 32767;
    if (sample < -32768) return -32768;
    return (int16_t)sample;
}

static int16_t linux_pcm_decode(const uint8_t *data, uint32_t format) {
    if (format == BK_OSS_U8) return ((int32_t)data[0] - 128) * 256;
    if (format == BK_OSS_S16) return (int16_t)(data[0] | (uint16_t)data[1] << 8);
    uint32_t bits = (uint32_t)data[0] | (uint32_t)data[1] << 8 |
                    (uint32_t)data[2] << 16 | (uint32_t)data[3] << 24;
    uint32_t exponent = (bits >> 23) & 255U;
    uint32_t fraction = bits & 0x7fffffU;
    if (exponent < 112U || (exponent == 255U && fraction)) return 0;
    int32_t sample = exponent >= 127U ? 32768 : (fraction | 0x800000U) >> (135U - exponent);
    return linux_pcm_saturate(bits >> 31 ? -sample : sample);
}

/* Caller holds linux_io_lock. Preserve fractional phase and history across
 * writes, including short writes caused by limited queue space. */
static uint32_t linux_pcm_convert(linux_device *d, const uint8_t *data,
                                  uint32_t frames, uint32_t block) {
    int16_t *queue = (int16_t *)d->pcm;
    uint32_t output = 0;
    for (uint32_t i = 0; i < frames; ++i, data += block) {
        int16_t left = linux_pcm_decode(data, d->pcm_format);
        int16_t right = d->pcm_channels == 2 ?
            linux_pcm_decode(data + block / 2U, d->pcm_format) : left;
        if (!d->pcm_have_previous || d->pcm_rate == BK_OSS_STREAM_RATE) {
            d->pcm_previous[0] = left;
            d->pcm_previous[1] = right;
            d->pcm_have_previous = true;
        }
        for (uint32_t crossing = d->pcm_rate - d->pcm_phase;
             crossing <= BK_OSS_STREAM_RATE; crossing += d->pcm_rate) {
            uint32_t index = ((d->pcm_read + d->pcm_count + output++) &
                               (BK_OSS_STEREO_FRAMES - 1U)) * 2U;
            int32_t fraction = crossing * 32768U / BK_OSS_STREAM_RATE;
            queue[index] = d->pcm_previous[0] + ((left - d->pcm_previous[0]) * fraction) / 32768;
            queue[index + 1] = d->pcm_previous[1] + ((right - d->pcm_previous[1]) * fraction) / 32768;
        }
        d->pcm_previous[0] = left;
        d->pcm_previous[1] = right;
        d->pcm_phase = (d->pcm_phase + BK_OSS_STREAM_RATE) % d->pcm_rate;
    }
    return output;
}

static void linux_pcm_stream_worker(void) {
    int16_t mixed[BK_OSS_STREAM_CHUNK * 2U];
    uint32_t consumed[128], serial[128];
    unsigned active[128];
    uint32_t interval = pit_get_frequency_hz() / 200U;
    if (!interval) interval = 1;
    uint32_t event = (uint32_t)(uintptr_t)&linux_pcm_stream_event;
    for (;;) {
        bool armed = task_event_wait_prepare(event);
        uint32_t lock = kspin_lock_irqsave(&linux_io_lock);
        uint32_t frames = 0, active_count = 0;
        for (unsigned i = 0; i < 128; ++i) {
            linux_device *d = &linux_devices[i];
            if (!d->refs || !d->pcm_stereo || !d->pcm_count) continue;
            active[active_count++] = i;
            serial[i] = d->pcm_serial;
            consumed[i] = d->pcm_count < BK_OSS_STREAM_CHUNK ? d->pcm_count : BK_OSS_STREAM_CHUNK;
            if (consumed[i] > frames) frames = consumed[i];
        }
        for (uint32_t n = 0; n < frames; ++n) {
            int32_t left = 0, right = 0;
            for (unsigned a = 0; a < active_count; ++a) {
                unsigned i = active[a];
                if (n >= consumed[i]) continue;
                linux_device *d = &linux_devices[i];
                uint32_t index = ((d->pcm_read + n) & (BK_OSS_STEREO_FRAMES - 1U)) * 2U;
                const int16_t *pcm = (const int16_t *)d->pcm;
                left += pcm[index];
                right += pcm[index + 1];
            }
            mixed[n * 2U] = linux_pcm_saturate(left);
            mixed[n * 2U + 1U] = linux_pcm_saturate(right);
        }
        kspin_unlock_irqrestore(&linux_io_lock, lock);
        if (!frames) {
            uint32_t fallback = pit_get_frequency_hz();
            if (armed) (void)task_event_wait_commit(event, fallback);
            else task_sleep(fallback);
            continue;
        }
        if (armed) task_event_wait_cancel(event);
        uint32_t end;
        if (sound_stream_write(mixed, frames, &end)) {
            uint32_t played = sound_stream_played();
            lock = kspin_lock_irqsave(&linux_io_lock);
            for (unsigned a = 0; a < active_count; ++a) {
                unsigned i = active[a];
                linux_device *d = &linux_devices[i];
                if (!d->refs || !d->pcm_stereo || d->pcm_serial != serial[i]) continue;
                uint32_t n = consumed[i];
                d->pcm_inflight = linux_pcm_pending(d, played) + n;
                d->pcm_end = end - (frames - n);
                d->pcm_read = (d->pcm_read + n) & (BK_OSS_STEREO_FRAMES - 1U);
                d->pcm_count -= n;
            }
            kspin_unlock_irqrestore(&linux_io_lock, lock);
            /* Submit the second descriptor now if the source has it ready.
             * The driver bounds how much DMA can be queued. */
            continue;
        }
        task_sleep(interval);
    }
}

static void linux_pcm_worker(void *unused UNUSED) {
    if (sound_stream_available()) {
        linux_pcm_stream_worker();
        return;
    }
    uint8_t mixed[BK_OSS_CHUNK];
    uint32_t consumed[128], serial[128];
    unsigned active[128];
    for (;;) {
        sound_poll();
        if (!sound_pcm_is_busy()) {
            uint32_t lock=kspin_lock_irqsave(&linux_io_lock);
            uint32_t frames=0,active_count=0;
            kmemset(consumed,0,sizeof(consumed));
            for(unsigned i=0;i<128;++i) {
                linux_device *d=&linux_devices[i];
                d->pcm_inflight=0;
                if(d->refs && d->kind==4 && d->pcm && d->pcm_count) {
                    active[active_count++]=i;
                    serial[i]=d->pcm_serial;
                    if(d->pcm_count>frames)frames=d->pcm_count;
                }
            }
            if(frames>BK_OSS_CHUNK)frames=BK_OSS_CHUNK;
            for(uint32_t n=0;n<frames;++n) {
                int32_t sum=0;
                for(unsigned a=0;a<active_count;++a) {
                    linux_device *d=&linux_devices[active[a]];
                    if(n<d->pcm_count)
                        sum+=(int32_t)d->pcm[(d->pcm_read+n)&(BK_OSS_QUEUE-1)]-128;
                }
                if(sum>127)sum=127;
                if(sum< -128)sum=-128;
                mixed[n]=(uint8_t)(sum+128);
            }
            for(unsigned a=0;a<active_count;++a) {
                unsigned i=active[a];
                consumed[i]=linux_devices[i].pcm_count<frames?linux_devices[i].pcm_count:frames;
            }
            kspin_unlock_irqrestore(&linux_io_lock,lock);
            if(frames && sound_play_pcm_u8(mixed,frames,44100,255)) {
                lock=kspin_lock_irqsave(&linux_io_lock);
                for(unsigned i=0;i<128;++i) {
                    linux_device *d=&linux_devices[i];
                    if(!consumed[i] || !d->refs || d->kind!=4 || !d->pcm || d->pcm_serial!=serial[i])continue;
                    uint32_t n=consumed[i];if(n>d->pcm_count)n=d->pcm_count;
                    d->pcm_read=(d->pcm_read+n)&(BK_OSS_QUEUE-1);d->pcm_count-=n;d->pcm_inflight=n;
                }
                kspin_unlock_irqrestore(&linux_io_lock,lock);
            }
        }
        task_sleep(1);
    }
}

static int32_t linux_pcm_write(linux_device *d,const uint8_t *data,uint32_t bytes) {
    if(!d->pcm || !sound_pcm_available())return -19;
    uint32_t played = d->pcm_stereo ? sound_stream_played() : 0;
    uint32_t lock=kspin_lock_irqsave(&linux_io_lock);
    uint32_t block=linux_pcm_sample_bytes(d->pcm_format)*d->pcm_channels;
    if(bytes%block) {
        kspin_unlock_irqrestore(&linux_io_lock,lock);
        return -BK_EINVAL;
    }
    if (d->pcm_stereo) {
        uint32_t available = BK_OSS_STEREO_FRAMES - d->pcm_count - linux_pcm_pending(d, played);
        uint32_t frames = bytes / block;
        uint32_t max_input = (available * d->pcm_rate) / BK_OSS_STREAM_RATE;
        if (frames > max_input) frames = max_input;
        bool wake = frames && !d->pcm_count;
        if (frames) d->pcm_count += linux_pcm_convert(d, data, frames, block);
        kspin_unlock_irqrestore(&linux_io_lock, lock);
        if (wake) (void)task_event_signal((uint32_t)(uintptr_t)&linux_pcm_stream_event);
        return frames ? (int32_t)(frames * block) : bytes ? -BK_EAGAIN : 0;
    }
    uint32_t available=BK_OSS_QUEUE-d->pcm_count-d->pcm_inflight;
    uint32_t frames=bytes/block;
    uint32_t max_input=(available*d->pcm_rate)/44100U;
    if(frames>max_input)frames=max_input;
    if(!frames) {kspin_unlock_irqrestore(&linux_io_lock,lock);return bytes?-BK_EAGAIN:0;}
    uint32_t output=(frames*44100U+d->pcm_rate-1)/d->pcm_rate;
    if(output>available)output=available;
    for(uint32_t n=0;n<output;++n) {
        uint32_t f=(n*d->pcm_rate)/44100U;
        int32_t sum=0;
        for(uint32_t ch=0;ch<d->pcm_channels;++ch) {
            uint32_t index=f*block+ch*linux_pcm_sample_bytes(d->pcm_format);
            if(d->pcm_format==BK_OSS_S16) {
                int16_t sample=(int16_t)(data[index]|(uint16_t)data[index+1]<<8);
                sum+=sample/256;
            } else if(d->pcm_format==BK_OSS_FLOAT) {
                uint32_t bits=(uint32_t)data[index]|(uint32_t)data[index+1]<<8|
                              (uint32_t)data[index+2]<<16|(uint32_t)data[index+3]<<24;
                sum+=linux_pcm_float_sample(bits);
            } else sum+=(int32_t)data[index]-128;
        }
        d->pcm[(d->pcm_read+d->pcm_count+n)&(BK_OSS_QUEUE-1)]=(uint8_t)(128+sum/(int32_t)d->pcm_channels);
    }
    d->pcm_count+=output;
    kspin_unlock_irqrestore(&linux_io_lock,lock);return frames*block;
}

static int32_t linux_oss_ioctl(linux_device *d,uint32_t request,uint32_t argument) {
    unsigned type=(request>>8)&255U,nr=request&255U;
    if(type=='X' && nr==1) {
        if(request!=0x84e05801U)return -BK_ENOTTY;
        bk_oss_sysinfo info;kmemset(&info,0,sizeof(info));
        kstrncpy(info.product,"BlesKernOS PCM",sizeof(info.product)-1);
        kstrncpy(info.version,"4.0",sizeof(info.version)-1);info.versionnum=0x040000;
        info.numaudios=sound_pcm_available()?1:0;info.numaudioengines=info.numaudios;info.numcards=info.numaudios;
        return copy_to_user((void *)argument,&info,sizeof(info))?0:-BK_EFAULT;
    }
    if(type=='X' && (nr==7 || nr==12)) {
        if(request!=(nr==7?0xc49c5807U:0xc49c580cU))return -BK_ENOTTY;
        bk_oss_audioinfo info;int32_t dev;
        if(!copy_from_user(&dev,(void *)argument,4))return -BK_EFAULT;
        if(dev!=0 && !(dev==-1 && d->kind==4))return -BK_EINVAL;
        if(!sound_pcm_available())return -19;
        kmemset(&info,0,sizeof(info));
        kstrncpy(info.name,sound_pcm_name(),sizeof(info.name)-1);
        kstrncpy(info.devnode,"/dev/dsp",sizeof(info.devnode)-1);
        info.caps=0x00020000;info.oformats=BK_OSS_U8|BK_OSS_S16|BK_OSS_FLOAT;info.enabled=1;
        info.min_rate=8000;info.max_rate=48000;info.min_channels=1;info.max_channels=2;
        info.next_play_engine=info.next_rec_engine=-1;info.latency=100000;
        return copy_to_user((void *)argument,&info,sizeof(info))?0:-BK_EFAULT;
    }
    if(type!='P' || d->kind!=4)return -BK_ENOTTY;
    uint32_t played = d->pcm_stereo ? sound_stream_played() : 0;
    uint32_t rate = d->pcm_stereo ? BK_OSS_STREAM_RATE : 44100U;
    uint32_t capacity = d->pcm_stereo ? BK_OSS_STEREO_FRAMES : BK_OSS_QUEUE;
    uint32_t fragment_hz = d->pcm_stereo ? BK_OSS_STREAM_FRAGMENT_HZ : 100U;
    if(nr==0) {
        uint32_t lock=kspin_lock_irqsave(&linux_io_lock);
        d->pcm_read=d->pcm_count=0;
        d->pcm_serial=++linux_pcm_serial;
        d->pcm_phase=0;d->pcm_have_previous=false;
        kspin_unlock_irqrestore(&linux_io_lock,lock);return 0;
    }
    if(nr==12 || nr==23) {
        if(request!=(nr==12?0x8010500cU:0x80045017U))return -BK_ENOTTY;
        uint32_t lock=kspin_lock_irqsave(&linux_io_lock);
        uint32_t block=linux_pcm_sample_bytes(d->pcm_format)*d->pcm_channels;
        uint32_t pending=d->pcm_count+linux_pcm_pending(d,played);
        uint32_t total=capacity*d->pcm_rate/rate*block;
        uint32_t free=(capacity-pending)*d->pcm_rate/rate*block;
        uint32_t fragment=(d->pcm_rate/fragment_hz)*block;
        uint32_t info[4]={free/fragment,total/fragment,fragment,free};
        kspin_unlock_irqrestore(&linux_io_lock,lock);
        if (nr==23) {
            uint32_t bytes=total-free;
            return copy_to_user((void *)argument,&bytes,sizeof(bytes))?0:-BK_EFAULT;
        }
        return copy_to_user((void *)argument,info,sizeof(info))?0:-BK_EFAULT;
    }
    int32_t value;
    if(!copy_from_user(&value,(void *)argument,4))return -BK_EFAULT;
    uint32_t lock=kspin_lock_irqsave(&linux_io_lock);
    int32_t result=0;
    if(nr==2 || nr==5 || nr==6) {
        if(d->pcm_count || linux_pcm_pending(d,played))result=-BK_EBUSY;
        else if(nr==2 && value>=8000 && value<=48000)d->pcm_rate=value;
        else if(nr==5 && (value==BK_OSS_U8 || value==BK_OSS_S16 || value==BK_OSS_FLOAT))d->pcm_format=value;
        else if(nr==6 && (value==1 || value==2))d->pcm_channels=value;
        else if(value)result=-BK_EINVAL;
        if(!result && value) {
            d->pcm_phase=0;
            d->pcm_have_previous=false;
        }
        if(nr==2)value=d->pcm_rate;
        else if(nr==5)value=d->pcm_format;
        else value=d->pcm_channels;
    } else if(nr==4)value=(d->pcm_rate/fragment_hz)*linux_pcm_sample_bytes(d->pcm_format)*d->pcm_channels;
    else if(nr==11)value=BK_OSS_U8|BK_OSS_S16|BK_OSS_FLOAT;
    else result=-BK_ENOTTY;
    kspin_unlock_irqrestore(&linux_io_lock,lock);
    if(result)return result;
    return copy_to_user((void *)argument,&value,4)?0:-BK_EFAULT;
}
