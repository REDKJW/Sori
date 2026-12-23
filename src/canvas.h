#pragma once
#include "theme.h"
#include <d2d1.h>
#include <dwrite.h>
#include <cmath>
#include <tuple>

namespace sori {
struct Box {
    float x=0,y=0,w=0,h=0;
    D2D1_RECT_F rect() const {return {x,y,x+w,y+h};}
    Box inset(float d) const {return {x+d,y+d,w-d*2,h-d*2};}
    bool has(float a,float b) const {return a>=x&&b>=y&&a<x+w&&b<y+h;}
};
// Shared center crop for Direct2D and the optional text contrast sampler.
struct ImageFit {
    float scale,x,y;
    ImageFit(Box b,const Image& img):scale(max(b.w/img.w,b.h/img.h)),
        x(b.x+(b.w-img.w*scale)/2),y(b.y+(b.h-img.h*scale)/2){}
};
struct BarPaint {
    const Skin& skin;
    Part part;
    Box window,strip;
    const BarStyle& style;
    Theme palette;
    BarPaint(const Skin& s,Part p,Box bounds,Box bar):skin(s),part(p),window(bounds),strip(bar),
        style(p==Part::Header?s.header:s.player),palette(style.apply(s.colors)){}
    Theme at(Box target,bool tabHover=false) const;
};
using Pt=D2D1_POINT_2F;
struct Canvas {
    ComPtr<ID2D1Factory> factory;
    ComPtr<IDWriteFactory> writer;
    ComPtr<ID2D1RenderTarget> rt;
    ComPtr<ID2D1SolidColorBrush> brush;
    using Formats=std::map<std::tuple<int,int,int,bool>,ComPtr<IDWriteTextFormat>>;
    std::map<Str,Formats,std::less<>> fonts;
    std::map<Id,ComPtr<ID2D1Bitmap>> bitmaps;
    Style skin=builtin(true);
    Theme c=night;
    std::map<Art,ComPtr<ID2D1Bitmap>> pictures;
    static D2D1_COLOR_F rgb(Color col,float alpha=1){return D2D1::ColorF(col,alpha);}
    void init() {
        check(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,factory.GetAddressOf()),L"화면 초기화 실패");
        check(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(writer.GetAddressOf())),L"글꼴 초기화 실패");
    }
    void attach(ID2D1RenderTarget* target) {
        rt=target; bitmaps.clear(); pictures.clear(); brush.Reset();
        if(rt) check(rt->CreateSolidColorBrush(rgb(c.text),&brush),L"화면 초기화 실패");
    }
    auto pen(Color col,float a=1) { brush->SetColor(rgb(col,a)); return brush.Get(); }
    void fill(Box b,Color col,float radius=0,float alpha=1) {
        if(b.w<=0||b.h<=0) return;
        rt->FillRoundedRectangle({b.rect(),radius,radius},pen(col,alpha));
    }
    void edge(Box b,Color col,float radius=0,float thick=1) {
        rt->DrawRoundedRectangle({b.inset(thick/2).rect(),radius,radius},pen(col),thick);
    }
    float radius(Part part,Box b,float base) const {
        float requested=skin->border(part).radius;
        return min(requested<0?base:requested,min(b.w,b.h)/2);
    }
    void outline(Part part,Box b,float base=0) {
        auto border=skin->border(part);
        if(border.width<=0||b.w<=1||b.h<=1) return;
        float width=min(border.width,min(b.w,b.h)/2);
        edge(b,border.color,max(0.f,radius(part,b,base)-width/2),width);
    }
    void panel(Part part,Box b,Color color,float base,float alpha=1) {
        fill(b,color,radius(part,b,base),alpha);
        outline(part,b,base);
    }
    bool bitmap(Box b,const Art& img,ComPtr<ID2D1Bitmap>& bmp,float round,float opacity) {
        if(!img||!img->w||!img->h||b.w<=0||b.h<=0) return false;
        if(!bmp) {
            auto props=D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96,96);
            if(FAILED(rt->CreateBitmap({img->w,img->h},img->pixels.data(),img->w*4,props,&bmp))) return false;
        }
        ComPtr<ID2D1BitmapBrush> texture;
        if(FAILED(rt->CreateBitmapBrush(bmp.Get(),&texture))) return false;
        ImageFit fit(b,*img);
        texture->SetTransform(D2D1::Matrix3x2F::Scale(fit.scale,fit.scale)*
            D2D1::Matrix3x2F::Translation(fit.x,fit.y));
        texture->SetOpacity(opacity);
        rt->FillRoundedRectangle({b.rect(),round,round},texture.Get());
        return true;
    }
    bool picture(Part part,Box b,float base=0,float opacity=1) {
        auto& image=skin->picture(part);
        return image&&bitmap(b,image,pictures[image],radius(part,b,base),opacity);
    }
    void surface(Part part,Box b,Color color,float opacity=1) {
        fill(b,color,radius(part,b,0));
        picture(part,b,0,opacity);
        outline(part,b);
    }
    BarPaint paintBar(Part part,Box window,Box strip) {
        BarPaint bar(*skin,part,window,strip);
        if(part==Part::Header) {
            if(skin->headerBase) fill(strip,*skin->headerBase,radius(part,strip,0));
            picture(part,strip,0,skin->headerOpacity);
        } else {
            fill(strip,c.bar,radius(part,strip,0));
            picture(part,strip,0,skin->playerOpacity);
        }
        outline(part,strip);
        return bar;
    }
    void line(float x,float y,float x1,float y1,Color col,float stroke=1) {
        rt->DrawLine({x,y},{x1,y1},pen(col),stroke);
    }
    void circle(float x,float y,float r,Color col,float stroke=0,float a=1) {
        D2D1_ELLIPSE e{{x,y},r,r};
        if(stroke) rt->DrawEllipse(e,pen(col,a),stroke);
        else rt->FillEllipse(e,pen(col,a));
    }
    void poly(std::initializer_list<Pt> pts,Color col) {
        ComPtr<ID2D1PathGeometry> shape;
        ComPtr<ID2D1GeometrySink> sink;
        if(FAILED(factory->CreatePathGeometry(&shape))||FAILED(shape->Open(&sink))) return;
        sink->BeginFigure(*pts.begin(),D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLines(pts.begin()+1,UINT32(pts.size()-1));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED); sink->Close();
        rt->FillGeometry(shape.Get(),pen(col));
    }
    void clip(Box b) { rt->PushAxisAlignedClip(b.rect(),D2D1_ANTIALIAS_MODE_ALIASED); }
    void unclip(){ rt->PopAxisAlignedClip(); }
    IDWriteTextFormat* font(int size,int weight,int align,bool wrap=false,bool title=false) {
        // The preview and applied theme can use different families in one frame.
        const auto name=weight==0?L"Segoe Fluent Icons":title?skin->titleFamily():skin->textFamily();
        // Only the large title takes a numeric weight. Preserve existing bold and icon styles.
        if(!title&&weight) weight=weight>=600?700:400;
        auto family=fonts.find(name);
        if(family==fonts.end()) family=fonts.try_emplace(name).first;
        auto& f=family->second[{size,weight,align,wrap}];
        if(!f) {
            check(writer->CreateTextFormat(name,nullptr,weight?DWRITE_FONT_WEIGHT(weight):DWRITE_FONT_WEIGHT_NORMAL,
                DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,float(size),L"ko-kr",&f),L"글꼴 오류");
            f->SetTextAlignment(align==1?DWRITE_TEXT_ALIGNMENT_CENTER:align==2?DWRITE_TEXT_ALIGNMENT_TRAILING:DWRITE_TEXT_ALIGNMENT_LEADING);
            f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            f->SetWordWrapping(wrap?DWRITE_WORD_WRAPPING_WRAP:DWRITE_WORD_WRAPPING_NO_WRAP);
            if(!wrap && weight) {
                ComPtr<IDWriteInlineObject> ellipsis;
                writer->CreateEllipsisTrimmingSign(f.Get(),&ellipsis);
                DWRITE_TRIMMING trimStyle{DWRITE_TRIMMING_GRANULARITY_CHARACTER,0,0};
                f->SetTrimming(&trimStyle,ellipsis.Get());
            }
        }
        return f.Get();
    }
    void text(const Str& str,Box b,int size,Color col,int weight=400,int align=0,bool wrap=false) {
        if(!str.empty()&&b.w>0&&b.h>0)
            rt->DrawText(str.data(),UINT32(str.size()),font(size,weight,align,wrap),b.rect(),pen(col),D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
    struct TitleLayout {
        std::weak_ptr<const Skin> style;
        Str source;
        float width=0,height=0;
        UINT32 length=0;
        ComPtr<IDWriteTextLayout> layout;
    } cachedTitle;
    const TitleLayout& fitTitle(const Str& str,float w,float h);
    ComPtr<IDWriteTextLayout> layoutText(const Str& str,float w,float h,IDWriteTextFormat* format,float spacing=0);
    Box measuredText(const Str& str,Box b,int size,Color col,int weight=400,
                     vector<Box>* lines=nullptr,int align=0,float spacing=0) {
        if(str.empty()||b.w<=0||b.h<=0) return {};
        auto layout=layoutText(str,b.w,b.h,font(size,weight,align,lines!=nullptr),spacing);
        if(!layout) {
            text(str,b,size,col,weight,align,lines!=nullptr);
            if(lines) lines->push_back(b);
            return b;
        }
        return drawMeasured(layout.Get(),UINT32(str.size()),b,col,lines);
    }
    // Use the layout that draws the label for its input bounds as well. A short
    // second line must not claim all the space to the right of its last glyph.
    Box drawMeasured(IDWriteTextLayout* layout,UINT32 length,Box b,Color col,vector<Box>* lines) {
        rt->DrawTextLayout({b.x,b.y},layout,pen(col),D2D1_DRAW_TEXT_OPTIONS_CLIP);
        auto clipped=[&](float x,float y,float w,float h) {
            float l=max(x,b.x),top=max(y,b.y);
            return Box{l,top,max(0.f,min(b.x+b.w,x+w)-l),max(0.f,min(b.y+b.h,y+h)-top)};
        };
        DWRITE_TEXT_METRICS m{};
        layout->GetMetrics(&m);
        Box bounds=clipped(b.x+m.left,b.y+m.top,m.width,m.height);
        if(lines) {
            std::array<DWRITE_HIT_TEST_METRICS,16> ranges{};
            UINT32 count=0;
            if(SUCCEEDED(layout->HitTestTextRange(0,length,b.x,b.y,
                                                 ranges.data(),UINT32(ranges.size()),&count))&&count) {
                for(UINT32 i=0;i<count;++i) {
                    const auto& r=ranges[i];
                    lines->push_back(clipped(r.left,r.top,r.width,r.height));
                }
            } else lines->push_back(bounds);
        }
        return bounds;
    }
    float height(const Str& str,float w,int size) {
        auto layout=layoutText(str,w,100000,font(size,700,0,true));
        if(!layout) return 32;
        DWRITE_TEXT_METRICS m{};
        layout->GetMetrics(&m);
        return ceilf(m.height);
    }
    void icon(wchar_t glyph,Box b,int size,Color col) { text(Str(1,glyph),b,size,col,0,1); }
    void mediaMark(Box b);
    void headerLogo(Box b) {
        if(skin->legacyLogo||!picture(Part::Logo,b,5)) mediaMark(b);
        outline(Part::Logo,b,5);
    }
    void art(Box b,Id id,const Art& img) {
        auto r=radius(Part::Cover,b,b.w*.07f);
        if(!(img&&bitmap(b,img,bitmaps[id],r,1))&&!picture(Part::Cover,b,r)) sleeve(b,id,r);
        outline(Part::Cover,b,r);
    }
    void sleeve(Box b,Id id,float corner) {
        // Geometric sleeve for tracks without embedded artwork.
        auto x=b.x,y=b.y,s=b.w;
        constexpr Color hues[][4]={{0xb0dfd3,0xff8051,0x207972,0x123848},
            {0xffd59f,0xf56138,0xc2553e,0x693344},{0xbac7ed,0xffde88,0x7265a7,0x373f6b},{0xb9dfb7,0xfff0a6,0x489579,0x154953}};
        auto p=hues[static_cast<unsigned>(id)%4];
        // Apply the requested corners to every layer of the fallback sleeve.
        ComPtr<ID2D1RoundedRectangleGeometry> mask;
        ComPtr<ID2D1Layer> layer;
        bool clipped=corner>0 && skin->frames[size_t(Part::Cover)].has_value() &&
            SUCCEEDED(factory->CreateRoundedRectangleGeometry({b.rect(),corner,corner},&mask)) &&
            SUCCEEDED(rt->CreateLayer(nullptr,&layer));
        if(clipped) rt->PushLayer(D2D1::LayerParameters(b.rect(),mask.Get()),layer.Get());
        fill(b,p[0],clipped?0:corner);
        circle(x+s*.68f,y+s*.33f,s*.178f,p[1]);
        poly({{x,y+s*.69f},{x+s*.17f,y+s*.62f},{x+s*.43f,y+s*.46f},{x+s*.56f,y+s*.45f},
            {x+s*.8f,y+s*.54f},{x+s,y+s*.56f},{x+s,y+s*.89f},{x,y+s*.89f}},p[2]);
        fill({x,y+s*.79f,s,s*.21f},p[3],clipped?0:min(corner,s*.1f));
        poly({{x,y+s*.65f},{x+s*.25f,y+s*.66f},{x+s*.48f,y+s*.69f},{x+s*.76f,y+s*.82f},
            {x+s,y+s*.78f},{x+s,y+s*.91f},{x,y+s*.91f}},p[3]);
        if(s>120) {
            mediaMark({x+s*.085f,y+s*.08f,s*.12f,s*.12f});
            for(int i=0;i<3;++i) fill({x+s*.5f,y+s*(.86f+i*.036f),s*(.33f-i*.05f),1.5f},p[0]);
        }
        if(clipped) rt->PopLayer();
    }
    void record(float x,float y,float r) {
        for(int i=0;i<17;i++) {
            float f=r*(1.25f+i*.14f);
            float h=(.09f+.39f*fabsf(sinf(i*1.87f)))*(1-i/18.f)*r;
            for(int d:{-1,1}) fill({x+f*d-1.45f,y-h/2,2.9f,h},c.accent,1.45f,.54f-i*.024f);
        }
        circle(x,y+3,r,0x061822,0,.24f);
        circle(x,y,r,0x143f4c); circle(x,y,r-1,0x4a898b,1.5f);
        for(float j=.49f;j<.97f;j+=.07f) circle(x,y,r*j,0x33717a,1,.6f);
        circle(x,y,r*.44f,0xa4e5d5);
        circle(x+r*.14f,y-r*.14f,r*.15f,0xff8051);
        circle(x,y,r*.12f,0x143f4c); circle(x,y,r*.045f,c.accent);
        for(int d:{-1,1}) {
            float a=x+r*d*1.38f,b=y+r*d*.68f;
            poly({{a-6,b},{a-1.5f,b-1.5f},{a,b-8},{a+1.5f,b-1.5f},{a+6,b},{a+1.5f,b+1.5f},{a,b+8},{a-1.5f,b+1.5f}},c.primary);
        }
    }
};
}
