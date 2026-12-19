#include "modes/saltwake/map_atlas.hpp"
#include "modes/saltwake/map_view.hpp"
#include "view/gl_api.hpp"
#include <algorithm>
#include <cmath>

namespace curved::saltwake {
MapAtlas::MapAtlas(const Terrain &terrain) {
    constexpr int size=768;
    std::vector<unsigned char> pixels(size*size*4);
    for(int i=0;i<size*size;++i) {
        pixels[i*4]=17;pixels[i*4+1]=28;pixels[i*4+2]=41;pixels[i*4+3]=255;
    }
    for(const auto &triangle:terrain.triangles()) {
        std::array<std::array<double,2>,3> p;std::array<std::array<float,3>,3> color{};
        for(int j=0;j<3;++j) {
            const auto &node=terrain.nodes()[triangle.nodes[j]];
            const auto uv=map_coordinates(terrain,node.point);
            p[j]={uv[0]*(size-1),uv[1]*(size-1)};
            const float shade=!node.sample.water&&!node.sample.walkable?.76f:1.f;
            for(int k=0;k<3;++k)color[j][k]=node.sample.color[k]*shade;
        }
        const int x0=std::max(0,int(std::floor(std::min({p[0][0],p[1][0],p[2][0]})))),
            x1=std::min(size-1,int(std::ceil(std::max({p[0][0],p[1][0],p[2][0]})))),
            y0=std::max(0,int(std::floor(std::min({p[0][1],p[1][1],p[2][1]})))),
            y1=std::min(size-1,int(std::ceil(std::max({p[0][1],p[1][1],p[2][1]}))));
        const double den=(p[1][1]-p[2][1])*(p[0][0]-p[2][0])+(p[2][0]-p[1][0])*(p[0][1]-p[2][1]);
        if(std::abs(den)<1e-10)continue;
        for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x) {
            const double a=((p[1][1]-p[2][1])*(x-p[2][0])+(p[2][0]-p[1][0])*(y-p[2][1]))/den,
                b=((p[2][1]-p[0][1])*(x-p[2][0])+(p[0][0]-p[2][0])*(y-p[2][1]))/den;
            if(a>=-.001&&b>=-.001&&a+b<=1.001)
                for(int k=0;k<3;++k)pixels[(y*size+x)*4+k]=static_cast<unsigned char>(std::clamp(a*color[0][k]+b*color[1][k]+(1-a-b)*color[2][k],0.,1.)*255);
        }
    }
    glGenTextures(1,&texture_);glBindTexture(GL_TEXTURE_2D,texture_);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,size,size,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D,0);
}
MapAtlas::~MapAtlas(){if(texture_)glDeleteTextures(1,&texture_);}
}
