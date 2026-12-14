#include "../src/vulkan_layer.cpp"
#include <cstdarg>
static void expect(bool ok,const char* text) { if(!ok) { fprintf(stderr,"FAIL: %s\n",text); exit(1); } }
template<class T> static void put(void* memory,size_t offset,T value) { memcpy(static_cast<unsigned char*>(memory)+offset,&value,sizeof(value)); }
static unsigned diagnostics=0,commands=0;
static std::string consoleOutput;
static void print(const char* format,...) {
    ++diagnostics; char text[2048]; va_list args; va_start(args,format);
    vsnprintf(text,sizeof(text),format,args); va_end(args); consoleOutput+=text;
}
static void execute(const char*) { ++commands; }
struct CvarConstructorCall {
    void* object=nullptr; const char* name=nullptr; const char* description=nullptr;
    int flags=0; float minimum=0,maximum=0; const char* const* completions=nullptr; void* callback=nullptr;
    void* registeredSystem=nullptr; void* registeredObject=nullptr;
} constructorCall;
static void captureCvarConstructor(void* object,const char* name,const char*,int flags,const char* description,
    float minimum,float maximum,const char* const* completions,void* callback) {
    constructorCall={object,name,description,flags,minimum,maximum,completions,callback,nullptr,nullptr};
}
static void captureCvarRegistration(void* system,void* object) {
    constructorCall.registeredSystem=system; constructorCall.registeredObject=object;
}
static void checkNativeCvarDescriptionsAndCompletion() {
    LabCvarSystem system{0x1234,1};
    LabCvarFactory factory{reinterpret_cast<uintptr_t>(&captureCvarConstructor),reinterpret_cast<uintptr_t>(&captureCvarRegistration),1};
    auto backend=nativeLabCvarBackend(system,factory);
    for(const auto& definition:nativeLabCvarDefinitions()) {
        OwnedLabCvar owned; sprintf_s(owned.initial,"%d",definition.initial); backend.create(owned,definition);
        expect(constructorCall.object==owned.object&&constructorCall.registeredObject==owned.object&&
            reinterpret_cast<uintptr_t>(constructorCall.registeredSystem)==system.object,"native constructor and registration receive the owned cvar object");
        expect(constructorCall.name==definition.name&&constructorCall.description==definition.description&&strlen(definition.description)>10&&
            !strstr(definition.description,"toggle")&&!strchr(definition.description,';'),"each native cvar receives a useful description without injected commands");
        expect(constructorCall.minimum==definition.minimum&&constructorCall.maximum==definition.maximum&&!constructorCall.callback,"cvar bounds and default engine completion callback ABI are preserved");
        if(definition.maximum==1) {
            auto values=constructorCall.completions;
            expect(values&&!strcmp(values[0],"0")&&!strcmp(values[1],"1")&&!values[2]&&(constructorCall.flags&3)==1,
                "native binary cvar value completion offers exactly 0 and 1, never postfix toggle");
        } else expect(!constructorCall.completions&&(constructorCall.flags&3)==2,"numeric range cvars do not get binary value completion");
    }
    OwnedLabCvar owned; uintptr_t data=reinterpret_cast<uintptr_t>(owned.object)+8; put(owned.object,0,data);
    memset(owned.object+8,0x5a,104); unsigned char before[120]{}; memcpy(before,owned.object,sizeof(before));
    const auto& definition=labCvarDefinitions[0];
    expect(completeOwnedLabCvarMetadata(owned,definition),"retail-stripped metadata is restored in module-owned inline storage");
    for(size_t i=0;i<sizeof(before);++i) if(!(i>=8+56&&i<8+64)&&!(i>=8+80&&i<8+88))
        expect(before[i]==owned.object[i],"metadata restoration leaves values, flags, names, bounds and reset strings untouched");
    uintptr_t description=0,values=0; memcpy(&description,owned.object+8+56,8); memcpy(&values,owned.object+8+80,8);
    expect(description==reinterpret_cast<uintptr_t>(definition.description)&&values==reinterpret_cast<uintptr_t>(labCvarValueCompletions(definition)),"owned description and completion pointers retain stable storage");
    OwnedLabCvar foreign; put(foreign.object,0,data); unsigned char foreignBefore[120]{}; memcpy(foreignBefore,foreign.object,sizeof(foreignBefore));
    expect(!completeOwnedLabCvarMetadata(foreign,definition)&&!memcmp(foreign.object,foreignBefore,sizeof(foreignBefore)),"foreign data pointers are rejected without writing either object");
}
struct EngineFixture {
    std::unordered_map<std::string,uintptr_t> names;
    std::unordered_map<std::string,std::string> values;
    std::unordered_map<std::string,int> defaults;
    OwnedLabCvar debug;
    unsigned creates=0,writes=0;
    bool registerWorks=true,writeWorks=true;
    EngineFixture() {
        const char* name="com_debugHUD"; auto variable=reinterpret_cast<uintptr_t>(debug.object);
        put(debug.object,0,variable+8); put(debug.object,8+40,reinterpret_cast<uintptr_t>(name)); names[name]=variable; change(name,0);
    }
    void change(const char* name,int value,const char* text=nullptr) {
        auto variable=names.at(name); values[name]=text?text:std::to_string(value);
        auto* data=reinterpret_cast<void*>(variable+8);
        put(data,0,reinterpret_cast<uintptr_t>(values[name].c_str())); put(data,8,value);
    }
    int number(const char* name) { int value=-1; std::string text; expect(readLabCvarValue(WallMemory{},names.at(name),name,value,text),"fixture value ABI"); return value; }
    LabCvarBackend backend() {
        return {
            [this](const char* name) { auto found=names.find(name); return found==names.end()?uintptr_t(0):found->second; },
            [this](OwnedLabCvar& storage,const LabCvarDefinition& definition) {
                ++creates; if(!registerWorks) return;
                auto variable=reinterpret_cast<uintptr_t>(storage.object);
                put(storage.object,0,variable+8); put(storage.object,8+40,reinterpret_cast<uintptr_t>(definition.name));
                names[definition.name]=variable; defaults[definition.name]=atoi(storage.initial); change(definition.name,atoi(storage.initial));
            },
            [this](const char* name,const char* value) { ++writes; if(writeWorks) change(name,atoi(value),value); }
        };
    }
};
static LabCvarBackend transientFreezeBackend(EngineFixture& engine) {
    auto backend=engine.backend();
    const auto create=backend.create;
    backend.create=[create](OwnedLabCvar& storage,const LabCvarDefinition& definition) {
        create(storage,definition);
        put(storage.object,8+64,int(1|0x10));
        put(storage.object,8+48,reinterpret_cast<uintptr_t>(storage.initial));
        put(storage.object,8+56,uintptr_t(0));
        put(storage.object,8+80,uintptr_t(0));
    };
    return backend;
}
static void checkStateHold() {
    using namespace player11;
    HoldRegistration example;
    auto definition = example.definition();
    LabCvarSystem system{0x1234, 1};
    LabCvarFactory factory{reinterpret_cast<uintptr_t>(&captureCvarConstructor),
        reinterpret_cast<uintptr_t>(&captureCvarRegistration), 1};
    nativeLabCvarBackend(system, factory).create(example.owned, definition);
    expect(constructorCall.flags == 0x11 && !constructorCall.callback && constructorCall.minimum == 0 &&
        constructorCall.maximum == 1 && !findLabCvarDefinition(holdName), "transient hold BOOL, no archive");
    for (bool fallback : {true, false})
        visitLabConsoleCommands(fallback, [](const char* name, const char*) {
            expect(strcmp(name, holdName) != 0, "hold has no command alias or fallback collision");
        });
    EngineFixture engine;
    {
        HoldSwitch first;
        expect(first.initialize(transientFreezeBackend(engine)) && first.sample(true) == false &&
            engine.number(holdName) == 0 && engine.defaults.at(holdName) == 0, "input defaults to OFF");
        engine.change(holdName, 1);
        expect(first.sample(true) == true && engine.writes == 0, "observe user toggle only");
    }
    HoldSwitch next;
    expect(next.initialize(transientFreezeBackend(engine)) && next.sample(true) == true &&
        engine.creates == 1 && engine.defaults.at(holdName) == 0, "survives module replacement without duplication");
    const auto address = engine.names.at(holdName);
    uintptr_t description = 0, reset = 0;
    const char* const* values = nullptr;
    WallMemory memory;
    expect(memory.get(address + 64, description) && readEntityText(memory, description, 512) == holdHelp &&
        strstr(holdHelp, "0 uses") && strstr(holdHelp, "1 resumes") && strstr(holdHelp, "labplus_state_status") &&
        memory.get(address + 56, reset) && readEntityText(memory, reset, 16) == "0" &&
        memory.get(address + 88, values) && values && !strcmp(values[0], "0") &&
        !strcmp(values[1], "1") && !values[2], "bare hold query keeps help, factory default and 0/1 completion");
    expect(next.sample(false) == false && engine.writes == 1 && engine.number(holdName) == 0, "release on exit");
    engine.change(holdName, 1, "0");
    expect(!next.sample(true).has_value() && !next.registered(), "torn hold value disabled");
    engine.names[holdName] = engine.names.at("com_debugHUD");
    HoldSwitch foreign;
    expect(!foreign.initialize(transientFreezeBackend(engine)) && !foreign.sample(false).has_value() &&
        engine.writes == 1 && engine.creates == 1, "do not adopt foreign hold cvar");
    VirtualFree(reinterpret_cast<void*>(address), 0, MEM_RELEASE);
}

static void checkAiFreezeSwitchCvar(const MeathookHudApi& api) {
    expect(!findLabCvarDefinition("labplus_ai_freeze"),"freeze stays outside persisted setting definitions and aliases");
    LabCvarSystem system{0x1234,1};
    LabCvarFactory factory{reinterpret_cast<uintptr_t>(&captureCvarConstructor),reinterpret_cast<uintptr_t>(&captureCvarRegistration),1};
    OwnedLabCvar constructorStorage;
    std::memcpy(constructorStorage.initial,"0",2);
    nativeLabCvarBackend(system,factory).create(constructorStorage,aiFreezeSwitchDefinition);
    expect(constructorCall.flags==(1|0x10)&&!(constructorCall.flags&0x10000)&&constructorCall.minimum==0&&constructorCall.maximum==1&&
        constructorCall.completions&&!strcmp(constructorCall.completions[0],"0")&&!strcmp(constructorCall.completions[1],"1")&&!constructorCall.callback,
        "transient freeze uses verified native BOOL/NOCHEAT, non-archive flags, 0/1 completion and no unverified engine callback");
    EngineFixture engine;
    TransientAiFreezeCvar control;
    std::vector<int> queued;
    expect(control.initializeBackend(api,transientFreezeBackend(engine),[&](int value) { queued.push_back(value); })&&control.ready()&&
        engine.creates==1&&engine.number("labplus_ai_freeze")==0&&engine.defaults.at("labplus_ai_freeze")==0,
        "separate process-local boolean registers with default OFF and no settings/pipe transport");
    const auto variable=engine.names.at("labplus_ai_freeze");
    uintptr_t description=0,reset=0,completions=0;
    const WallMemory memory;
    expect(memory.get(variable+8+56,description)&&description==reinterpret_cast<uintptr_t>(aiFreezeSwitchDefinition.description)&&
        readEntityText(memory,description,512)==aiFreezeSwitchDefinition.description&&
        memory.get(variable+8+48,reset)&&readEntityText(memory,reset,16)=="0"&&
        memory.get(variable+8+80,completions)&&completions==reinterpret_cast<uintptr_t>(labCvarValueCompletions(aiFreezeSwitchDefinition)),
        "late-created stripped native query metadata retains the full description, default OFF and 0/1 completion in owned storage");
    expect(std::strstr(aiFreezeSwitchDefinition.description,"1 pauses AI Think and movement")&&
        std::strstr(aiFreezeSwitchDefinition.description,"0 restores captured original values")&&
        std::strstr(aiFreezeSwitchDefinition.description,"not observed success")&&
        std::strstr(aiFreezeSwitchDefinition.description,"labplus_ai_freeze_status"),
        "bare native query explains ON/OFF semantics and directs observed-state queries to the separate status command");
    control.poll(api,true);
    expect(queued.empty(),"default native freeze does not enqueue a request");
    engine.change("labplus_ai_freeze",1);
    control.poll(api,true);
    control.feedback(api,{true,false,true,false,"waiting for gameplay"},true);
    expect(queued==std::vector<int>{1}&&engine.number("labplus_ai_freeze")==1&&control.status().find("observed=no")!=std::string::npos&&
        control.status().find("pending=yes")!=std::string::npos,"native toggle feeds the request queue and preserves pending ON separately from observed state");
    control.feedback(api,{true,true,false,false,"both gates observed"},true);
    expect(control.status().find("observed=yes")!=std::string::npos,"native status reports the feature owner's observed feedback");
    engine.change("labplus_ai_freeze",0);
    control.poll(api,true);
    control.feedback(api,{false,false,true,false,"restoration pending"},true);
    expect(queued.back()==0&&engine.number("labplus_ai_freeze")==0&&control.status().find("pending=yes")!=std::string::npos,
        "native toggle OFF requests grouped release without claiming restoration complete");
    engine.change("labplus_ai_freeze",1);
    control.poll(api,true);
    control.feedback(api,{false,false,false,true,"request refused"},true);
    const auto afterRejection=queued.size();
    control.poll(api,true);
    expect(engine.number("labplus_ai_freeze")==0&&queued.size()==afterRejection&&control.status().find("failed=yes")!=std::string::npos,
        "refused ON mirrors OFF without sending a persistence request or echoing another AI request");
    engine.change("labplus_ai_freeze",1);
    control.poll(api,true);
    engine.change("labplus_ai_freeze",0);
    const auto writes=engine.writes;
    control.feedback(api,{true,false,true,false,"older ON feedback"},true);
    expect(engine.number("labplus_ai_freeze")==0&&engine.writes==writes,"newer native input is not overwritten by older feature feedback");
    control.poll(api,true);
    expect(queued.back()==0,"newer OFF is delivered on the following game callback");
    engine.change("labplus_ai_freeze",1);
    control.poll(api,false);
    control.feedback(api,{false,false,true,false,"companion closed"},false);
    expect(queued.back()==0&&engine.number("labplus_ai_freeze")==0,"companion loss resets only transient input and requests safe release");
    engine.change("labplus_ai_freeze",1);
    control.poll(api,true);
    const auto beforeForeign=engine.writes;
    engine.names["labplus_ai_freeze"]=engine.names.at("com_debugHUD");
    control.feedback(api,{false,false,true,false,"release"},true);
    expect(control.blocked()&&!control.ready()&&engine.writes==beforeForeign&&queued.back()==0,
        "foreign cvar rebinding is preserved and cannot strand the feature owner's release request");
    EngineFixture conflict;
    conflict.names["labplus_ai_freeze"]=conflict.names.at("com_debugHUD");
    TransientAiFreezeCvar foreign;
    expect(!foreign.initializeBackend(api,transientFreezeBackend(conflict),[](int) {})&&foreign.blocked()&&conflict.creates==0&&conflict.writes==0,
        "preexisting freeze cvar is never adopted, recreated or overwritten");
    EngineFixture rejected;
    TransientAiFreezeCvar failed;
    std::vector<int> refused;
    expect(failed.initializeBackend(api,transientFreezeBackend(rejected),[&](int value) { refused.push_back(value); }),"rejected setter fixture initialization");
    rejected.change("labplus_ai_freeze",1);
    failed.poll(api,true);
    rejected.writeWorks=false;
    failed.feedback(api,{false,false,false,true,"refused ON"},true);
    expect(failed.blocked()&&refused.back()==0,"failed native mirror delivery requests release rather than silently keeping AI frozen");
    EngineFixture torn;
    TransientAiFreezeCvar mismatched;
    std::vector<int> invalid;
    expect(mismatched.initializeBackend(api,transientFreezeBackend(torn),[&](int value) { invalid.push_back(value); }),"torn boolean fixture initialization");
    torn.change("labplus_ai_freeze",1,"0");
    mismatched.poll(api,true);
    expect(mismatched.blocked()&&invalid==std::vector<int>{0},"integer/string mismatch never requests ON and queues guarded restoration");
    EngineFixture changedFlags;
    TransientAiFreezeCvar unprotected;
    std::vector<int> restored;
    expect(unprotected.initializeBackend(api,transientFreezeBackend(changedFlags),[&](int value) { restored.push_back(value); }),"changed flags fixture initialization");
    put(reinterpret_cast<void*>(changedFlags.names.at("labplus_ai_freeze")),8+64,int(1));
    unprotected.poll(api,true);
    expect(unprotected.blocked()&&restored==std::vector<int>{0},"removed NOCHEAT flag invalidates the process-only boolean contract");
}
static void checkSettingsCommands(const MeathookHudApi& api,const std::wstring& ini) {
    std::unordered_set<std::string> registered;
    auto exists=[&](const char* name) { return registered.count(name)!=0; };
    auto add=[&](const char* name,const char* usage) {
        expect(usage&&*usage&&!strstr(usage,"toggle")&&registered.insert(name).second,"engine receives each completion name once with descriptive help and no postfix toggle suggestion");
    };
    expect(registerLabConsoleCommands(true,exists,add),"settings commands register when native cvar creation is unavailable");
    for(const auto& definition:labCvarDefinitions) {
        expect(registered.count(definition.name)==size_t(!definition.source),"main fallback settings register once; the managed HUD retains its own commands");
        expect(validLabArguments({definition.name}),"each setting supports a value query");
        for(int value:{definition.minimum,definition.maximum}) {
            std::vector<std::string> input{definition.name,std::to_string(value)};
            expect(validLabArguments(input)&&normalizeLabArguments(input)==std::vector<std::string>{definition.request,std::to_string(value)}&&
                validLabArguments(normalizeLabArguments(input)),"each advertised setting dispatches to a valid companion request");
        }
        for(const auto& invalid:std::vector<std::vector<std::string>>{
            {definition.name,"-1"},{definition.name,std::to_string(definition.maximum+1)},
            {definition.name,"1;quit"},{definition.name,""},{definition.name,"1","extra"}})
            expect(!validLabArguments(invalid),"fallback rejects invalid values before transport");
    }
    expect(!registered.count("labplus_command_list")&&!validLabArguments({"labplus_command_list"})&&registered.count("labplus_commands_list"),
        "only the plural list command is registered and accepted");
    expect(normalizeLabArguments({"labplus_viewer_show","1"})==std::vector<std::string>{"labplus_viewer","1"}&&
        normalizeLabArguments({"labplus_shots_show","1"})==std::vector<std::string>{"labplus_shots","1"},"viewer and shot toggles use the existing companion handlers");
    consoleOutput.clear(); printLabCommandList(api,true);
    expect(consoleOutput.find("toggle")==std::string::npos&&consoleOutput.find("Show trigger volumes.")!=std::string::npos,
        "command list describes settings instead of appending executable toggle text");
    std::istringstream help(consoleOutput); std::string line;
    while(std::getline(help,line)) expect(registered.count(line.substr(0,line.find(' ')))==1,"every help entry has an engine registration");
    consoleOutput.clear();
    expect(printLabSettingQuery(api,{"labplus_viewer_distance"},ini)&&consoleOutput==
        "\"labplus_viewer_distance\" is:\"75\"^7 default:\"40\"\n^7Maximum viewer draw distance in metres.\n",
        "query uses the exact engine two-line format with distinct current and factory defaults");
    expect(!printLabSettingQuery(api,{"labplus_viewer_show","1"},ini)&&commands==0,"set requests are not swallowed by the query handler");
    registered.clear();
    expect(registerLabConsoleCommands(false,exists,add),"audited cvar backend keeps action commands separate");
    expect(!registered.count("labplus_ai_freeze")&&registered.count("labplus_ai_freeze_status")&&
        validLabArguments({"labplus_ai_freeze_status"})&&!validLabArguments({"labplus_ai_freeze_status","1"}),
        "native freeze boolean never receives a shadowing action command; rich status is a separate zero-argument command");
    for(const auto& definition:nativeLabCvarDefinitions()) expect(!registered.count(definition.name),"canonical and short native cvars never get duplicate command registrations");
    expect(findLabCvarDefinition("labplus_viewer")&&registered.count("labplus_encounters"),"viewer supports engine toggle while the encounter-list command retains its meaning");
    for(const char* name:{"labplus_enemies","labplus_enemy_hp_bars","labplus_position","labplus_angles","labplus_timers","labplus_techs"}) {
        const auto* alias=findLabCvarDefinition(name); const auto* preferred=findLabCvarDefinition(std::string(name)+"_show");
        expect(alias&&preferred&&alias->maximum==1&&preferred->maximum==1&&!strcmp(alias->request,preferred->request),"new show names and existing short names are synchronized native binary cvars");
        expect(!registered.count(name)&&!registered.count(preferred->name),"neither binary spelling is registered as a shadowing command");
    }
    expect(normalizeLabArguments({"labplus_recording_start"})==std::vector<std::string>{"labplus_record","1"}&&
        normalizeLabArguments({"labplus_recording_stop"})==std::vector<std::string>{"labplus_record","0"}&&
        registered.count("labplus_recording_start")&&registered.count("labplus_recording_stop"),"recording has separate start and stop action commands");
    for(const char* name:{"labplus_speedometer_landing_show","labplus_speedometer_vertical_show","labplus_speedometer_sign_vertical"})
        expect(findLabCvarDefinition(name)&&findLabCvarDefinition(name)->source,"renamed speedometer cvars retain the HUD persistence path");
    for(const char* name:{"labplus_speedometer_showlanding","labplus_speedometer_showvertical","labplus_speedometer_verticalsign"})
        expect(!findLabCvarDefinition(name),"old speedometer spellings are replaced by the requested names");
    consoleOutput.clear(); printLabCommandList(api,true,true);
    expect(consoleOutput.find("toggle")==std::string::npos&&consoleOutput.find("labplus_command_list")==std::string::npos,
        "native command list contains descriptions and excludes the removed alias and toggle examples");
    for(const char* name:{"labplus_enemies","labplus_enemy_hp_bars","labplus_position","labplus_angles","labplus_timers","labplus_techs"})
        expect(consoleOutput.find(std::string(name)+"_show : ")!=std::string::npos&&consoleOutput.find(std::string(name)+" : ")==std::string::npos,
            "command list prefers the new show names rather than their short aliases");
    consoleOutput.clear(); printLabCommandList(api,false,true);
    for(const auto& definition:labCvarDefinitions) expect(consoleOutput.find(std::string(definition.name)+" : ")==std::string::npos,"unregistered native cvars are not advertised during loading or after failure");
    registered.clear(); registered.insert("labplus_viewer_show"); auto before=registered.size();
    expect(!registerLabConsoleCommands(true,exists,add)&&registered.size()==before,"name conflicts prevent all registration before any writes");
    registered.clear();
    expect(!registerLabConsoleCommands(true,exists,[](const char*,const char*) {}),"failed engine registration is detected");
    for(const auto& definition:labCvarDefinitions) if(definition.maximum==1) {
        expect(validLabArguments({definition.name,"toggle"})&&validLabArguments({definition.request,"toggle"}),"binary command fallback and aliases accept toggle");
    }
    expect(!validLabArguments({"labplus_viewer_distance","toggle"})&&!validLabArguments({"labplus_debughud_scale","toggle"})&&
        !validLabArguments({"labplus_toggle","labplus_viewer_show"}),"numeric ranges and the rejected generic wrapper are not toggle commands");
}
static void checkEveryBinaryCvar(const MeathookHudApi& api,const std::wstring& ini) {
    unsigned checked=0;
    std::unordered_set<std::string> names;
    for(const auto& definition:nativeLabCvarDefinitions()) {
        expect(names.insert(definition.name).second,"native cvar names are unique");
        if(definition.minimum!=0||definition.maximum!=1) continue;
        EngineFixture engine; LabCvarBridge bridge; std::vector<std::vector<std::string>> requests;
        expect(bridge.initializeBackend(api,engine.backend(),ini,[&](const auto& request) { requests.push_back(request); return true; }),"binary catalogue registration");
        std::unordered_map<std::string,int> before;
        for(const auto& other:nativeLabCvarDefinitions()) before[other.name]=engine.number(other.name);
        const int initial=before.at(definition.name);
        ULONGLONG now=100;
        for(int value:{1-initial,initial}) {
            const auto requestCount=requests.size();
            engine.change(definition.name,value); bridge.poll(api,true,now); now+=100;
            expect(bridge.ready()&&requests.size()==requestCount+1&&requests.back()==std::vector<std::string>{definition.request,std::to_string(value)},"every binary native name dispatches exactly one numeric companion request");
            for(const auto& other:nativeLabCvarDefinitions()) {
                int expected=!strcmp(other.request,definition.request)?value:before.at(other.name);
                expect(engine.number(other.name)==expected,"binary toggle mirrors only matching aliases and preserves every other setting");
            }
            bridge.poll(api,true,now); now+=100;
            expect(requests.size()==requestCount+1,"no alias echo while waiting for persistence");
            auto source=definition.source?(std::filesystem::path(ini).parent_path()/definition.source).wstring():ini;
            expect(WritePrivateProfileStringW(L"Viewer",definition.setting,std::to_wstring(value).c_str(),source.c_str())!=0,"persist binary main/HUD acknowledgement");
            bridge.poll(api,true,now); now+=100;
            expect(bridge.ready()&&requests.size()==requestCount+1&&engine.number(definition.name)==value,"acknowledgement preserves the toggled cvar without a repeat request");
        }
        for(const auto& other:nativeLabCvarDefinitions()) expect(engine.number(other.name)==before.at(other.name)&&engine.defaults.at(other.name)==other.initial,
            "two toggles restore the complete current catalogue without changing any factory default");
        printf("PASS: binary cvar round trip and alias isolation: %s\n",definition.name); ++checked;
    }
    expect(checked==44,"all 25 binary settings and 19 short aliases are covered");
}
static void checkCommandArgumentHelp(const MeathookHudApi& api) {
    unsigned executableRequests=0;
    auto dispatch=[&](const std::vector<std::string>& args) {
        if(validateLabConsoleInput(api,args)) ++executableRequests;
    };
    for(const auto& args:std::vector<std::vector<std::string>>{
        {"labplus_trigger_set"},{"labplus_trigger_set","idTrigger","2"},
        {"labplus_trigger_set","idTrigger;quit","0"},{"labplus_trigger_set","idTrigger","0","extra"},
        {"labplus_trigger"}}) {
        consoleOutput.clear(); dispatch(args);
        expect(consoleOutput.find(args[0]+" : ")!=std::string::npos&&consoleOutput.find("<class> <0|1>")!=std::string::npos&&
            consoleOutput.find("0=hide, 1=show")!=std::string::npos&&consoleOutput.find("invalid arguments")==std::string::npos,
            "missing/invalid trigger arguments show the exact command description and parameter syntax");
    }
    consoleOutput.clear();
    dispatch({"labplus_state_select"});
    expect(consoleOutput.find("next") != std::string::npos && consoleOutput.find("prev") != std::string::npos &&
        consoleOutput.find("<1..10>") != std::string::npos, "slot selection usage without action");
    for (auto arg : {"0", "00", "01", "11", "active", "next;quit", "-1"})
        expect(!validLabArguments({"labplus_state_select", arg}), "selection rejects malformed input");
    for (auto arg : {"next", "prev", "1", "10"})
        expect(validLabArguments({"labplus_state_select", arg}), "navigation action");
    expect(!validLabArguments({"labplus_state_select", "next", "1"}), "single selection argument");
    for (const char* name : {"labplus_state_save", "labplus_state_load"}) {
        consoleOutput.clear();
        dispatch({name});
        expect(consoleOutput.find("<1..10>") != std::string::npos && consoleOutput.find("player") != std::string::npos,
            "player state action explains its limited scope and syntax");
        dispatch({name, "1;quit"});
        expect(validLabArguments({name, "active"}) && !validLabArguments({name, "next"}) &&
            validLabArguments({name, "1"}) && validLabArguments({name, "10"}) &&
            !validLabArguments({name, "11"}) && !validLabArguments({name, "1", "2"}), "exact state slot syntax");
    }
    expect(validLabArguments({"labplus_state_status"}) && !validLabArguments({"labplus_state_status", "1"}),
        "player state status is a zero argument query");
    expect(executableRequests==0,"argument help never reaches executable dispatch");
    for(const auto& definition:labCommandDefinitions) {
        std::vector<std::string> args{definition.name};
        if(validLabArguments(args)) continue;
        consoleOutput.clear(); dispatch(args);
        expect(consoleOutput.find(std::string(definition.name)+" : ")!=std::string::npos,
            "every registered command requiring arguments explains them when called without parameters");
    }
    expect(executableRequests==0,"all missing-argument requests remain read-only");
    consoleOutput.clear(); dispatch({"labplus_markers_add"});
    expect(consoleOutput.find("<text>")!=std::string::npos,"marker commands explain their required text");
    for(const auto& args:std::vector<std::vector<std::string>>{
        {"labplus_trigger_set","idTrigger","0"},{"labplus_trigger_set","idTrigger","1"},
        {"labplus_recording_start"},{"labplus_recording_stop"},{"labplus_commands_list"}}) {
        consoleOutput.clear(); auto before=executableRequests; dispatch(args);
        expect(executableRequests==before+1&&consoleOutput.empty(),"valid parameterized commands and zero-argument actions still execute normally");
    }
    consoleOutput.clear(); dispatch({"labplus_command_list"});
    expect(consoleOutput.find("unknown command")!=std::string::npos,"removed names are not revived by argument help");
}
static void checkTriggerValueQueries(const MeathookHudApi& api,const std::wstring& ini) {
    expect(WritePrivateProfileStringW(L"TriggerClasses",L"idTrigger",L"0",ini.c_str())!=0,"isolated hidden trigger class");
    consoleOutput.clear();
    expect(validLabArguments({"labplus_trigger_set","idTrigger"})&&printLabTriggerQuery(api,{"labplus_trigger_set","idTrigger"},ini)&&consoleOutput==
        "\"labplus_trigger_set idTrigger\" is:\"0\"^7 default:\"1\"\n^7Show or hide this exact trigger class (0=hide, 1=show).\n",
        "class-only trigger query shows the current value and default using the engine format");
    expect(readHiddenTriggerClasses(ini).count("idTrigger")==1,"trigger query does not change visibility");
    expect(WritePrivateProfileStringW(L"TriggerClasses",L"idTrigger",nullptr,ini.c_str())!=0,"remove isolated class override");
    consoleOutput.clear(); expect(printLabTriggerQuery(api,{"labplus_trigger","idTrigger"},ini)&&consoleOutput.find("is:\"1\"^7 default:\"1\"")!=std::string::npos,
        "unconfigured classes report the visible default through the legacy query too");
    expect(!printLabTriggerQuery(api,{"labplus_trigger_set","idTrigger","0"},ini)&&!printLabTriggerQuery(api,{"labplus_trigger_set","idTrigger;quit"},ini),
        "value writes and invalid classes are not swallowed by the query handler");
}
static uintptr_t aiGateBinding = 0;
static unsigned aiGateWrites = 0;
static void* captureAiGateFind(void*, const char*) { return reinterpret_cast<void*>(aiGateBinding); }
static void captureAiGateSet(void*, const char* name, const char* text, int) {
    ++aiGateWrites;
    auto* variable = reinterpret_cast<void*>(aiGateBinding);
    uintptr_t data = 0; memcpy(&data, variable, sizeof(data));
    put(reinterpret_cast<void*>(data), 0, reinterpret_cast<uintptr_t>(text));
    put(reinterpret_cast<void*>(data), 8, atoi(text));
    expect(!strcmp(name, "ai_enablePhysics"), "AI gate setter addresses only the verified configuration name");
}
// Exercises the actual process-global cvar adapter against synthetic owned
// memory and captured setter callbacks. No game code/process is executed.
static void checkAiFreezeCvarAdapter() {
    auto address=[](auto& bytes) { return reinterpret_cast<uintptr_t>(bytes.data()); };
    size_t profilesChecked = 0;
    for (const auto* selected : kGameProfiles) {
        const auto& profile = *selected;
        const auto* native = aiFreezeNativeProfile(profile.timestamp, profile.imageSize);
        expect(native && native->guards && native->guardCount && native->thinkCvar && native->physicsCvar &&
            native->thinkCvar != native->physicsCvar && native->cvarVtable && native->find && native->set,
            "every supported patch has distinct audited AI consumer globals and cvar API guards");
        // Keep only this patch's addressable static globals, not a loaded retail
        // image. Each allocation is released before moving to the next profile.
        const auto imageBytes = std::max(native->thinkCvar, native->physicsCvar) + sizeof(uintptr_t);
        std::vector<unsigned char> image(imageBytes), system(64);
        auto base = address(image);
        std::vector<unsigned char> cvarData(112), thinkData(112), foreignCvar(8), foreignData(112);
        const auto variable = base + native->physicsCvar;
        put(image.data(), native->physicsCvar, address(cvarData));
        put(image.data(), native->thinkCvar, address(thinkData));
        put(cvarData.data(), 0, reinterpret_cast<uintptr_t>("1")); put(cvarData.data(), 8, 1);
        put(cvarData.data(), 40, reinterpret_cast<uintptr_t>("ai_enablePhysics"));
        put(cvarData.data(), 64, 1);
        put(thinkData.data(), 0, reinterpret_cast<uintptr_t>("1")); put(thinkData.data(), 8, 1);
        put(thinkData.data(), 40, reinterpret_cast<uintptr_t>("ai_enable"));
        put(thinkData.data(), 64, 1);
        LabCvarSystem cvarSystem{address(system), reinterpret_cast<uintptr_t>(&captureAiGateFind)};
        LabCvarFactory cvarFactory{1, 1, reinterpret_cast<uintptr_t>(&captureAiGateSet)};
        auto cvar = readAiFreezeCvarValue(WallMemory{}, base, profile, cvarSystem, "ai_enablePhysics");
        auto think = readAiFreezeCvarValue(WallMemory{}, base, profile, cvarSystem, "ai_enable");
        expect(cvar && cvar->number == 1 && cvar->variable == variable && cvar->data == address(cvarData),
            "AI gate adapter captures exact static object/data/name/value ABI");
        expect(think && think->number == 1 && think->variable == base + native->thinkCvar &&
            think->data == address(thinkData) && think->variable != cvar->variable && think->data != cvar->data,
            "Think and physics snapshots bind their own named consumer objects and data, independently on every patch");
        expect(!readAiFreezeCvarValue(WallMemory{}, base, profile, cvarSystem, "ai_enablePhysics ") &&
            !readAiFreezeCvarValue(WallMemory{}, base, profile, cvarSystem, "timescale"),
            "only the two exact audited AI names may resolve static consumer globals");
        put(thinkData.data(), 40, reinterpret_cast<uintptr_t>("ai_enablePhysics"));
        expect(!readAiFreezeCvarValue(WallMemory{}, base, profile, cvarSystem, "ai_enable"),
            "a consumer address alone cannot substitute for its exact reflected cvar name");
        put(thinkData.data(), 40, reinterpret_cast<uintptr_t>("ai_enable"));
        aiGateBinding = variable; aiGateWrites = 0;
        expect(deliverAiFreezeCvarValue(WallMemory{}, base, profile, cvarSystem, cvarFactory, "ai_enablePhysics", *cvar, "0") && aiGateWrites == 1,
            "AI gate uses the existing native SetString ABI instead of writing engine storage");
        auto disabled = readAiFreezeCvarValue(WallMemory{}, base, profile, cvarSystem, "ai_enablePhysics");
        expect(disabled && disabled->number == 0 && disabled->sameIdentity(*cvar), "AI gate setter delivery requires observed zero before readiness");
        auto untouchedThink = readAiFreezeCvarValue(WallMemory{}, base, profile, cvarSystem, "ai_enable");
        expect(untouchedThink && untouchedThink->number == 1 && untouchedThink->sameIdentity(*think),
            "physics delivery cannot alias the separate Think consumer");
        put(foreignCvar.data(), 0, address(foreignData)); put(foreignData.data(), 0, reinterpret_cast<uintptr_t>("0"));
        put(foreignData.data(), 8, 0); put(foreignData.data(), 40, reinterpret_cast<uintptr_t>("ai_enablePhysics"));
        put(foreignData.data(), 64, 1);
        // Normal duplicate registration can return a distinct canonical object
        // whose data is shared by the static consumers (verified RegisterStaticVar).
        put(foreignCvar.data(), 0, address(cvarData));
        aiGateBinding = address(foreignCvar);
        auto alias = readAiFreezeCvarValue(WallMemory{}, base, profile, cvarSystem, "ai_enablePhysics", aiGateBinding);
        expect(alias && alias->bindingSupported && alias->data == cvar->data && alias->variable != cvar->variable,
            "canonical aliases are supported only through the exact shared consumer data block");
        expect(deliverAiFreezeCvarValue(WallMemory{}, base, profile, cvarSystem, cvarFactory, "ai_enablePhysics", *alias, "1") && aiGateWrites == 2,
            "native canonical alias setter updates the same static consumer data");
        put(cvarData.data(), 8, 0); put(cvarData.data(), 0, reinterpret_cast<uintptr_t>("0"));
        put(foreignCvar.data(), 0, address(foreignData));
        aiGateBinding = address(foreignCvar);
        expect(!deliverAiFreezeCvarValue(WallMemory{}, base, profile, cvarSystem, cvarFactory, "ai_enablePhysics", *disabled, "1") && aiGateWrites == 2,
            "changed engine Find binding with same name cannot mutate a foreign object");
        auto foreign = readAiFreezeCvarValue(WallMemory{}, base, profile, cvarSystem, "ai_enablePhysics", aiGateBinding);
        expect(foreign && !foreign->bindingSupported && !foreign->sameIdentity(*disabled), "foreign binding is observable for release, never eligible as an original baseline");
        aiGateBinding = variable;
        put(cvarData.data(), 8, 1); put(cvarData.data(), 0, reinterpret_cast<uintptr_t>("1"));
        expect(!deliverAiFreezeCvarValue(WallMemory{}, base, profile, cvarSystem, cvarFactory, "ai_enablePhysics", *disabled, "1") && aiGateWrites == 2,
            "externally changed AI gate value is preserved at the final setter boundary");
        put(cvarData.data(), 8, 0); put(cvarData.data(), 0, reinterpret_cast<uintptr_t>("0"));
        put(cvarData.data(), 64, 0x10001);
        auto archived = readAiFreezeCvarValue(WallMemory{}, base, profile, cvarSystem, "ai_enablePhysics");
        expect(archived && archived->known() && !archived->bindingSupported &&
            !deliverAiFreezeCvarValue(WallMemory{}, base, profile, cvarSystem, cvarFactory, "ai_enablePhysics", *disabled, "1") && aiGateWrites == 2,
            "archive-enabled AI data remains observable but cannot receive a setter call");
        put(cvarData.data(), 64, 2);
        auto wrongType = readAiFreezeCvarValue(WallMemory{}, base, profile, cvarSystem, "ai_enablePhysics");
        expect(wrongType && wrongType->known() && !wrongType->bindingSupported &&
            !deliverAiFreezeCvarValue(WallMemory{}, base, profile, cvarSystem, cvarFactory, "ai_enablePhysics", *disabled, "1") && aiGateWrites == 2,
            "a renamed integer/nonboolean cvar cannot borrow the audited AI boolean setter path");
        put(cvarData.data(), 64, 1);
        auto flagRecovery = readAiFreezeCvarValue(WallMemory{}, base, profile, cvarSystem, "ai_enablePhysics");
        expect(flagRecovery && flagRecovery->bindingSupported,
            "native AI boolean flags need no NOCHEAT bit and recover only when nonarchive boolean binding is proven");
        auto unknown = profile;
        ++unknown.timestamp;
        std::string failure;
        expect(!aiFreezeCodeMatches(WallMemory{},base,unknown,&failure)&&failure.find("Unsupported game version")!=std::string::npos &&
            !readAiFreezeCvarValue(WallMemory{}, base, unknown, cvarSystem, "ai_enable") &&
            !readAiFreezeCvarValue(WallMemory{}, base, unknown, cvarSystem, "ai_enablePhysics") &&
            !aiFreezeCvarCodeMatches(WallMemory{}, base, unknown),
            "unsupported patch diagnostics name version before reading/calling native code");
        unknown = profile;
        ++unknown.imageSize;
        expect(!aiFreezeCodeMatches(WallMemory{},base,unknown,&failure)&&failure.find("Unsupported game version")!=std::string::npos &&
            !readAiFreezeCvarValue(WallMemory{}, base, unknown, cvarSystem, "ai_enable") &&
            !readAiFreezeCvarValue(WallMemory{}, base, unknown, cvarSystem, "ai_enablePhysics") &&
            !aiFreezeCvarCodeMatches(WallMemory{}, base, unknown),
            "a changed image size cannot borrow any supported patch's cvar globals or acquisition/release guards");
        unknown = profile;
        ++unknown.gameSystemRva;
        expect(!aiFreezeRuntimeProfile(unknown), "AI mutating adapter preserves the exact native game-system layout guard");
        unknown = profile;
        ++unknown.fingerprintRva;
        expect(!aiFreezeRuntimeProfile(unknown), "AI adapter cannot substitute another native executable fingerprint");
        std::ostringstream expectedGuard;
        expectedGuard << "RVA 0x" << std::hex << native->guards[0].rva;
        expect(!aiFreezeCodeMatches(WallMemory{},base,profile,&failure)&&failure.find(expectedGuard.str())!=std::string::npos,
            "modified native consumer diagnostics identify exact failed guard");
        printf("PASS: actual AI cvar adapter static/Think/physics/alias/foreign/diagnostic boundaries: %s\n", profile.name);
        ++profilesChecked;
    }
    expect(profilesChecked == std::size(kGameProfiles), "AI adapter fixture covers every configured native profile");
    GraphType schema;
    schema.complete = true; schema.size = 0x10000;
    schema.fields.push_back({"flameBelchNextUseTime", "idTypesafeTime < long long , gameTimeUnique_t , 999960 >", "", 0x6628, 8});
    for (uint32_t offset : {0x6628u, 0x6c28u, 0x6f58u, 0x71d0u, 0x71e8u, 0x72a8u, 0x72c0u, 0x7300u}) {
        schema.fields[0].offset = offset;
        expect(aiFreezeClockOffset(schema) == offset, "acquisition clock accepts the exact reflected field instead of a retail-1.1 offset");
    }
    schema.fields[0].offset = UINT32_MAX;
    expect(!aiFreezeClockOffset(schema), "clock field arithmetic is widened before bounds validation");
    schema.fields[0].offset = schema.size - 7;
    expect(!aiFreezeClockOffset(schema), "clock field cannot cross the reflected player size");
    schema.fields[0].offset = 0x6628;
    schema.fields[0].type = "idTypesafeTime < long long , realTimeUnique_t , 999960 >";
    expect(!aiFreezeClockOffset(schema), "real-time fields cannot authorize gameplay acquisition");
    schema.fields[0].type = "idTypesafeTime < long long , gameTimeUnique_t , 1000000 >";
    expect(!aiFreezeClockOffset(schema), "another tick frequency cannot borrow the audited game-clock domain");
    schema.fields[0].type = "idTypesafeTime < long long , gameTimeUnique_t , 999960 >";
    schema.fields[0].ops = "*";
    expect(!aiFreezeClockOffset(schema), "pointer timer fields are not inline gameplay clock evidence");
    schema.fields[0].ops.clear(); schema.fields[0].size = 4;
    expect(!aiFreezeClockOffset(schema), "truncated timer fields cannot authorize acquisition");
    schema.fields[0].size = 8; schema.complete = false;
    expect(!aiFreezeClockOffset(schema), "incomplete reflection remains unavailable");
    schema.complete = true; schema.size = 0x200001;
    expect(!aiFreezeClockOffset(schema), "oversized player reflection is not trusted");
    schema.size = 0;
    expect(!aiFreezeClockOffset(schema), "empty player reflection is not trusted");
    schema.size = 0x10000; schema.fields.clear();
    expect(!aiFreezeClockOffset(schema), "missing clock field cannot be replaced with a guessed offset");
    puts("PASS: native AI adapter on all supported profiles and bounded reflected acquisition-clock selection (synthetic memory only)");
}
static void checkSlotNavigation(const MeathookHudApi& api) {
    PlayerSlotNavigation nav;
    PlayerStateSession session;
    expect(nav.active() == 1 && nav.select("prev", 100) == 10, "select wraps backwards from slot one");
    auto save = parsePlayerStateAction({"labplus_state_save", "active"}, nav.active());
    expect(save && session.request(*save) && nav.select("next", 101) == 1, "next wraps to one");
    const auto fixed = session.take();
    expect(fixed && fixed->slot == 10 && fixed->action == PlayerAction::Save,
        "change after enqueue never redirects a save");
    session.finish("");
    expect(nav.select("7", 102) == 7 && !nav.select("0", 103) && nav.active() == 7, "invalid target preserved");
    auto load = parsePlayerStateAction({"labplus_state_load", "active"}, nav.active());
    auto direct = parsePlayerStateAction({"labplus_state_load", "2"}, nav.active());
    expect(load && load->slot == 7 && direct && direct->slot == 2 && nav.active() == 7,
        "direct binds independent of the selected slot");
    nav.frame(&api, true, 104);
    auto frame = debugHudStack().snapshot();
    expect(frame && frame->rows.size() == 1 && frame->rows.front().text.find("7 / 10") != std::string::npos,
        "show selected slot briefly");
    nav.frame(&api, true, 1902);
    expect(debugHudStack().snapshot()->rows.empty() && nav.active() == 7, "notice expires without changing selection");
    nav.select("next", 2000);
    nav.frame(&api, true, 2001);
    nav.frame(&api, false, 2002);
    expect(debugHudStack().snapshot()->rows.empty() && nav.active() == 1, "shutdown clears transient selection");
}
int main() {
    checkAiFreezeCvarAdapter();
    MeathookHudApi api{}; api.consolePrint=print; api.executeCommand=execute;
    checkSlotNavigation(api);
    checkNativeCvarDescriptionsAndCompletion();
    checkAiFreezeSwitchCvar(api);
    checkStateHold();
    auto temporary=std::filesystem::temp_directory_path()/(L"labplus-Cvar-Test-"+std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directories(temporary); auto ini=(temporary/L"viewer.ini").wstring();
    auto setSaved=[&](const wchar_t* key,const wchar_t* value) { expect(WritePrivateProfileStringW(L"Viewer",key,value,ini.c_str())!=0,"isolated saved setting"); };
    setSaved(L"ShowResearchPath",L"1"); setSaved(L"Distance",L"75");
    std::filesystem::create_directories(temporary/L"hud");
    auto hudIni=(temporary/L"hud"/L"console.ini").wstring();
    expect(WritePrivateProfileStringW(L"Viewer",L"VerticalShowSign",L"0",hudIni.c_str())!=0,"isolated HUD console setting");
    checkSettingsCommands(api,ini);
    checkCommandArgumentHelp(api);
    checkTriggerValueQueries(api,ini);
    checkEveryBinaryCvar(api,ini);
    EngineFixture engine; LabCvarBridge bridge; std::vector<std::vector<std::string>> requests;
    expect(bridge.initializeBackend(api,engine.backend(),ini,[&](const auto& request) { requests.push_back(request); return true; }),"native creation registers all owned variables");
    expect(engine.creates==nativeLabCvarDefinitions().size()&&engine.number("labplus_path_show")==1&&engine.number("labplus_viewer_distance")==75&&
        engine.number("labplus_player_show")==0&&engine.number("labplus_attempts_show")==1&&
        engine.number("labplus_speedometer_sign_vertical")==0&&commands==0,"initialization uses main and HUD saved values and sends no console commands");
    expect(engine.defaults.at("labplus_viewer_distance")==40&&engine.defaults.at("labplus_speedometer_sign_vertical")==1,
        "native reset/default strings retain factory values while saved current values are restored");
    unsigned initializationWrites=engine.writes;
    for(ULONGLONG time=100;time<1000;time+=100) bridge.poll(api,true,time);
    expect(engine.writes==initializationWrites&&requests.empty(),"unchanged settings cause no writes or console spam");
    setSaved(L"ShowResearchPath",L"0"); bridge.poll(api,true,1000);
    expect(engine.number("labplus_path_show")==0&&engine.number("labplus_path")==0&&engine.writes==initializationWrites+2&&requests.empty()&&
        engine.defaults.at("labplus_path_show")==1&&engine.defaults.at("labplus_path")==1,"UI changes update canonical and short current values without changing either default");
    engine.change("labplus_path_show",1); bridge.poll(api,true,1100);
    expect(requests.size()==1&&requests.back()==std::vector<std::string>{"labplus_path","1"},"console cvar changes reach the injected companion transport");
    setSaved(L"ShowResearchPath",L"1"); bridge.poll(api,true,1200); unsigned acknowledged=engine.writes;
    bridge.poll(api,true,4000); expect(engine.writes==acknowledged,"acknowledged changes do not time out or repeat");
    engine.change("labplus_path_show",0); bridge.poll(api,false,4100);
    expect(engine.number("labplus_path_show")==1&&requests.size()==1,"closed companion changes are restored without sending a request");
    engine.change("labplus_path_show",0); bridge.poll(api,true,4200); // reopening restores saved values
    expect(engine.number("labplus_path_show")==1,"reopening restores saved state");
    engine.change("labplus_path_show",0); bridge.poll(api,true,4300); bridge.poll(api,true,6500);
    expect(engine.number("labplus_path_show")==1,"unacknowledged console changes are restored after timeout");
    engine.writeWorks=false; setSaved(L"ShowResearchPath",L"0"); bridge.poll(api,true,6600);
    expect(bridge.blocked()&&!bridge.ready(),"failed native writes block further synchronization");
    unsigned failedWrites=engine.writes,failedDiagnostics=diagnostics;
    for(ULONGLONG time=6700;time<10000;time+=100) bridge.poll(api,true,time);
    expect(engine.writes==failedWrites&&diagnostics==failedDiagnostics&&commands==0,"failed updates are not retried on every poll");

    EngineFixture aliases; LabCvarBridge aliasBridge; std::vector<std::vector<std::string>> aliasRequests;
    expect(aliasBridge.initializeBackend(api,aliases.backend(),ini,[&](const auto& request) { aliasRequests.push_back(request); return true; }),"short names register as native cvars");
    aliases.change("labplus_viewer",1); aliasBridge.poll(api,true,100);
    expect(aliasRequests==std::vector<std::vector<std::string>>{{"labplus_viewer","1"}}&&
        aliases.number("labplus_viewer_show")==1&&aliases.number("labplus_viewer")==1,"toggle through the short name dispatches once and updates the canonical cvar");
    aliasBridge.poll(api,true,200);
    expect(aliasRequests.size()==1,"mirroring does not echo another companion request before acknowledgement");
    aliases.change("labplus_viewer_show",0); aliasBridge.poll(api,true,300);
    expect(aliasRequests.size()==2&&aliasRequests.back()==std::vector<std::string>{"labplus_viewer","0"}&&aliases.number("labplus_viewer")==0,
        "alternating toggle names before acknowledgement reads the mirrored value");
    setSaved(L"Enabled",L"1"); aliasBridge.poll(api,true,400);
    expect(aliases.number("labplus_viewer")==1&&aliases.number("labplus_viewer_show")==1&&aliasRequests.size()==2,"UI changes synchronize both cvar names without requests");
    aliases.change("labplus_viewer",0); aliasBridge.poll(api,true,500); aliasBridge.poll(api,true,2600);
    expect(aliases.number("labplus_viewer")==1&&aliases.number("labplus_viewer_show")==1,"unacknowledged alias changes restore both values");
    setSaved(L"Enabled",L"0");

    EngineFixture rejected; rejected.registerWorks=false; LabCvarBridge failed;
    auto ignore=[](const auto&) { return false; };
    expect(!failed.initializeBackend(api,rejected.backend(),ini,ignore)&&failed.blocked()&&rejected.creates==1,"unregistered variables stop initialization immediately");
    auto initialDiagnostics=diagnostics;
    for(unsigned attempt=0;attempt<50;++attempt) failed.initializeBackend(api,rejected.backend(),ini,ignore);
    expect(rejected.creates==1&&diagnostics==initialDiagnostics&&commands==0,"registration failure produces one diagnostic and no retry storm");
    EngineFixture restoreFailure; restoreFailure.writeWorks=false; LabCvarBridge restoreBlocked;
    expect(!restoreBlocked.initializeBackend(api,restoreFailure.backend(),ini,ignore)&&restoreBlocked.blocked()&&!restoreBlocked.ready(),
        "failed restoration of a saved current value stops initialization without misreporting the factory default as current");
    EngineFixture foreign; foreign.names["labplus_path_show"]=foreign.names["com_debugHUD"]; LabCvarBridge collision;
    expect(!collision.initializeBackend(api,foreign.backend(),ini,ignore)&&collision.blocked()&&foreign.creates==0,"foreign names are detected before creating or changing any cvar");
    EngineFixture foreignAlias; foreignAlias.names["labplus_viewer"]=foreignAlias.names["com_debugHUD"]; LabCvarBridge aliasCollision;
    expect(!aliasCollision.initializeBackend(api,foreignAlias.backend(),ini,ignore)&&aliasCollision.blocked()&&foreignAlias.creates==0,"short-name conflicts are checked before creating canonical cvars");

    auto* block=static_cast<unsigned char*>(VirtualAlloc(nullptr,0x744d000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE)); expect(block!=nullptr,"ABI fixture allocation");
    uintptr_t base=reinterpret_cast<uintptr_t>(block); LabCvarSystem system{base+0x800,base+0x178e160};
    put(block,0x800,base+0x1000); put(block,0x1108,base+0x178f470); put(block,0x1038,base+0x178f8e0);
    const auto* baselineAbi=labCvarAbiProfile(kProfile6663);
    memcpy(block+0x371100,baselineAbi->constructorPrefix,sizeof(baselineAbi->constructorPrefix));
    memcpy(block+0x178f470,baselineAbi->registerPrefix,sizeof(baselineAbi->registerPrefix));
    memcpy(block+0x178f8e0,baselineAbi->setPrefix,sizeof(baselineAbi->setPrefix));
    DWORD old=0; VirtualProtect(block+0x371000,4096,PAGE_EXECUTE_READWRITE,&old); VirtualProtect(block+0x178f000,4096,PAGE_EXECUTE_READWRITE,&old);
    GameProfile profile=*kGameProfiles[20]; profile.timestamp=0x669f0dcf; profile.imageSize=0x744d000;
    expect(bool(resolveLabCvarFactory(WallMemory{},system,base,profile)),"audited constructor, register and setter code resolves");
    expect(!resolveLabCvarFactory(WallMemory{},system,base,kProfile11),"game 1.1 rejects the foreign 6.66 method addresses");
    for(const auto* selected:kGameProfiles) {
        const bool native=bool(resolveLabCvarFactory(WallMemory{},system,base,*selected));
        expect(native==(selected->timestamp==profile.timestamp&&selected->imageSize==profile.imageSize),"every supported patch selects only its audited native ABI");
        std::unordered_set<std::string> names;
        expect(registerLabConsoleCommands(!native,[&](const char* name) { return names.count(name)!=0; },
            [&](const char* name,const char*) { names.insert(name); }),"command registration succeeds for every supported patch");
        for(const auto& definition:labCvarDefinitions)
            expect(names.count(definition.name)==size_t(!native&&!definition.source),"main fallbacks register once while native cvars and managed HUD settings avoid duplicate commands");
    }
    block[0x371100]^=1; expect(!resolveLabCvarFactory(WallMemory{},system,base,profile),"changed constructor fails closed"); block[0x371100]^=1;
    block[0x178f8e0]^=1; expect(!resolveLabCvarFactory(WallMemory{},system,base,profile),"changed setter fails closed"); block[0x178f8e0]^=1;
    put(block,0x1108,base+0x178f480); expect(!resolveLabCvarFactory(WallMemory{},system,base,profile),"foreign registration method is rejected"); put(block,0x1108,base+0x178f470);
    VirtualProtect(block+0x371000,4096,PAGE_READWRITE,&old); expect(!resolveLabCvarFactory(WallMemory{},system,base,profile),"nonexecutable constructor is rejected");
    for(const auto* other:kGameProfiles) if(other->timestamp!=profile.timestamp)
        expect(!resolveLabCvarFactory(WallMemory{},system,base,*other),"other patch identities reject this fixture's foreign method addresses");
    expect(std::size(labCvarAbiProfiles)==std::size(kGameProfiles),"native cvar creation covers every supported retail profile");
    for(const auto* selected:kGameProfiles) {
        const auto* abi=labCvarAbiProfile(*selected);
        expect(abi!=nullptr,"no supported patch may silently lose native cvars and engine toggle support");
        expect(labCvarMode(*selected,{}, {})==LabCvarMode::Waiting,"early loading must wait rather than latch a command fallback on an audited patch");
        for(uintptr_t address:{base+abi->construct,base+abi->registerVariable,base+abi->setString})
            VirtualProtect(reinterpret_cast<void*>(address&~uintptr_t(4095)),4096,PAGE_EXECUTE_READWRITE,&old);
        memcpy(block+abi->construct,abi->constructorPrefix,sizeof(abi->constructorPrefix));
        memcpy(block+abi->registerVariable,abi->registerPrefix,sizeof(abi->registerPrefix));
        memcpy(block+abi->setString,abi->setPrefix,sizeof(abi->setPrefix));
        put(block,0x1108,base+abi->registerVariable); put(block,0x1038,base+abi->setString);
        auto factory=resolveLabCvarFactory(WallMemory{},system,base,*selected);
        expect(bool(factory)&&labCvarMode(*selected,system,factory)==LabCvarMode::Native,"each audited patch transitions from waiting to native cvars when the engine is ready");
        block[abi->construct]^=1;
        expect(!resolveLabCvarFactory(WallMemory{},system,base,*selected),"a changed constructor is rejected on every audited patch");
        block[abi->construct]^=1;
        block[abi->registerVariable+24]^=1;
        expect(!resolveLabCvarFactory(WallMemory{},system,base,*selected),"changed registration code is rejected on every patch");
        block[abi->registerVariable+24]^=1;
        block[abi->setString+8]^=1;
        expect(!resolveLabCvarFactory(WallMemory{},system,base,*selected),"changed setter code is rejected on every patch");
        block[abi->setString+8]^=1;
        GameProfile unknown=*selected;unknown.timestamp^=1;
        expect(!resolveLabCvarFactory(WallMemory{},system,base,unknown),"unknown executable identities cannot borrow a nearby patch ABI");
        expect(labCvarMode(unknown,{}, {})==LabCvarMode::Commands&&labCvarMode(*selected,system,{})==LabCvarMode::Commands,
            "unknown identities and rejected code retain the guarded command fallback");
        put(block,0x1108,base+abi->registerVariable+1);
        expect(!resolveLabCvarFactory(WallMemory{},system,base,*selected),"a replaced registration method is rejected on every audited patch");
    }
    VirtualFree(block,0,MEM_RELEASE); std::filesystem::remove_all(temporary);
    puts("PASS: canonical settings command registration/completion, help, queries, bounds, companion dispatch, conflicts and failures; native cvar creation/sync and guarded ABI selection on all game profiles. No engine commands executed.");
}
