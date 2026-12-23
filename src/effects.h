#pragma once
#include "media.h"
#include <cmath>

namespace sori {
// Two peaking biquads per channel. Delays belong to one stream only.
class Effects {
    struct Band {
        double b0=1,b1=0,b2=0,a1=0,a2=0,z1[2]{},z2[2]{};
        void tune(double rate,double hz,double db) {
            double omega=6.283185307179586*min(hz,rate*.41)/rate;
            double alpha=std::sin(omega)/(2*.75),a=std::pow(10.,db/40);
            double norm=1/(1+alpha/a);
            b0=(1+alpha*a)*norm;
            b1=a1=-2*std::cos(omega)*norm;
            b2=(1-alpha*a)*norm;
            a2=(1-alpha/a)*norm;
        }
        double sample(double x,int c) {
            double y=b0*x+z1[c];
            z1[c]=b1*x-a1*y+z2[c];
            z2[c]=b2*x-a2*y;
            return y;
        }
    };
    struct Filter {
        Band a,b;
        double gain=1;
        bool equalize=false;
        double sample(double x,int c) {
            return (equalize?b.sample(a.sample(x,c),c):x)*gain;
        }
    } current,previous;
    GainInfo tag;
    int rate,channels,active=-1,fade=0;
    void select(int mode) {
        if(mode==active) return;
        previous=current; current={};
        fade=active<0?0:rate/200;
        active=mode;
        double headroom=0;
        auto pair=[&](double hz1,double db1,double hz2,double db2) {
            current.a.tune(rate,hz1,db1);
            current.b.tune(rate,hz2,db2);
            current.equalize=true;
            headroom=max(0.,db1)+max(0.,db2);
        };
        switch(mode&7) {
        case 1: pair(95,4,260,-1); break;
        case 2: pair(950,1.5,2600,2); break;
        case 3: pair(180,-3,2800,3); break;
        case 4: pair(7500,3.5,350,-.5); break;
        case 5: pair(3200,-2,9000,-2.5); break;
        }
        double db=0;
        if(mode&8) {
            db=clamp(tag.db,-30.,tag.peak>0?6.:0.);
            if(db>0&&tag.peak>0) db=min(db,max(0.,-20*std::log10(tag.peak)));
        }
        current.gain=std::pow(10.,(db-headroom)/20);
    }
public:
    Effects(int hz,int ch,GainInfo info):tag(info),rate(hz),channels(ch){}
    void reset() { active=-1; }
    void process(const short* in,short* out,UINT32 frames,int volume,int mode) {
        select(mode);
        if(!mode&&!fade) {
            for(UINT32 i=0;i<frames*channels;++i) out[i]=short(int(in[i])*volume/100);
            return;
        }
        for(UINT32 i=0;i<frames;++i) {
            for(int c=0;c<channels;++c) {
                double x=*in++,y=current.sample(x,c);
                if(fade) y+=(previous.sample(x,c)-y)*fade/(rate/200);
                *out++=short(std::lround(clamp(y*volume/100,-32768.,32767.)));
            }
            if(fade) --fade;
        }
    }
};
}
