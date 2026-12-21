#pragma once
#include "GammaPublication.h"

namespace GammaSDK {

struct Asset {
    virtual ~Asset() = default;
    virtual void unbind() {}
    virtual bool dirty() = 0;
    virtual bool save() = 0;
    virtual void inspect() = 0;
    virtual void tools() = 0;
    virtual void center() {}
    virtual const char* compilerShader() const { return nullptr; }
    virtual bool verifyEdit() = 0;

    void draw() {
        if (ImGui::Begin("Asset")) inspect();
        ImGui::End();
    }
};
}
