#include "../components/lib/map/map-zoom.h"
#include <cassert>
#include <cmath>
#include <initializer_list>

int main(){
    using namespace map_zoom;
    assert(limit(18,false)==17 && limit(17,true)==17);
    assert(limit(18,true)==18 && limit(19,true)==19);
    assert(limit(255,false)==17 && limit(255,true)==render_max);
    for(unsigned z=0;z<=render_max;z++){
        const int native=source(z);
        const int span=tile_span(z);
        assert(native<=19 && span>=256 && span+480<32768);
        assert(limit(z,false)==(z>17?17:z));
        // Panning and the GPS marker use display pixels. Network and cache
        // keys use source pixels. They must agree even at the date line.
        double world=std::ldexp(256.,z);
        double tiles=std::ldexp(1.,native);
        assert(tiles*span==world);
        for(double lon : {-179.99,0.,114.0579,179.99}){
            double x=(lon+180)/360.;
            double moved=x-37/world;
            assert(std::abs((x-moved)*tiles*span-37)<0.00001);
        }
    }
}
