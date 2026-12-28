// Compile with radar-data.cpp and ESP-IDF's cJSON. Optional captured adsb.lol response.
#include "radar/radar.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
int main(int argc,char **argv){
    radar::View v{};
    assert(!radar::locate("{}",v.center));
    assert(!radar::locate("{\"latitude\":-100,\"longitude\":15}",v.center));
    assert(radar::locate("{\"latitude\":22.6,\"longitude\":114.1}",v.center));
    assert(!radar::parse("{}",v,100));
    assert(!radar::parse("{\"ac\":[],\"now\":100}",v,500));
    assert(radar::parse("{\"ac\":[],\"now\":100}",v,100) && !v.count);
    const char *sample=R"({"ac":[
        {"flight":"GND","lat":22.6,"lon":114.1,"alt_baro":"ground","seen":1},
        {"flight":"OLD","lat":22.6,"lon":114.1,"seen_pos":90},
        {"flight":"FAR","lat":35,"lon":115,"seen":0},
        {"flight":"FLT01 ","lat":22.5,"lon":114.2,"gs":121,"track":90,"seen_pos":2},
        {"hex":"abcdef","lat":22.6,"lon":114.09,"seen":1}],"now":100})";
    assert(radar::parse(sample,v,101) && v.count==2);
    assert(!strcmp(v.planes[0].id,"ABCDEF") && v.planes[0].east<0);
    assert(!strcmp(v.planes[1].id,"FLT01") && v.planes[1].age==3);
    if(argc==2){
        std::ifstream f(argv[1]);
        std::string data((std::istreambuf_iterator<char>(f)),{});
        auto pos=data.find("\"now\"");
        assert(pos!=std::string::npos);
        double stamp=strtod(data.c_str()+data.find(':',pos)+1,nullptr);
        assert(radar::parse(data.c_str(),v,stamp/1000));
        printf("Aircraft within 40 km: %d\n",v.count);
        for(int i=0;i<v.count;i++) printf("%s ",v.planes[i].id);
    }
}
