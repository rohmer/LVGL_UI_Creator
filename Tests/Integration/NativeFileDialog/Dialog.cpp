#include "../../../UICreator/Utils/NativeFileDialog.h"
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <utility>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <atomic>
#include <chrono>
#include <thread>
#endif
#if !defined(_WIN32) && !defined(__APPLE__)
#include <sys/stat.h>
#endif
namespace fs=std::filesystem;
using namespace NativeFileDialog;
namespace {
void Require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
struct Override {
    ShowOverride previous;
    explicit Override(ShowOverride replacement):previous(SetShowOverrideForTesting(std::move(replacement))){}
    ~Override(){SetShowOverrideForTesting(std::move(previous));}
};
void Contract() {
    const auto chosen=fs::u8path(u8"café 模型/project file.json");
    auto options=FromWindows(false,false,L"Select 模型",L"Projects\0*.json;*.pb;*.xml\0All files\0*.*\0\0",chosen,true);
    Require(options.mode==Mode::Open&&options.multiple&&options.initial==chosen,"Open mode or initial Unicode path changed");
    Require(options.title==u8"Select 模型"&&options.filters.size()==2&&options.filters[0].patterns==std::vector<std::string>{"*.json","*.pb","*.xml"}&&options.filters[1].patterns==std::vector<std::string>{"*"},"Windows filter conversion lost names or patterns");
    Require(!FromWindows(true,false,L"Save",nullptr,{},true).multiple,"Save dialog allowed multiple selection");
    auto folder=FromWindows(true,true,L"Folder",nullptr,{},true);
    Require(folder.mode==Mode::Folder&&!folder.multiple,"Folder mode did not override save/multiple selection");
    const wchar_t invalid[]={wchar_t(0xd800),0};bool rejected=false;
    try{FromWindows(false,false,invalid);}catch(const std::invalid_argument&){rejected=true;}
    Require(rejected,"Invalid Unicode dialog text was accepted");
    int owner=0,calls=0;options.owner=&owner;options.mode=Mode::Save;options.defaultExtension="json";options.initialFilter=1;
    {
        Override outer([&](const Options& captured) {
            ++calls;
            Require(captured.owner==&owner&&captured.defaultExtension=="json"&&captured.initialFilter==1&&captured.initial==chosen&&captured.mode==Mode::Save,"Native dialog lost owner, extension, filter or path options");
            return Result{Status::Selected,{chosen},{},1};
        });
        auto result=Show(options);
        Require(result.status==Status::Selected&&result.paths==std::vector<fs::path>{chosen}&&result.selectedFilter==1,"Selected native path/filter changed");
        {Override inner([](const Options&){return Result{Status::Cancelled,{},{}};});result=Show(options);Require(result.status==Status::Cancelled&&result.paths.empty()&&result.error.empty(),"Native cancellation lost its status");}
        result=Show(options);Require(result.status==Status::Selected&&calls==2,"Scoped dialog override did not restore its predecessor");
        {Override failure([](const Options&){return Result{Status::Failed,{},"native backend failed"};});result=Show(options);Require(result.status==Status::Failed&&result.error=="native backend failed","Native backend failure lost its diagnostic");}
    }
    for(int field=0;field<4;++field) {
        Options invalidOptions;const std::string nul("bad\0value",9);
        if(field==0)invalidOptions.title=nul;
        else if(field==1)invalidOptions.defaultExtension=nul;
        else if(field==2)invalidOptions.filters={{nul,{"*.json"}}};
        else invalidOptions.filters={{"Projects",{nul}}};
        const auto result=Show(invalidOptions);
        Require(result.status==Status::Failed&&result.paths.empty()&&result.error.find("NUL")!=std::string::npos,"Embedded NUL options reached a native backend");
    }
    std::cout<<"Native dialog Unicode/options/filter contract, scoped headless interception, cancellation/failure and NUL validation passed\n";
}
#ifdef _WIN32
struct SmokeOwner {
    HWND window=CreateWindowExW(0,L"STATIC",L"PanelForge native dialog test owner",WS_OVERLAPPEDWINDOW,
        0,0,320,200,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    ~SmokeOwner(){if(window)DestroyWindow(window);}
};
class CancelSmokeDialog {
    DWORD uiThread=GetCurrentThreadId(),process=GetCurrentProcessId();
    HWND owner;
    std::wstring title;
    std::atomic<bool> finished{false},matched{false};
    std::thread worker;
    static BOOL CALLBACK Cancel(HWND window,LPARAM parameter) {
        auto& test=*reinterpret_cast<CancelSmokeDialog*>(parameter);
        DWORD process=0;const auto thread=GetWindowThreadProcessId(window,&process);
        if(process!=test.process||thread!=test.uiThread||!IsWindowVisible(window))return TRUE;
        auto parent=GetWindow(window,GW_OWNER);
        while(parent&&parent!=test.owner)parent=GetWindow(parent,GW_OWNER);
        if(parent!=test.owner)return TRUE;
        const auto length=GetWindowTextLengthW(window);
        if(length<=0||static_cast<size_t>(length)!=test.title.size())return TRUE;
        std::wstring caption(size_t(length)+1,L'\0');
        if(GetWindowTextW(window,caption.data(),length+1)!=length)return TRUE;
        caption.resize(size_t(length));if(caption!=test.title)return TRUE;
        test.matched=true;
        PostMessageW(window,WM_CLOSE,0,0);
        return TRUE;
    }
public:
    CancelSmokeDialog(HWND testOwner,std::wstring expectedTitle):owner(testOwner),title(std::move(expectedTitle)),worker([this] {
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(15);
        while(!finished&&std::chrono::steady_clock::now()<deadline) {
            EnumThreadWindows(uiThread,Cancel,reinterpret_cast<LPARAM>(this));
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
        if(!finished) {
            std::cerr<<"Native dialog smoke timed out; stopping only the smoke helper process.\n"<<std::flush;
            std::_Exit(3);
        }
    }){}
    ~CancelSmokeDialog(){finished=true;if(worker.joinable())worker.join();}
    bool Matched()const{return matched;}
};
void NativeWindowsSmoke() {
    SmokeOwner owner;Require(owner.window!=nullptr,"Could not create the isolated native dialog smoke owner");
    const auto token=std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64());
    const auto root=fs::temp_directory_path()/fs::u8path("panelforge-native-dialog-smoke-"+token);
    Require(fs::create_directory(root),"Could not create an isolated native dialog smoke workspace");
    const auto source=root/fs::u8path(u8"café 模型 source.json"),destination=root/"must-not-be-created.json";
    {std::ofstream file(source,std::ios::binary);file<<"native smoke source";}
    for(const auto mode:{Mode::Open,Mode::Save}) {
        Options options;options.mode=mode;options.owner=owner.window;options.defaultExtension="json";
        options.initial=mode==Mode::Open?source:destination;
        options.title="PanelForge native dialog smoke "+token+(mode==Mode::Open?" Open":" Save");
        options.filters={{"JSON project",{"*.json"}},{"All files",{"*"}}};
        Result result;
        bool matched=false;
        {
            const auto wideTitle=std::wstring(options.title.begin(),options.title.end());
            CancelSmokeDialog cancellation(owner.window,wideTitle);
            result=Show(options);matched=cancellation.Matched();
        }
        if(result.status!=Status::Cancelled)throw std::runtime_error("Actual native file dialog did not cancel: "+result.error);
        Require(matched,"The helper did not find its own uniquely titled native dialog");
        Require(result.paths.empty()&&result.error.empty(),"Actual native cancellation returned a selected path or error");
        Require(!fs::exists(destination),"Cancelled native Save created an output file");
    }
    {std::ifstream file(source,std::ios::binary);const std::string text{std::istreambuf_iterator<char>(file),{}};Require(text=="native smoke source","Native Open changed the existing source file");}
    fs::remove(source);fs::remove(root);
    std::cout<<"Actual Windows COM Open and Save dialogs cancelled through isolated owned windows; no output was created\n";
}
#endif
#if !defined(_WIN32) && !defined(__APPLE__)
struct Environment {
    std::string name,previous;bool existed;
    Environment(const char* key,const std::string& value):name(key),existed(std::getenv(key)!=nullptr){if(existed)previous=std::getenv(key);setenv(key,value.c_str(),1);}
    ~Environment(){if(existed)setenv(name.c_str(),previous.c_str(),1);else unsetenv(name.c_str());}
};
std::string Read(const fs::path& path){std::ifstream in(path,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};}
std::vector<std::string> Arguments(const fs::path& path){const auto text=Read(path);std::vector<std::string> out;size_t start=0;while(start<text.size()){const auto end=text.find('\0',start);Require(end!=std::string::npos,"Fake backend did not receive complete argv");out.push_back(text.substr(start,end-start));start=end+1;}return out;}
bool Contains(const std::vector<std::string>& args,const std::string& value){for(const auto& argument:args)if(argument==value)return true;return false;}
#endif
}
int main(int argc,char** argv){try{
#ifdef _WIN32
    if(argc==2&&std::string(argv[1])=="--windows-native-smoke"){NativeWindowsSmoke();return 0;}
#endif
    Contract();
#if !defined(_WIN32) && !defined(__APPLE__)
    Require(argc==2,"Pass an isolated writable workspace");const auto root=fs::absolute(fs::u8path(argv[1]));fs::create_directories(root/"fake backend with spaces");
    const auto backend=root/"fake backend with spaces/zenity";const auto log=root/"arguments.bin";const auto environmentLog=root/"environment.txt";
    {std::ofstream script(backend);script<<"#!/bin/sh\nprintf '%s\\0' \"$@\" >\"$NATIVE_DIALOG_LOG\"\nprintf '%s' \"${LD_LIBRARY_PATH-unset}\" >\"$NATIVE_DIALOG_ENV_LOG\"\nif [ -n \"${NATIVE_DIALOG_ERROR-}\" ]; then printf '%s' \"$NATIVE_DIALOG_ERROR\" >&2; fi\nif [ \"${NATIVE_DIALOG_EXIT-0}\" = 0 ]; then printf '%s\\n' \"${NATIVE_DIALOG_SELECTION-}\"; fi\nexit \"${NATIVE_DIALOG_EXIT-0}\"\n";}Require(chmod(backend.c_str(),0700)==0,"Could not make fake backend executable");
    Environment search("PATH",backend.parent_path().string()),arguments("NATIVE_DIALOG_LOG",log.string()),envLog("NATIVE_DIALOG_ENV_LOG",environmentLog.string()),library("LD_LIBRARY_PATH","/private/editor libraries"),error("NATIVE_DIALOG_ERROR",""),exit("NATIVE_DIALOG_EXIT","0");
    const auto chosen=root/fs::u8path(u8"café 模型 $(touch injected); file.ngtr");{std::ofstream out(chosen);out<<"model";}
    Environment selection("NATIVE_DIALOG_SELECTION",chosen.u8string());
    auto options=FromWindows(false,false,L"Select 模型 $(touch injected);",L"Models\0*.ngtr;*.trie;*.bin\0All files\0*.*\0\0",chosen);
    auto result=Show(options);Require(result.status==Status::Selected&&result.paths==std::vector<fs::path>{chosen},"Unicode/spaced selection was changed");
    auto received=Arguments(log);Require(Contains(received,"--filename="+chosen.u8string())&&Contains(received,u8"--title=Select 模型 $(touch injected);")&&Contains(received,"--file-filter=Models | *.ngtr *.trie *.bin"),"Dialog arguments were not passed literally");
    Require(!fs::exists(root/"injected"),"A dialog argument executed through a shell");Require(Read(environmentLog)=="unset"&&std::string(std::getenv("LD_LIBRARY_PATH"))=="/private/editor libraries","Private library lookup leaked into the system dialog or changed the editor environment");
    options.mode=Mode::Save;options.multiple=true;result=Show(options);received=Arguments(log);Require(result.status==Status::Selected&&Contains(received,"--save")&&Contains(received,"--confirm-overwrite")&&!Contains(received,"--multiple"),"Save picker options are incorrect");
    options.mode=Mode::Folder;result=Show(options);Require(result.status==Status::Selected&&Contains(Arguments(log),"--directory"),"Folder picker was not requested");
    const auto second=root/"second model.trie";{std::ofstream file(second);file<<"model";}setenv("NATIVE_DIALOG_SELECTION",(chosen.u8string()+std::string(1,'\x1f')+second.u8string()).c_str(),1);
    options.mode=Mode::Open;options.multiple=true;result=Show(options);Require(result.status==Status::Selected&&result.paths==std::vector<fs::path>{chosen,second}&&Contains(Arguments(log),"--multiple"),"Multiple paths were not decoded independently");
    setenv("NATIVE_DIALOG_EXIT","1",1);result=Show(options);Require(result.status==Status::Cancelled&&result.error.empty(),"Normal dialog cancellation was reported as a failure");
    setenv("NATIVE_DIALOG_ERROR","Gtk-WARNING: cannot open display",1);result=Show(options);Require(result.status==Status::Failed&&!result.error.empty(),"Display startup failure was reported as cancellation");
    setenv("NATIVE_DIALOG_EXIT","2",1);setenv("NATIVE_DIALOG_ERROR","backend failed",1);result=Show(options);Require(result.status==Status::Failed&&result.error.find("backend failed")!=std::string::npos,"Backend failure lost its diagnostic");
    setenv("NATIVE_DIALOG_EXIT","127",1);setenv("NATIVE_DIALOG_ERROR","",1);result=Show(options);Require(result.status==Status::Failed&&result.error.find("127")!=std::string::npos,"An existing backend's exit127 was misclassified as missing");
    setenv("NATIVE_DIALOG_EXIT","0",1);setenv("NATIVE_DIALOG_SELECTION","",1);result=Show(options);Require(result.status==Status::Failed,"Empty successful selection was accepted");
    fs::rename(backend,backend.parent_path()/"disabled-zenity");result=Show(options);Require(result.status==Status::Unavailable&&result.error.find("Zenity")!=std::string::npos,"Missing backend was silently ignored");
    std::cout<<"POSIX dialog argv/UTF-8/multiple/save/folder selection, cancel/error distinction, missing backend and child library environment isolation passed\n";
#else
    (void)argc;(void)argv;
#endif
    return 0;
}catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}}
