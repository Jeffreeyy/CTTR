#pragma once
#ifdef _WIN32
#include "race.hpp"
#include <filesystem>
#include <windows.h>

namespace cttr::online {
// Only the deterministic machine and its render surface are disposable.
// The desktop player owns the sole top-level window for the entire session.
class RaceWindow {
    HANDLE process_=nullptr;
    std::filesystem::path saves_;
public:
    std::shared_ptr<Race> link;

    bool launch(std::shared_ptr<Race> session,const std::filesystem::path& exe,
                const std::filesystem::path& disc,const std::filesystem::path& profile,
                const std::wstring& options=L"",HWND owner=nullptr) {
        namespace fs=std::filesystem;
        if (!session || process_) return false;
        const auto dir=profile/"online";
        std::error_code ec;
        fs::create_directories(dir,ec);
        if (ec) return false;
        // Only this randomly named child folder belongs to the match.
        saves_=dir/session->name;
        if (!fs::create_directory(saves_,ec)) return false;
        const auto name=saves_.filename().wstring();
        session->ownerWindow=reinterpret_cast<std::uintptr_t>(owner);
        std::wstring command=L"\""+exe.wstring()+L"\" --race "+name+
            L" --window --rtc 1700000000"
            L" --ntsc --language en --no-record --disc \""+disc.wstring()+
            L"\" --game-dir \""+dir.wstring()+L"\" --save-dir \""+saves_.wstring()+L"\" "+options;
        STARTUPINFOW start{};
        start.cb=sizeof(start);
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,
                            nullptr,nullptr,&start,&pi)) {
            fs::remove(saves_,ec);
            return false;
        }
        CloseHandle(pi.hThread);
        process_=pi.hProcess;
        link=std::move(session);
        return true;
    }

    bool exited() {
        if (!process_ || WaitForSingleObject(process_,0)!=WAIT_OBJECT_0) return false;
        DWORD code=0;
        GetExitCodeProcess(process_,&code);
        CloseHandle(process_);
        process_=nullptr;
        link->end(code?Race::failed:Race::ended);
        std::error_code ec;
        if (saves_.filename()==link->name && saves_.parent_path().filename()=="online" &&
            !std::filesystem::is_symlink(saves_,ec) && !ec)
            std::filesystem::remove_all(saves_,ec);
        return true;
    }

    ~RaceWindow() {
        if (link) link->end();
        if (process_) CloseHandle(process_);
    }
};
}
#endif
