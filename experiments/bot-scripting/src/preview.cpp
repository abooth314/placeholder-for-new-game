#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "preview.hpp"
#include "runtime.hpp"
#include "sim/world.hpp"
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace curved::bots {
namespace {
struct Canvas {
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ original = nullptr;
    void *pixels = nullptr;
    unsigned width, height;
    Canvas(unsigned w, unsigned h) : width(w), height(h) {
        dc = CreateCompatibleDC(nullptr);
        BITMAPINFO info{}; info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = static_cast<LONG>(w); info.bmiHeader.biHeight = -static_cast<LONG>(h);
        info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32; info.bmiHeader.biCompression = BI_RGB;
        bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
        if (!dc || !bitmap || !pixels) throw std::runtime_error("Native preview bitmap failed");
        original = SelectObject(dc, bitmap); SetBkMode(dc, TRANSPARENT);
    }
    ~Canvas() { if (dc && original) SelectObject(dc, original); if (bitmap) DeleteObject(bitmap); if (dc) DeleteDC(dc); }
    void box(int x,int y,int w,int h,COLORREF color) {
        RECT rect{x,y,x+w,y+h}; const auto brush=CreateSolidBrush(color);FillRect(dc,&rect,brush);DeleteObject(brush);
    }
    void line(int x,int y,int a,int b,COLORREF color,int thick=1) {
        const auto pen=CreatePen(PS_SOLID,thick,color);const auto old=SelectObject(dc,pen);
        MoveToEx(dc,x,y,nullptr);LineTo(dc,a,b);SelectObject(dc,old);DeleteObject(pen);
    }
    void circle(int x,int y,int r,COLORREF color) {
        const auto brush=CreateSolidBrush(color);const auto old=SelectObject(dc,brush);
        const auto pen=SelectObject(dc,GetStockObject(NULL_PEN));Ellipse(dc,x-r,y-r,x+r,y+r);
        SelectObject(dc,pen);SelectObject(dc,old);DeleteObject(brush);
    }
    void text(int x,int y,const std::string &text,COLORREF color,int size=17) {
        const auto font=CreateFontW(-size,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
            CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,FF_SWISS,L"Segoe UI");
        const auto old=SelectObject(dc,font);SetTextColor(dc,color);
        const auto length=MultiByteToWideChar(CP_UTF8,0,text.data(),static_cast<int>(text.size()),nullptr,0);
        std::wstring wide(static_cast<std::size_t>(length),L' ');
        MultiByteToWideChar(CP_UTF8,0,text.data(),static_cast<int>(text.size()),wide.data(),length);
        TextOutW(dc,x,y,wide.data(),length);SelectObject(dc,old);DeleteObject(font);
    }
    void save(const std::filesystem::path &path) {
        GdiFlush();BITMAPFILEHEADER file{};BITMAPINFOHEADER info{};
        info.biSize=sizeof(info);info.biWidth=static_cast<LONG>(width);info.biHeight=-static_cast<LONG>(height);
        info.biPlanes=1;info.biBitCount=32;info.biCompression=BI_RGB;info.biSizeImage=width*height*4;
        file.bfType=0x4d42;file.bfOffBits=sizeof(file)+sizeof(info);file.bfSize=file.bfOffBits+info.biSizeImage;
        std::filesystem::create_directories(path.parent_path());std::ofstream out(path,std::ios::binary);
        out.write(reinterpret_cast<const char *>(&file),sizeof(file));out.write(reinterpret_cast<const char *>(&info),sizeof(info));
        out.write(static_cast<const char *>(pixels),info.biSizeImage);if(!out)throw std::runtime_error("Cannot save native preview");
    }
};
}
void render_preview(const World &world,const Runtime &runtime,const std::filesystem::path &path,unsigned width,unsigned height) {
    Canvas image(width,height); image.box(0,0,width,height,RGB(15,22,32));
    image.text(24,17,"ISOLATED BOT POLICY WORKSHOP",RGB(233,241,250),25);
    image.text(24,52,"Native simulation, editable Lua decisions | tick "+std::to_string(world.stats().ticks),RGB(151,178,199));
    const int left=24,top=98,right=static_cast<int>(width)-360,bottom=static_cast<int>(height)-54;
    image.box(left,top,right-left,bottom-top,RGB(24,36,44));
    struct Mark { Handle handle;double x,z; };
    std::vector<Mark> marks;double minx=-10,maxx=10,minz=-10,maxz=10;
    for(auto handle:world.actors()) {
        const auto *a=world.inspect(handle);const auto coordinates=world.terrain().space().fermi(a->position);
        marks.push_back({handle,coordinates[0],coordinates[1]});
        minx=std::min(minx,coordinates[0]-4);maxx=std::max(maxx,coordinates[0]+4);
        minz=std::min(minz,coordinates[1]-4);maxz=std::max(maxz,coordinates[1]+4);
    }
    const auto x=[&](double p){return left+static_cast<int>((p-minx)/(maxx-minx)*(right-left));};
    const auto y=[&](double p){return bottom-static_cast<int>((p-minz)/(maxz-minz)*(bottom-top));};
    for(int i=0;i<=10;++i){const auto px=left+(right-left)*i/10,py=top+(bottom-top)*i/10;
        image.line(px,top,px,bottom,RGB(36,51,60));image.line(left,py,right,py,RGB(36,51,60));}
    unsigned row=0;
    for(const auto &mark:marks) {
        const auto *a=world.inspect(mark.handle);const auto color=a->faction==0?RGB(83,194,229):RGB(244,143,103);
        const int px=x(mark.x),py=y(mark.z);image.circle(px+2,py+3,13,RGB(10,18,23));image.circle(px,py,11,color);
        image.line(px,py,px+static_cast<int>(std::sin(a->yaw)*18),py-static_cast<int>(std::cos(a->yaw)*18),RGB(239,249,255),2);
        image.box(px-15,py-22,30,4,RGB(57,66,70));
        image.box(px-15,py-22,static_cast<int>(30*a->values.health()/a->values.effective(Value::MaxHealth)),4,color);
        image.text(px+15,py-7,a->base,RGB(212,228,238),14);
        if(a->moving){const auto goal=world.terrain().space().fermi(a->move_goal);image.line(px,py,x(goal[0]),y(goal[1]),RGB(91,130,143));}
        const auto *d=runtime.diagnostics(mark.handle);const int panel=right+28,ry=104+static_cast<int>(row)*98;
        if(ry+85<static_cast<int>(height)-50){
            image.circle(panel+5,ry+10,5,color);image.text(panel+20,ry,a->base,RGB(226,236,245),18);
            image.text(panel,ry+25,d && !d->label.empty()?d->label:"Policy disabled",RGB(139,184,199),15);
            image.text(panel,ry+47,d?d->reason:"No decisions",RGB(191,205,215),15);
            if(d)image.text(panel,ry+67,"Plans "+std::to_string(d->plans)+" | errors "+std::to_string(d->failures),d->failures?RGB(255,139,119):RGB(128,152,170),14);
        }
        ++row;
    }
    image.text(24,static_cast<int>(height)-33,"Read-only Fermi chart preview; routes and contacts execute in the native metric.",RGB(133,158,175),15);
    image.save(path);
}
} // namespace curved::bots
