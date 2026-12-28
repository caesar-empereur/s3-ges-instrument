#pragma once
#include <cstdint>
#include <cstdlib>

namespace dashboard {
enum class Choice { none, open, up, down, accept, cancel, consume };
struct Themes {
    uint8_t saved[3]{};
    int current=-1,preview=0;
    static int slot(int page){
        return page==6 ? 0 : page==9 ? 1 : page==10 ? 2 : -1;
    }
    int value(int page) const {
        int id=slot(page);
        return id<0 ? 0 : id==current ? preview : saved[id];
    }
    int caption() const {
        return current==2 ? 4+preview : preview ? 1+preview : current;
    }
    static Choice picker_touch(int x,int y,int dx,int dy){
        if(abs(dy)>=45 && abs(dy)>abs(dx)) return dy<0?Choice::up:Choice::down;
        if(abs(dx)>24 || abs(dy)>24) return Choice::consume;
        if(x<87 || x>=393 || y<194 || y>=286) return Choice::cancel;
        return x<164?Choice::up:x>=316?Choice::down:Choice::accept;
    }
    Choice touch(int page,int x,int y,int dx,int dy) const {
        if(slot(page)<0 || current<0) return Choice::none;
        return picker_touch(x,y,dx,dy);
    }
    void apply(int page,Choice op){
        if(op==Choice::open){
            current=slot(page);
            preview=current<0?0:saved[current];
        }else if(current>=0){
            if(op==Choice::up) preview=(preview+2)%3;
            if(op==Choice::down) preview=(preview+1)%3;
            if(op==Choice::accept) saved[current]=preview;
            if(op==Choice::cancel || op==Choice::accept) current=-1;
        }
    }
};
}
