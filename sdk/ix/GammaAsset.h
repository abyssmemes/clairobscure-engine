#pragma once
#include "GammaTheme.h"
#include "GammaPublication.h"
#include "GammaHistory.h"

namespace GammaSDK {

struct Asset {
    virtual ~Asset() {history.forget(this);}
    virtual bool editingSource() const {return false;}
    virtual void changedOnDisk(const fs::path&,fs::file_time_type) {}
    virtual void unbind() {}
    virtual bool dirty() = 0;
    virtual bool save() = 0;
    virtual void inspect() = 0;
    virtual void tools() = 0;
    virtual void center() {}
    virtual const char* compilerShader() const { return nullptr; }
    virtual bool verifyEdit() = 0;

};
}
