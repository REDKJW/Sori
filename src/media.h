#pragma once
#include "model.h"

namespace sori {
struct GainInfo { double db=0, peak=0; };
GainInfo trackGain(File&);
struct Metadata {
    Track* track=nullptr;
    bool wantArt=false,wantWords=false,wantGain=false;
    GainInfo gain;
    Bytes art;
    Words words;
    Id duration=0;
    void offer(Words candidate);
    size_t remaining=16*1024*1024;
    void field(Str key,Str value);
    void comment(const char* bytes,int count);
};
class OggAudio {
    struct State;
    std::unique_ptr<State> state;
public:
    int channels=0,rate=0;
    Id frames=0;
    explicit OggAudio(File&);
    ~OggAudio();
    void metadata(Metadata&);
    void seek(Id ms);
    bool read(vector<short>& samples);
};
}
