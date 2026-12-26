#pragma once
#include "GammaAsset.h"
#include <plugins/TextEditor.h>
#include <fstream>

namespace GammaSDK {
class TextDocument final: public Asset {
    fs::path file;
    fs::file_time_type stamp;
    std::string saved;
    bool bom=false,crlf=false,changed=false;
    UINT encoding=CP_UTF8;
    bool inSource=false;
    char query[160]{};
    ::TextEditor editor;
    bool foreign=false; // a script of the game that is not in the project, only to look at
    int wantedLine=0;
    int painted=-1;

    static bool convert(const std::string& input,UINT from,UINT to,std::string& output) {
        if (input.empty()) { output.clear(); return true; }
        const int bytes=int(input.size());
        const int count=MultiByteToWideChar(from,MB_ERR_INVALID_CHARS,input.data(),bytes,nullptr,0);
        if (count<=0) return false;
        std::wstring wide(count,L'\0');
        if (MultiByteToWideChar(from,MB_ERR_INVALID_CHARS,input.data(),bytes,wide.data(),count)!=count) return false;
        const DWORD flags=to==CP_UTF8?WC_ERR_INVALID_CHARS:WC_NO_BEST_FIT_CHARS;
        BOOL replaced=FALSE;
        const auto report=to==CP_UTF8?nullptr:&replaced;
        const int size=WideCharToMultiByte(to,flags,wide.data(),count,nullptr,0,nullptr,report);
        if (size<=0 || replaced) return false;
        output.resize(size);
        return WideCharToMultiByte(to,flags,wide.data(),count,output.data(),size,nullptr,report)==size && !replaced;
    }
    std::string text() const {
        std::string value;
        auto lines=editor.GetTextLines();
        for (size_t i=0;i<lines.size();++i) {
            if (i) value+='\n';
            value+=lines[i];
        }
        return value;
    }
    void refresh() { changed=text()!=saved; }
    int column(const std::string& line,size_t stop) const {
        int n=0;
        for (size_t i=0;i<stop;++i) {
            const unsigned char c=line[i];
            if (c=='\t') n+=editor.GetTabSize()-n%editor.GetTabSize();
            else if ((c&0xc0)!=0x80) ++n;
        }
        return n;
    }
    bool findNext() {
        if (!query[0]) return false;
        const auto cursor=editor.GetCursorPosition();
        const auto lines=editor.GetTextLines();
        if (lines.empty()) return false;
        for (size_t step=0;step<=lines.size();++step) {
            const int i=int((cursor.mLine+step)%lines.size());
            const auto& line=lines[i];
            for (size_t at=line.find(query);at!=std::string::npos;at=line.find(query,at+1)) {
                const int start=column(line,at);
                if (!step && start<cursor.mColumn) continue;
                ::TextEditor::Coordinates end(i,column(line,at+strlen(query)));
                editor.SetSelection({i,start},end);
                editor.SetCursorPosition(end);
                return true;
            }
        }
        return false;
    }
public:
    std::function<void()> adopt; // makes a copy in the project
    // Puts the cursor to the line and marks it when there is something to say about it
    void jump(int line,const std::string& mark) {
        wantedLine=line;
        ::TextEditor::ErrorMarkers marks;
        if (!mark.empty()) marks[line]=mark;
        editor.SetErrorMarkers(marks);
    }
    // Text of a script from the game: no saving, all kinds of line ends
    bool look(const fs::path& name,std::string bytes) {
        file=name;
        if (bytes.find('\0')!=std::string::npos) return false;
        if (bytes.compare(0,3,"\xef\xbb\xbf")==0) bytes.erase(0,3);
        if (!convert(bytes,CP_UTF8,CP_UTF8,saved) && !convert(bytes,1251,CP_UTF8,saved)) return false;
        saved.erase(std::remove(saved.begin(),saved.end(),'\r'),saved.end());
        foreign=true;
        editor.SetLanguageDefinition(::TextEditor::LanguageDefinition::Lua());
        editor.SetShowWhitespaces(false);
        editor.SetText(saved);
        editor.SetReadOnly(true);
        return true;
    }
    static bool validName(const char* name) {
        const std::string base(name);
        return !(base.empty() || base.size()>63 || base.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_")!=std::string::npos ||
            isdigit((unsigned char)base[0]) || base=="con" || base=="aux" || base=="nul" || base=="prn" ||
            (base.size()==4 && (base.substr(0,3)=="com" || base.substr(0,3)=="lpt") && isdigit((unsigned char)base.back())));
    }
    static fs::path destination(const char* name,bool script) {
        if (!validName(name)) return {};
        const std::string base(name);
        std::error_code ec;
        auto dir=fs::current_path(ec);
        if (ec) return {};
        dir/="gamedata";
        dir/=script?"scripts":"configs";
        const auto file=dir/(base+(script?".script":".ltx"));
        if (fs::weakly_canonical(dir,ec)!=dir || ec || fs::exists(file,ec) || ec) return {};
        return file;
    }
    static fs::path create(const char* name,bool script) {
        const auto file=destination(name,script);
        if (file.empty()) return {};
        std::error_code ec;
        fs::create_directories(file.parent_path(),ec);
        if (ec || fs::canonical(file.parent_path(),ec)!=file.parent_path() || ec ||
            !publish(file,"",0,nullptr)) return {};
        return file;
    }
    static bool accepts(const fs::path& path) {
        const auto ext=path.extension().wstring();
        for (auto* allowed:{L".script",L".lua",L".ltx",L".xml",L".hlsl",L".glsl",L".json",L".txt"})
            if (!_wcsicmp(ext.c_str(),allowed)) return true;
        return false;
    }
    bool load(const fs::path& path) {
        std::error_code ec;
        file=fs::canonical(path,ec);
        if (ec || !accepts(file)) return false;
        const auto relative=file.lexically_relative(fs::current_path());
        if (relative.empty() || (*relative.begin()!="rawdata" && *relative.begin()!="gamedata")) return false;
        const auto size=fs::file_size(file,ec);
        if (ec || size>4*1024*1024 || fs::hard_link_count(file,ec)!=1 || ec) return false;
        stamp=fs::last_write_time(file,ec);
        if (ec) return false;
        std::string bytes(size_t(size),'\0');
        std::ifstream input(file,std::ios::binary);
        if (!input.read(bytes.data(),size) || bytes.find('\0')!=std::string::npos) return false;
        bom=bytes.compare(0,3,"\xef\xbb\xbf")==0;
        if (bom) bytes.erase(0,3);
        if (!convert(bytes,CP_UTF8,CP_UTF8,saved)) {
            if (bom || !convert(bytes,1251,CP_UTF8,saved)) return false;
            encoding=1251;
        }
        crlf=saved.find("\r\n")!=std::string::npos;
        for (size_t i=0;i<saved.size();++i) {
            if (saved[i]=='\r' && (i+1==saved.size() || saved[i+1]!='\n')) return false;
            if (saved[i]=='\n' && crlf && (!i || saved[i-1]!='\r')) return false;
        }
        saved.erase(std::remove(saved.begin(),saved.end(),'\r'),saved.end());
        const auto ext=file.extension().wstring();
        using Syntax=::TextEditor::LanguageDefinition;
        if (!_wcsicmp(ext.c_str(),L".script") || !_wcsicmp(ext.c_str(),L".lua")) editor.SetLanguageDefinition(Syntax::Lua());
        else if (!_wcsicmp(ext.c_str(),L".hlsl")) editor.SetLanguageDefinition(Syntax::HLSL());
        else if (!_wcsicmp(ext.c_str(),L".glsl")) editor.SetLanguageDefinition(Syntax::GLSL());
        else editor.SetColorizerEnable(false);
        editor.SetShowWhitespaces(false);
        editor.SetText(saved);
        return text()==saved;
    }
    void changedOnDisk(const fs::path& path,fs::file_time_type time) override {
        if (foreign) return;
        if (_wcsicmp(path.c_str(),file.c_str()) || time==stamp) return;
        if (dirty()) {
            Msg("! GRE reimport: text draft preserved after external edit");
            return;
        }
        TextDocument next;
        if (!next.load(path)) { Msg("! GRE reimport: invalid text file"); return; }
        const auto cursor=editor.GetCursorPosition();
        stamp=next.stamp;
        bom=next.bom;
        crlf=next.crlf;
        encoding=next.encoding;
        if (saved==next.saved) return;
        history.forget(this);
        saved.swap(next.saved);
        editor.SetText(saved);
        editor.SetCursorPosition(cursor);
        const auto clamped=editor.GetCursorPosition();
        editor.SetSelection(clamped,clamped);
        editor.SetCursorPosition(clamped);
        Msg("GRE reimport: text updated");
    }
    bool dirty() override { return changed; }
    bool save() override {
        if (foreign) return true;
        auto current=text();
        if (current==saved) { changed=false; return true; }
        std::string bytes;
        if (!convert(current,CP_UTF8,encoding,bytes)) return false;
        if (crlf) {
            std::string result;
            for (char c:bytes) {
                if (c=='\n') result+='\r';
                result+=c;
            }
            bytes.swap(result);
        }
        if (bom) bytes.insert(0,"\xef\xbb\xbf");
        std::error_code ec;
        if (bytes.size()>4*1024*1024 || fs::canonical(file,ec)!=file || ec ||
            !publish(file,bytes.data(),bytes.size(),&stamp)) return false;
        stamp=fs::last_write_time(file,ec);
        if (ec) return false;
        editor.SetErrorMarkers({});
        saved.swap(current);
        changed=false;
        return true;
    }
    void tools() override {
        ImGui::SameLine();
        if (ImGui::Button("Undo") && history.command) history.command(false);
        ImGui::SameLine();
        if (ImGui::Button("Redo") && history.command) history.command(true);
    }
    void inspect() override {
        bool spaces=editor.IsShowingWhitespaces();
        if (ImGui::Checkbox("Show whitespace",&spaces)) editor.SetShowWhitespaces(spaces);
        int width=editor.GetTabSize();
        if (ImGui::SliderInt("Tab width",&width,1,8)) editor.SetTabSize(width);
    }
    bool editingSource() const override {return inSource;}
    void track(int before) {
        const auto steps=editor.UndoPosition()-before;
        if (steps>0) history.push({History::Kind::Document,this,0,
            [this,steps,before](){
                if (editor.UndoPosition()!=before+steps) return false;
                editor.Undo(steps); refresh(); return true;
            },
            [this,steps,before](){
                if (editor.UndoPosition()!=before) return false;
                editor.Redo(steps); refresh(); return true;
            }});
    }
    void center() override {
        ImGui::PushID(this);
        if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F)) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(270);
        const bool search=ImGui::InputTextWithHint("##find","Find",query,sizeof(query),ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
        if (ImGui::Button("Next") || search) findNext();
        if (foreign && adopt) {
            ImGui::SameLine();
            if (ImGui::Button("Edit in the project")) adopt();
            ImGui::SameLine();
            ImGui::TextDisabled("This script belongs to the game, the project gets its own copy");
        }
        inSource=ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::IsItemActive() &&
            !ImGui::IsAnyItemActive();
        const auto before=editor.UndoPosition();
        auto& io=ImGui::GetIO();
        const bool ownUndo=(io.KeyCtrl && (ImGui::IsKeyDown(ImGuiKey_Z) || ImGui::IsKeyDown(ImGuiKey_Y))) ||
            (io.KeyAlt && ImGui::IsKeyDown(ImGuiKey_Backspace));
        editor.SetHandleKeyboardInputs(!ownUndo);
        if (const int now=lightTheme(); painted!=now) {
            painted=now;
            auto colors=now ? ::TextEditor::GetLightPalette() : ::TextEditor::GetDarkPalette();
            colors[size_t(::TextEditor::PaletteIndex::Background)]=ImGui::GetColorU32(ImGuiCol_WindowBg);
            editor.SetPalette(colors);
        }
        ImGui::PushFont(ImGui::GetIO().Fonts->Fonts[0],0); // letters of one width
        editor.Render("##source");
        ImGui::PopFont();
        if (wantedLine) {
            const ::TextEditor::Coordinates at(std::min(wantedLine,editor.GetTotalLines())-1,0);
            editor.SetSelection(at,at);
            editor.SetCursorPosition(at);
            wantedLine=0;
        }
        editor.SetHandleKeyboardInputs(true);
        track(before);
        if (editor.IsTextChanged()) refresh();
        ImGui::PopID();
    }
    template<class Listener>
    bool verifyConflict(Listener& watch) {
        const auto path=file.parent_path().parent_path()/"configs"/"loadscreen.ltx";
        TextDocument external;
        if (!external.load(path)) return false;
        auto publishEdit=[&](const char* value) {
            const auto before=fs::last_write_time(path);
            if (!publish(path,value,strlen(value),&before) || !watch.waitForPublication(path)) return false;
            bool called=false;
            watch.drain(false,[&](const fs::path& changed,fs::file_time_type time) {
                if (!_wcsicmp(path.c_str(),changed.c_str())) {
                    external.changedOnDisk(changed,time);
                    called=true;
                }
            });
            return called;
        };
        if (!publishEdit("[loadscreen]\n") || external.text()!="[loadscreen]\n") return false;
        external.editor.SetCursorPosition({1,0});
        external.editor.InsertText("visible = true");
        external.refresh();
        if (!external.dirty() || !publishEdit("[loadscreen]\nvisible = false\n") ||
            external.text()!="[loadscreen]\nvisible = true" || external.save()) return false;
        TextDocument disk;
        if (!disk.load(path) || disk.text()!="[loadscreen]\nvisible = false\n") return false;
        Msg("GRE text: clean reload and dirty conflict verified");
        return true;
    }
    bool verifyEdit() override {
        xr_strcpy(query,"tips_table");
        if (!findNext() || editor.GetSelectedText()!=query) return false;
        const auto before=editor.UndoPosition();
        editor.Delete();
        track(before);
        if (text()==saved || !editor.CanUndo() || !history.command) return false;
        if (!history.command(false) || text()!=saved || !editor.CanRedo()) return false;
        if (!history.command(true) || text()==saved || !history.command(false)) return false;
        if (text()!=saved) return false;
        editor.SetCursorPosition({0,0});
        editor.SetSelection({0,0},{0,0});
        editor.InsertText("-- GRE\n");
        refresh();
        return dirty();
    }
};
}
