#include "../../app/src/main/cpp/view_motion.h"
#include <cassert>
#include <cstdio>

int main() {
    float dip[4]{};
    int j=0;
    for (int fps : {15,30,60,144}) {
        ViewMotion m;
        const float dt=1.f/fps;
        int contacts=0;
        for(int i=0;i<fps*10;i++) contacts+=m.advance(dt,9.f*dt,0,0,true,false,false);
        assert(contacts==44);
        for(int i=0;i<fps;i++) assert(!m.advance(dt,0,0,0,true,false,false));
        assert(m.amp<.00001f);
        assert(!m.advance(dt,1,0,0,true,false,true));
        assert(!m.advance(dt,.1f,.42f,0,false,false,false));
        m.land(.75f,false);
        for(int i=0;i<fps;i++) {
            m.advance(dt,0,0,0,true,i==0,false);
            assert(std::abs(m.drop)<.14f);
            if(i+1==fps/3) dip[j]=m.drop;
        }
        assert(std::abs(m.drop)<.001f);
        m = ViewMotion{};
        m.land(1,true);
        m.advance(dt,0,0,0,true,true,false);
        assert(m.drop==0);
        m.advance(dt,0,.4f,0,true,false,false);
        assert(m.stairs<0 && m.stairs>=-.29f);
        m.advance(dt,0,-.4f,0,true,false,false);
        assert(m.stairs>0 && m.stairs<=.075f);
        if (j) assert(std::abs(dip[j]-dip[0])<.00002f);
        j++;
        std::printf("%d Hz: %d contacts, landing OK\n",fps,contacts);
    }
}
