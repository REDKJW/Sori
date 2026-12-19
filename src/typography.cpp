#include "canvas.h"
#include <dwrite_1.h>

namespace sori {
namespace {
bool hangul(wchar_t ch) {
    return (ch>=0xac00&&ch<=0xd7a3)||(ch>=0x1100&&ch<=0x11ff)||(ch>=0x3130&&ch<=0x318f)||
           (ch>=0xa960&&ch<=0xa97f)||(ch>=0xd7b0&&ch<=0xd7ff);
}
bool singleLine(IDWriteTextLayout* layout) {
    DWRITE_LINE_METRICS line{};
    UINT32 count=0;
    return SUCCEEDED(layout->GetLineMetrics(&line,1,&count))&&count==1&&!line.isTrimmed&&!line.newlineLength;
}
// Fit tracking to the space left by the unmodified text. Never introduce
// another line or an ellipsis to make room for optional spacing.
void addSpacing(IDWriteTextLayout* layout,const Str& str,float requested,float width,float size) {
    if(str.size()<2||requested<=0||!singleLine(layout)) return;
    ComPtr<IDWriteTextLayout1> spaced;
    DWRITE_TEXT_METRICS metrics{};
    if(FAILED(layout->QueryInterface(IID_PPV_ARGS(&spaced)))||FAILED(layout->GetMetrics(&metrics))) return;
    if(std::any_of(str.begin(),str.end(),hangul)) requested=min(requested,size*.15f);
    // DirectWrite clusters keep surrogate pairs and combining marks together.
    vector<DWRITE_CLUSTER_METRICS> clusters(str.size());
    UINT32 count=0;
    if(FAILED(layout->GetClusterMetrics(clusters.data(),UINT32(clusters.size()),&count))||count<2) return;
    float gap=min(requested,(width-metrics.widthIncludingTrailingWhitespace-.05f)/(count-1));
    if(gap<=0) return;
    DWRITE_TEXT_RANGE range{0,UINT32(str.size())-clusters[count-1].length};
    if(SUCCEEDED(spaced->SetCharacterSpacing(0,gap,0,range))&&
       (!singleLine(layout)||FAILED(layout->GetMetrics(&metrics))||metrics.width>width))
        spaced->SetCharacterSpacing(0,0,0,range);
}
}
ComPtr<IDWriteTextLayout> Canvas::layoutText(const Str& str,float w,float h,IDWriteTextFormat* format,float spacing) {
    ComPtr<IDWriteTextLayout> layout;
    if(FAILED(writer->CreateTextLayout(str.data(),UINT32(str.size()),format,w,h,&layout))) return {};
    addSpacing(layout.Get(),str,spacing,w,format->GetFontSize());
    return layout;
}
const Canvas::TitleLayout& Canvas::fitTitle(const Str& str,float w,float h) {
    if(cachedTitle.layout&&cachedTitle.style.lock()==skin&&cachedTitle.width==w&&
       cachedTitle.height==h&&cachedTitle.source==str) return cachedTitle;
    const auto& style=skin->typography.nowTitle;
    const int initial=style.maxSize?style.maxSize:w>320?32:w>218?25:20;
    auto shape=[&](const Str& text,int size) {
        return layoutText(text,w,h,font(size,style.weight,0,true,true));
    };
    auto fits=[&](IDWriteTextLayout* layout) {
        DWRITE_TEXT_METRICS m{};
        return layout&&SUCCEEDED(layout->GetMetrics(&m))&&m.height<=h;
    };
    // Resolve natural wrapping without tracking, then spend only the spare
    // width of a single line. Cache the final layout across playback ticks.
    Str display=str;
    int size=initial;
    auto layout=shape(display,size);
    if(!fits(layout.Get())&&size>18) {
        // A long track name must not require a layout per DIP on every resize.
        int upper=size;
        size=18;
        layout=shape(display,size);
        if(fits(layout.Get())) {
            while(size+1<upper) {
                int next=(size+upper)/2;
                auto trial=shape(display,next);
                if(fits(trial.Get())) {size=next;layout=move(trial);}
                else upper=next;
            }
        }
    }
    if(!fits(layout.Get())) {
        size_t low=0,high=display.size();
        while(low+1<high) {
            auto n=(low+high)/2;
            if(fits(shape(display.substr(0,n)+L"…",size).Get())) low=n;
            else high=n;
        }
        if(low&&IS_HIGH_SURROGATE(display[low-1])) --low;
        display=display.substr(0,low)+L"…";
        layout=shape(display,size);
    } else {
        addSpacing(layout.Get(),display,style.letterSpacing,w,float(size));
    }
    cachedTitle={skin,str,w,h,UINT32(display.size()),move(layout)};
    return cachedTitle;
}
}
