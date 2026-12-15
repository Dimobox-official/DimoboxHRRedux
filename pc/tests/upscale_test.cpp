#include <algorithm>
#include <cassert>
#include <cstdio>
#include "../../app/src/main/cpp/dds.h"
#include "../../app/src/main/cpp/upscale_diffuse.inc"

int main() {
    size_t used=0;
    Image img;
    img.w=11; img.h=9;
    img.rgba.assign(11*9*4,255);
    for (int y=0;y<9;++y) for (int x=0;x<11;++x) {
        int k=(y*11+x)*4;
        img.rgba[k]=x<5?40:200;
        img.rgba[k+1]=y<4?30:190;
        img.rgba[k+2]=92;
    }
    img.rgba[3]=254;
    assert(!diffuse2x::apply(img,used) && img.w==11 && !used);
    img.rgba[3]=255;
    used=diffuse2x::budget-1;
    assert(!diffuse2x::apply(img,used) && img.h==9);
    used=0;
    assert(diffuse2x::apply(img,used) && used==11*9*16 && img.w==22 && img.h==18);
    for (int y=0;y<img.h;++y) for (int x=0;x<img.w;++x) {
        const auto* p=&img.rgba[(y*img.w+x)*4];
        assert(p[0]>=40 && p[0]<=200 && p[1]>=30 && p[1]<=190 && p[2]==92 && p[3]==255);
        assert(p[0]==img.rgba[x*4] && p[1]==img.rgba[y*img.w*4+1]);
    }
    // Both sides of the wrap seam should match the same transition inside the tile.
    assert(img.rgba[0]==img.rgba[9*4] && img.rgba[21*4]==img.rgba[10*4]);
    assert(img.rgba[0]==73 && img.rgba[21*4]==168);
    assert(img.rgba[1]==img.rgba[7*22*4+1]);
    std::printf("Diffuse 2x OK (%zu-bit, max %d px, %zu MiB)\n",sizeof(void*)*8,
                diffuse2x::limit,diffuse2x::budget/1024/1024);
}
