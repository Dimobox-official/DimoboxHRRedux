// 2x separable Catmull-Rom. At 1/4 and 3/4 the exact weights are
// (-9,111,29,-3)/128 and their reverse. Clamp each pass to its two
// central samples to suppress halos. Wrap taps match GL_REPEAT.
namespace diffuse2x {
static constexpr int limit = sizeof(void*) == 4 ? 256 : 512;
static constexpr size_t budget = (sizeof(void*) == 4 ? 12u : 48u)*1024*1024;
static inline uint8_t quarter(int a, int b, int c, int d) {
    const int v = (111*b+29*c-9*a-3*d+64)/128;
    return (uint8_t)std::max(std::min(b,c),std::min(v,std::max(b,c)));
}

// Each output row pair straddles the interval between samples i and i+1.
static void stretch(const uint8_t* src, uint8_t* dst, int n, int stride) {
    for (int i=0;i<n;++i) {
        const int j=i+1==n ? 0 : i+1;
        const uint8_t* a=src+(i ? i-1:n-1)*stride;
        const uint8_t* b=src+i*stride;
        const uint8_t* c=src+j*stride;
        const uint8_t* d=src+(j+1==n ? 0:j+1)*stride;
        uint8_t* left=dst+(2*i+1)*stride;
        uint8_t* right=dst+2*j*stride;
        for (int k=0;k<stride;++k) {
            left[k]=quarter(a[k],b[k],c[k],d[k]);
            right[k]=quarter(d[k],c[k],b[k],a[k]);
        }
    }
}

static bool apply(Image& img,size_t& used) {
    const int w=img.w,h=img.h;
    if (w<8 || h<8 || w>limit || h>limit || img.rgba.size()!=size_t(w)*h*4) return false;
    // Both dimensions double, so all lower mip dimensions match the old chain.
    const size_t extra=size_t(w)*h*16;
    if (used>budget || extra>budget-used) return false;
    for (size_t i=3;i<img.rgba.size();i+=4) if (img.rgba[i]!=255) return false;
    std::vector<uint8_t> rows(extra/2), result(extra);
    for (int y=0;y<h;++y) stretch(img.rgba.data()+y*w*4,rows.data()+y*w*8,w,4);
    stretch(rows.data(),result.data(),h,w*8);
    img.rgba.swap(result); img.w*=2; img.h*=2;
    used+=extra;
    return true;
}
}
