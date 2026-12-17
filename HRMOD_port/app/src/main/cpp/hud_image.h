#pragma once
#include "dds.h"

// The original full-screen overlays are 2048x1024 DXT5 without mip levels.
// Limit GPU residency even when decodeDDS cannot select a smaller mip.
inline void limitHudImage(Image& img) {
    while (img.w>1024 && img.h>1 && !(img.w&1) && !(img.h&1)) {
        const int half=img.w/2;
        for (int y=0;y<img.h/2;++y) {
            uint8_t* dst=&img.rgba[size_t(y)*half*4];
            const uint8_t* src=&img.rgba[size_t(y)*img.w*8];
            const uint8_t* below=src+img.w*4;
            for (int x=0;x<half;++x,src+=8,below+=8,dst+=4) {
                for (int c=0;c<4;++c)
                    dst[c]=uint8_t((src[c]+src[4+c]+below[c]+below[4+c]+2)/4);
            }
        }
        img.w=half; img.h/=2;
        img.rgba.resize(size_t(img.w)*img.h*4);
    }
}
