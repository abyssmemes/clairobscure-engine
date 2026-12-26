#pragma once
// The other end of the live link of the engine (monolith/src/xrGame/GammaLive.cpp). Pieces of Lua go out, text comes
// back. Never waits: the editor thread looks once in a frame.
#include <deque>
#include <functional>
#include <string>

namespace GammaSDK {
class Link {
public:
    using Answer=std::function<void(bool ok,const std::string& text)>;
private:
    HANDLE pipe=INVALID_HANDLE_VALUE;
    std::string input,output;
    std::deque<Answer> waiting;
public:
    bool open() const { return pipe!=INVALID_HANDLE_VALUE; }
    size_t busy() const { return waiting.size(); }
    void connect(DWORD process) {
        if (open()) return;
        const auto name="\\\\.\\pipe\\clair-live-"+std::to_string(process);
        pipe=CreateFileA(name.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,0,nullptr);
        if (!open()) return;
        DWORD mode=PIPE_READMODE_BYTE|PIPE_NOWAIT;
        SetNamedPipeHandleState(pipe,&mode,nullptr,nullptr);
    }
    void close() {
        if (open()) CloseHandle(pipe);
        pipe=INVALID_HANDLE_VALUE;
        input.clear();
        output.clear();
        auto lost=std::move(waiting);
        waiting.clear();
        for (auto& answer:lost) if (answer) answer(false,"The game has stopped");
    }
    void run(const std::string& code,Answer answer={}) {
        if (!open()) { if (answer) answer(false,"The game is not running"); return; }
        const unsigned size=unsigned(code.size());
        output.append(reinterpret_cast<const char*>(&size),4);
        output+=code;
        waiting.push_back(std::move(answer));
    }
    void pump() {
        if (!open()) return;
        while (!output.empty()) {
            DWORD sent=0;
            const auto part=DWORD(std::min(output.size(),size_t(1<<16)));
            if (!WriteFile(pipe,output.data(),part,&sent,nullptr)) return close();
            if (!sent) break;
            output.erase(0,sent);
        }
        for (;;) {
            char buffer[1<<14];
            DWORD got=0;
            if (!ReadFile(pipe,buffer,sizeof(buffer),&got,nullptr)) {
                if (GetLastError()!=ERROR_NO_DATA) return close();
                break;
            }
            if (!got) break;
            input.append(buffer,got);
        }
        while (input.size()>=4 && !waiting.empty()) {
            unsigned size;
            memcpy(&size,input.data(),4);
            if (input.size()<size_t(size)+4) break;
            const auto text=input.substr(4,size);
            input.erase(0,size_t(size)+4);
            auto answer=std::move(waiting.front());
            waiting.pop_front();
            if (answer) answer(!text.empty() && text[0]=='+',text.empty()?text:text.substr(1));
        }
    }
};
}
