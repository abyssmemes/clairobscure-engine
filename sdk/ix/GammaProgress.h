#pragma once
// Per cent of the loading. The engine only tells the step it is at, how long each one took is remembered from the last
// time, so the line goes evenly from the start of the process to the first picture.
#include <map>
#include <fstream>
#include <filesystem>
#include <string>
#include <cmath>
#include <algorithm>

namespace GammaSDK {
class Progress {
    std::map<int,float> last,now; // step, seconds from the start
    std::string file;
    ULONGLONG from=0;
    int step=0;
    float best=0;
    float seconds() const { return float(GetTickCount64()-from)*.001f; }
public:
    static constexpr int Ready=999;
    bool on=false;
    void begin(const std::string& where) {
        file=where;
        last.clear();
        std::ifstream in(file);
        for (int k;in>>k;) { float t; if (in>>t) last[k]=t; }
        if (!last.count(Ready)) last={{0,0.f},{1,8.f},{2,9.f},{33,20.f},{41,21.f},{73,32.f},{Ready,40.f}};
        now={{0,0.f}};
        from=GetTickCount64();
        step=0;
        best=0;
        on=true;
    }
    void at(int n) {
        if (!on || n<=step) return;
        step=n;
        now[n]=seconds();
        if (n<Ready) return;
        on=false;
        std::error_code error;
        std::filesystem::create_directories(std::filesystem::path(file).parent_path(),error);
        std::ofstream out(file,std::ios::trunc);
        for (auto& [k,t]:now) out<<k<<' '<<t<<'\n';
    }
    // 0 to 1, never goes back and slows down when a step takes longer than before
    float share() {
        auto next=last.upper_bound(step);
        if (next==last.end()) return best;
        const float start=next==last.begin()?0.f:std::prev(next)->second,all=std::max(last[Ready],.1f);
        const float usual=std::max(next->second-start,.05f),k=(seconds()-now[step])/usual;
        const float part=k<.8f?k:1-.2f*std::exp((.8f-k)*2);
        best=std::max(best,std::min((start+usual*part)/all,.99f));
        return best;
    }
};
}
