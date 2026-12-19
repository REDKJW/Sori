#pragma once
#include "app.h"
#include <wincodec.h>
using namespace sori;
inline void capture(App& app,const Str& path,float scale,UINT width=1280,UINT height=720) {
    ComPtr<IWICImagingFactory> wic;
    check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&wic)),L"WIC");
    ComPtr<IWICBitmap> bmp;
    check(wic->CreateBitmap(width,height,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bmp),L"bitmap");
    ComPtr<ID2D1RenderTarget> target;
    auto prop=D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE);
    prop.dpiX=prop.dpiY=scale*96;
    check(app.factory->CreateWicBitmapRenderTarget(bmp.Get(),prop,&target),L"render target");
    app.attach(target.Get()); app.W=width/scale; app.H=height/scale; app.scale=scale;
    app.layout();
    target->BeginDraw();app.draw();
    check(target->EndDraw(),L"draw");
    for(auto& h:app.hits) {
        if(h.box.w<0||h.box.h<0||h.box.x<0||h.box.x+h.box.w>app.W+1||h.box.y+h.box.h>app.H+1)
            throw Error{L"out of bounds "+h.label};
    }
    app.attach(nullptr); target.Reset();
    ComPtr<IWICStream> stream;
    check(wic->CreateStream(&stream),L"stream");
    check(stream->InitializeFromFilename(path.c_str(),GENERIC_WRITE),L"save png");
    ComPtr<IWICBitmapEncoder> enc;
    ComPtr<IWICBitmapFrameEncode> frame;
    check(wic->CreateEncoder(GUID_ContainerFormatPng,nullptr,&enc),L"encoder");
    check(enc->Initialize(stream.Get(),WICBitmapEncoderNoCache),L"init encoder");
    check(enc->CreateNewFrame(&frame,nullptr),L"frame");
    check(frame->Initialize(nullptr),L"frame init");
    check(frame->WriteSource(bmp.Get(),nullptr),L"png pixels");
    check(frame->Commit(),L"commit frame");check(enc->Commit(),L"commit encoder");
}
