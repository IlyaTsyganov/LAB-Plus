#include "../src/level_identity.h"
#include "../src/vulkan_layer.cpp"
#include "../src/view_geometry.h"
static void expect(bool value,const char* message) { if(!value) { fprintf(stderr,"FAIL: %s\n",message); exit(1); } }
template<class T> static void put(void* memory,size_t offset,T value) { memcpy(static_cast<unsigned char*>(memory)+offset,&value,sizeof(value)); }
static void writeSettings(const std::wstring& path,const wchar_t* body) {
    std::wstring content=L"\xfeff[Viewer]\r\n"+std::wstring(body);
    HANDLE file=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    expect(file!=INVALID_HANDLE_VALUE,"settings fixture file");
    DWORD written=0;
    BOOL ok=WriteFile(file,content.data(),static_cast<DWORD>(content.size()*sizeof(wchar_t)),&written,nullptr);
    CloseHandle(file);
    expect(ok&&written==content.size()*sizeof(wchar_t),"write settings fixture");
}
static void testPreviewResources() {
    Device device{};
    device.CreateCommandPool = [](VkDevice, const VkCommandPoolCreateInfo* pool, const VkAllocationCallbacks*, VkCommandPool* out) {
        expect(pool->queueFamilyIndex == 2, "wrong family for preview commands");
        *out = reinterpret_cast<VkCommandPool>(uintptr_t(1));
        return VK_SUCCESS;
    };
    device.AllocateCommandBuffers = [](VkDevice, const VkCommandBufferAllocateInfo* info, VkCommandBuffer* out) {
        for (uintptr_t i = 0; i < info->commandBufferCount; ++i)
            out[i] = reinterpret_cast<VkCommandBuffer>(i + 2);
        return VK_SUCCESS;
    };
    device.CreateSemaphore = [](VkDevice, const VkSemaphoreCreateInfo*, const VkAllocationCallbacks*, VkSemaphore* out) {
        *out = reinterpret_cast<VkSemaphore>(out);
        return VK_SUCCESS;
    };
    device.CreateFence = [](VkDevice, const VkFenceCreateInfo* info, const VkAllocationCallbacks*, VkFence* out) {
        expect(info->flags == VK_FENCE_CREATE_SIGNALED_BIT, "first preview would block on an unsignaled fence");
        *out = reinterpret_cast<VkFence>(out);
        return VK_SUCCESS;
    };
    device.DestroyCommandPool = [](VkDevice, VkCommandPool, const VkAllocationCallbacks*) {};
    device.DestroySemaphore = [](VkDevice, VkSemaphore, const VkAllocationCallbacks*) {};
    device.DestroyFence = [](VkDevice, VkFence, const VkAllocationCallbacks*) {};

    Swapchain swap{};
    swap.device = &device;
    swap.frames.resize(3);
    swap.extent = {2560, 1440};
    initializePresentation(swap, 2);
    expect(swap.ready && !swap.overlayReady && !swap.pass && !swap.fontImage, "preview initialized the overlay");
    for (const auto& frame : swap.frames) {
        expect(frame.commands && frame.complete && frame.fence && !frame.framebuffer && !frame.viewerDepth &&
            !frame.vertices, "preview initialization allocated overlay resources");
    }
    cleanup(swap);
    expect(!swap.ready && !swap.pool && !swap.frames[0].commands, "preview cleanup retained resources");
}

int main() {
    testPreviewResources();
    expect(ShapeContentsFilter::blocksShotsOnly(0x80),"SHOTCLIP is shot-only");
    for(uint32_t flags:{0u,1u,8u,0x4000u,0x800u,0x88u,0x81u,0x40000080u})
        expect(!ShapeContentsFilter::blocksShotsOnly(flags),"player, trigger, projectile entity and disabled contents are not shot-only blockers");
    expect(volumeCollisionStatus(2,0x80,false,1,true,false,true)==EntityStatus::Enabled,"dynamic shotclip enabled");
    expect(volumeCollisionStatus(2,0x80,true,1,true,false,true)==EntityStatus::Disabled,"disabled shotclip hidden by default");
    {
        void* inaccessible=VirtualAlloc(nullptr,4096,MEM_RESERVE|MEM_COMMIT,PAGE_NOACCESS);
        expect(inaccessible!=nullptr,"guarded read fixture allocation");
        unsigned char value=0;
        expect(!guardedCopy(reinterpret_cast<uintptr_t>(inaccessible),&value,1),"unreadable memory remains inside the SEH guard on every compiler");
        VirtualFree(inaccessible,0,MEM_RELEASE);
    }
    {
        Device device{}; device.families.resize(2); device.families[0].queueFlags=VK_QUEUE_GRAPHICS_BIT|VK_QUEUE_COMPUTE_BIT;
        device.families[1].queueFlags=VK_QUEUE_COMPUTE_BIT;
        VkQueue graphics=reinterpret_cast<VkQueue>(uintptr_t(1)),present=reinterpret_cast<VkQueue>(uintptr_t(2));
        queues[graphics]={&device,0}; queues[present]={&device,1};
        Swapchain swap{}; swap.device=&device; uint32_t family=~0u;
        expect(overlayQueue(swap,graphics,0,family)==graphics&&family==0,"same-family presentation keeps original graphics path");
        expect(overlayQueue(swap,present,1,family)==graphics&&family==0,"compute-only presentation uses graphics queue");
        swap.sharing=VK_SHARING_MODE_CONCURRENT; swap.sharingFamilies={1};
        expect(!overlayQueue(swap,present,1,family),"unshared graphics family is not used");
        swap.sharingFamilies.push_back(0);
        expect(overlayQueue(swap,present,1,family)==graphics&&family==0,"shared graphics queue selected for concurrent images");
        queues.clear();
    }
    expect(overlayDepthTestEnabled(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST)&&
           overlayDepthWriteEnabled(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST)&&
           !overlayDepthTestEnabled(VK_PRIMITIVE_TOPOLOGY_LINE_LIST)&&
           !overlayDepthWriteEnabled(VK_PRIMITIVE_TOPOLOGY_LINE_LIST),
           "wire contours are not hidden by the viewer's translucent fill depth");
    wchar_t temp[MAX_PATH]{}; DWORD tempLength=GetTempPathW(MAX_PATH,temp);
    expect(tempLength&&tempLength<MAX_PATH,"temporary directory");
    std::wstring temporaryRoot=std::wstring(temp)+L"labplus-settings-test-"+std::to_wstring(GetCurrentProcessId());
    std::wstring settingsDirectory=temporaryRoot+L"\\labplus";
    CreateDirectoryW(temporaryRoot.c_str(),nullptr); CreateDirectoryW(settingsDirectory.c_str(),nullptr);
    std::wstring settingsFile=settingsDirectory+L"\\viewer.ini";
    expect(SetEnvironmentVariableW(L"LOCALAPPDATA",temporaryRoot.c_str()),"isolated settings path");
    writeSettings(settingsFile,L"Enabled=0\r\nShowTriggers=0\r\nShowCollision=1\r\nShowWalls=0\r\nInspectVolumes=0\r\nCollisionMode=0\r\nDistance=100\r\n");
    updateViewerSettings();
    expect(!enabled&&!showTriggers&&showCollision&&!showWalls&&!inspectVolumes&&collisionMode==0&&radius==100,"settings file controls viewer without hotkeys");
    Sleep(260);
    writeSettings(settingsFile,L"Enabled=1\r\nShowTriggers=1\r\nShowCollision=0\r\nShowWalls=1\r\nInspectVolumes=1\r\nShowShotCollision=1\r\nShowSharedShotCollision=1\r\nTrimShotCollision=1\r\nShowDisabledVolumes=1\r\nShowVolumeHistory=1\r\nCollisionMode=1\r\nDistance=175\r\n[TriggerClasses]\r\nidTrigger=0\r\nidEncounterTrigger_Commit=0\r\nidTrigger_Teleporter=1\r\nnot_a_class=0\r\n");
    WritePrivateProfileStringW(nullptr,nullptr,nullptr,settingsFile.c_str());
    updateViewerSettings();
    expect(enabled&&showTriggers&&!showCollision&&showWalls&&inspectVolumes&&collisionMode==1&&radius==175,"live settings update including inspector toggle");
    expect(showShotCollision&&showSharedShotCollision&&!trimShotCollision,"All clips takes priority when legacy settings enabled both modes");
    expect(showDisabledVolumes&&showVolumeHistory,"inactive-volume and history settings update live");
    expect(hiddenTriggerClasses.size()==2&&hiddenTriggerClasses.count("idTrigger")&&hiddenTriggerClasses.count("idEncounterTrigger_Commit"),"only exact valid disabled class entries are loaded");
    WritePrivateProfileStringW(L"TriggerPaths",L"idTrigger|trigger/props/",L"0",settingsFile.c_str());
    WritePrivateProfileStringW(L"TriggerPaths",L"idTrigger|trigger/props_extra/",L"1",settingsFile.c_str());
    WritePrivateProfileStringW(L"TriggerPaths",L"idTrigger|trigger/../",L"0",settingsFile.c_str());
    WritePrivateProfileStringW(L"TriggerPaths",L"invalid|trigger/props/",L"0",settingsFile.c_str());
    WritePrivateProfileStringW(L"TriggerPaths",L"idTrigger|@no_path",L"0",settingsFile.c_str());
    WritePrivateProfileStringW(L"Viewer",L"ShowSharedShotCollision",L"0",settingsFile.c_str());
    Sleep(260); updateViewerSettings();
    expect(showShotCollision&&!showSharedShotCollision&&trimShotCollision,"Trim overlap remains selectable on its own");
    expect(hiddenTriggerPaths.size()==1&&hiddenTriggerPaths.count("idTrigger|trigger/props/"),"live path settings accept only valid class-scoped disabled folder rules");
    Sleep(260);
    writeSettings(settingsFile,L"Enabled=1\r\nShowTriggers=1\r\nShowCollision=0\r\nShowWalls=1\r\nCollisionMode=1\r\nDistance=175\r\n");
    WritePrivateProfileStringW(nullptr,nullptr,nullptr,settingsFile.c_str()); updateViewerSettings();
    expect(!showShotCollision&&!showSharedShotCollision&&!trimShotCollision,"older settings default to original projectile rendering");
    expect(hiddenTriggerClasses.empty(),"removing the class section re-enables all classes live");
    expect(hiddenTriggerPaths.empty(),"removing path rules restores path visibility live");
    {
        const std::wstring maximumAnimation(180, L'a');
        expect(WritePrivateProfileStringW(L"Viewer", L"SyncGloryKillAnimation", maximumAnimation.c_str(), settingsFile.c_str()),
            "write the maximum-length glory-kill selection");
        expect(WritePrivateProfileStringW(L"Viewer", L"SyncChainsawAnimation", L"cut_back", settingsFile.c_str()),
            "write the independent chainsaw selection");
        updateViewerSettings(true);
        const auto selected = std::atomic_load(&syncAnimationSelection);
        expect((*selected)[0] == std::string(180, 'a') && (*selected)[1] == "cut_back",
            "INI animation selections preserve the full maximum length and glory-kill/chainsaw order");

        const std::wstring overlongAnimation(181, L'a');
        WritePrivateProfileStringW(L"Viewer", L"SyncGloryKillAnimation", overlongAnimation.c_str(), settingsFile.c_str());
        WritePrivateProfileStringW(L"Viewer", L"SyncChainsawAnimation", L"cut back", settingsFile.c_str());
        updateViewerSettings(true);
        const auto rejected = std::atomic_load(&syncAnimationSelection);
        expect((*rejected)[0].empty() && (*rejected)[1].empty(),
            "overlong or forbidden INI selections clear the value instead of keeping a truncated or stale key");
        expect((*selected)[0] == std::string(180, 'a') && (*selected)[1] == "cut_back",
            "reloading selections leaves the previously published immutable pair intact");

        WritePrivateProfileStringW(L"Viewer", L"SyncGloryKillAnimation", L"kill_front", settingsFile.c_str());
        WritePrivateProfileStringW(L"Viewer", L"SyncChainsawAnimation", nullptr, settingsFile.c_str());
        updateViewerSettings(true);
        const auto missing = std::atomic_load(&syncAnimationSelection);
        expect((*missing)[0] == "kill_front" && (*missing)[1].empty(),
            "a missing chainsaw key stays automatic without disturbing the glory-kill selection");
    }
    expect(triggerNamePath("trigger/props/pickup_4")=="trigger/props/"&&triggerNamePath("TRIGGER\\INTERACT\\panel_2")=="trigger/interact/"&&
           triggerNamePath("arena_trigger").empty()&&triggerNamePath("").empty()&&triggerNamePath("trigger/../item").empty(),"folder extraction normalizes paths without inventing a directory for flat names");
    auto pathFields=[](const std::string& type,const char* field)->InspectorField {
        if(type=="idEntity"&&strcmp(field,"name")==0) return {0x40,48,"idStr"};
        if(type=="idStr") return {8,8,"char*"};
        if(type=="idEntity") return {0xa8,8,"idDeclEntityDef*"};
        if(type=="idResource") return {8,8,"idAtomicString"};
        if(type=="idAtomicString") return {0,8,"char*"};
        return {};
    };
    auto layout=resolveTriggerPathLayout(pathFields);
    expect(layout.namePointer==0x48&&layout.definition==0xa8&&layout.definitionNamePointer==8,"both runtime and definition paths resolve from reflection");
    auto badLayout=resolveTriggerPathLayout([&](const std::string& type,const char* field) { return type=="idResource"?InspectorField{8,4,"int"}:pathFields(type,field); });
    expect(badLayout.namePointer==0x48&&badLayout.definition==~0u,"invalid definition layout preserves valid runtime-name support");
    inspectVolumes=false;
    showDisabledVolumes=showVolumeHistory=false;
    enabled=true; showTriggers=true; showCollision=true; showWalls=true; collisionMode=1; radius=40;
    Mesh priorityMeshes[3]{}; priorityMeshes[0].kind=0; priorityMeshes[1].kind=1; priorityMeshes[2].kind=2;
    std::vector<Candidate> priorityCandidates{{&priorityMeshes[0],1},{&priorityMeshes[1],9},{&priorityMeshes[1],2},{&priorityMeshes[2],0}};
    sortVisibleCandidates(priorityCandidates);
    expect(priorityCandidates[0].mesh->kind==1&&priorityCandidates[0].distance==2&&priorityCandidates[1].mesh->kind==1&&
           priorityCandidates[2].mesh->kind==0&&priorityCandidates[3].mesh->kind==2,"collision geometry gets budget priority, nearest first");
    std::vector<Candidate> centerCandidates{{&priorityMeshes[1],9.0f,.0f},{&priorityMeshes[1],1.0f,.25f}};
    sortVisibleCandidates(centerCandidates);
    expect(centerCandidates[0].screenDistance==0.0f&&centerCandidates[0].distance==9.0f,
           "screen-center geometry gets priority over nearer off-center geometry");
    // Synthetic scene exercises the real renderer preparation for all three groups.
    GameCamera camera{}; camera.matrix[0]=camera.matrix[5]=camera.matrix[10]=camera.matrix[15]=1;
    for(uint32_t kind=0;kind<3;++kind) {
        auto g=std::make_shared<Geometry>(); g->kind=kind;
        g->triangles={{-.2f,-.2f,.2f},{.2f,-.2f,.2f},{0,.2f,.2f}}; g->lines={{-.2f,-.2f,.2f},{.2f,-.2f,.2f}};
        Mesh m{}; m.kind=kind; m.geometry=g;
        float box[6]{-.2f,-.2f,.2f,.2f,.2f,.2f}; memcpy(m.bounds,box,24);
        if(kind<2) meshes.push_back(m); else liveWalls.meshes.push_back(m);
    }
    spatialIndex=buildMeshSpatialIndex(meshes);
    // Radius uses the nearest point on the object bounds, so a mesh crossing
    // the radius is selected whole even when its center lies outside it.
    auto crossingGeometry=std::make_shared<Geometry>(); crossingGeometry->kind=1;
    crossingGeometry->triangles={{.51f,0,0},{.8f,0,0},{.7f,.1f,0}};
    Mesh crossing{}; crossing.kind=1; crossing.geometry=crossingGeometry;
    float crossingBounds[6]{.5f,-.1f,-.1f,.8f,.1f,.1f}; memcpy(crossing.bounds,crossingBounds,sizeof(crossingBounds));
    auto savedMeshes=meshes; auto savedIndex=spatialIndex;
    meshes={crossing}; spatialIndex=buildMeshSpatialIndex(meshes);
    const bool savedShowWalls=showWalls; const float savedRadius=radius; showWalls=false;
    GameCamera radiusCamera=camera; radiusCamera.matrix[0]=.5f;
    std::vector<Candidate> radiusVisible; radius=.55f; gatherVisible(radiusCamera,radiusVisible);
    expect(radiusVisible.size()==1,"whole mesh selected when bounds intersect radius");
    crossingBounds[0]=.8f; crossingBounds[3]=1.0f; memcpy(meshes[0].bounds,crossingBounds,sizeof(crossingBounds));
    spatialIndex=buildMeshSpatialIndex(meshes); gatherVisible(radiusCamera,radiusVisible);
    expect(radiusVisible.size()==1,"radius cushion prevents whole mesh popping at the configured edge");
    crossingBounds[0]=.5f; crossingBounds[3]=.8f; memcpy(meshes[0].bounds,crossingBounds,sizeof(crossingBounds));
    spatialIndex=buildMeshSpatialIndex(meshes);
    collisionMode=1; std::vector<Vertex> radiusFill; uint32_t radiusFillVertices=collectVertices(radiusCamera,radiusFill);
    expect(radiusFillVertices==3&&radiusFill.size()==3,"full mesh fill emitted when its bounds intersect radius");
    crossingBounds[0]=1.1f; crossingBounds[3]=1.4f; memcpy(meshes[0].bounds,crossingBounds,sizeof(crossingBounds));
    expect(ViewFilter(camera).distanceSquared(meshes[0].bounds)>radius*radius,"outside mesh bounds distance exceeds radius");
    spatialIndex=buildMeshSpatialIndex(meshes); gatherVisible(radiusCamera,radiusVisible);
    expect(radiusVisible.empty(),"mesh rejected when bounds are outside radius");
    expect(collectVertices(radiusCamera,radiusFill)==0&&radiusFill.empty(),"fill rejected with mesh outside radius and cushion");
    meshes=std::move(savedMeshes); spatialIndex=std::move(savedIndex); showWalls=savedShowWalls; radius=savedRadius;
    {
        auto previousMeshes=std::move(meshes); auto previousIndex=std::move(spatialIndex);
        auto previousLiveWalls=std::move(liveWalls.meshes); const bool previousCollision=showCollision; const bool previousWalls=showWalls;
        const float previousRadius=radius; const uint32_t previousMode=collisionMode;
        auto bulkGeometry=std::make_shared<Geometry>(); bulkGeometry->kind=1;
        bulkGeometry->triangles={{-.2f,-.2f,.2f},{.2f,-.2f,.2f},{0,.2f,.2f}};
        bulkGeometry->lines={{-.2f,-.2f,.2f},{.2f,-.2f,.2f}};
        const float bulkBounds[6]{-.2f,-.2f,.2f,.2f,.2f,.2f};
        constexpr uint32_t bulkCount=60000;
        meshes.resize(bulkCount);
        for(auto& mesh:meshes) { mesh.kind=1; mesh.geometry=bulkGeometry; memcpy(mesh.bounds,bulkBounds,sizeof(bulkBounds)); }
        spatialIndex=buildMeshSpatialIndex(meshes); liveWalls.meshes.clear(); showCollision=true; showWalls=false; radius=40; collisionMode=1;
        std::vector<Vertex> bulkOutput;
        uint32_t bulkFillVertices=collectVertices(camera,bulkOutput);
        expect(bulkFillVertices==bulkCount*3&&bulkOutput.size()==bulkCount*5,
               "visible geometry is not dropped at the former per-frame vertex budget");
        meshes=std::move(previousMeshes); spatialIndex=std::move(previousIndex);
        liveWalls.meshes=std::move(previousLiveWalls); showCollision=previousCollision; showWalls=previousWalls; radius=previousRadius; collisionMode=previousMode;
    }
    std::vector<Vertex> vertices;
    collisionMode=0; expect(collectVertices(camera,vertices)==0&&vertices.size()==6,"contours for all groups");
    collisionMode=1; expect(collectVertices(camera,vertices)==9&&vertices.size()==15,"fill plus contours for all groups");
    for(unsigned i=0;i<9;++i) expect(vertices[i].color[3]==.09f,"equal fill opacity");
    expect(vertices[13].color[0]==1&&vertices[13].color[1]==.45f,"orange walls");
    auto originalAppearances=volumeAppearances;
    for(auto& appearance:volumeAppearances)appearance.opacity=0;
    expect(collectVertices(camera,vertices)==0&&vertices.size()==6,"zero fill opacity keeps outlines without invisible fill depth writes");
    volumeAppearances=originalAppearances;
    for(bool* toggle:{&showTriggers,&showCollision,&showWalls}) {
        *toggle=false; expect(collectVertices(camera,vertices)==6&&vertices.size()==10,"independent group toggle"); *toggle=true;
    }
    {
        auto filterSavedMeshes=std::move(meshes),filterSavedLive=std::move(liveWalls.meshes);
        auto filterSavedIndex=std::move(spatialIndex);
        Mesh generic=filterSavedMeshes[0],commit=generic,teleporter=generic;
        generic.entity.address=1; generic.entity.className="idTrigger";
        commit.entity.address=2; commit.entity.className="idEncounterTrigger_Commit";
        teleporter.entity.address=3; teleporter.entity.className="idTrigger_Teleporter";
        liveWalls.meshes={generic,commit,teleporter,filterSavedLive[0]};
        meshes={filterSavedMeshes[1]}; spatialIndex=buildMeshSpatialIndex(meshes);
        hiddenTriggerClasses={"idTrigger","idEncounterTrigger_Commit"};
        std::vector<Candidate> filterVisible; gatherVisible(camera,filterVisible);
        expect(filterVisible.size()==3,"class filter leaves world collision, walls and other trigger classes visible");
        auto picked=pickInspectorVolume(camera,filterVisible,radius);
        expect(picked.mesh&&picked.mesh->entity.className=="idTrigger_Teleporter","inspector cannot select a hidden trigger class");
        expect(collectVertices(camera,vertices)==9&&vertices.size()==15,"hidden class produces neither filled triangles nor outlines");
        showDisabledVolumes=showVolumeHistory=true;
        for(auto status:{EntityStatus::Disabled,EntityStatus::Removed,EntityStatus::Unavailable}) {
            liveWalls.meshes[0].volumeState=liveWalls.meshes[1].volumeState=status;
            gatherVisible(camera,filterVisible); expect(filterVisible.size()==3,"class filter also hides disabled and historical snapshots");
        }
        hiddenTriggerClasses={"idTrigger_UnseenClass"};
        liveWalls.meshes[0].volumeState=liveWalls.meshes[1].volumeState=EntityStatus::Enabled;
        gatherVisible(camera,filterVisible); expect(filterVisible.size()==5,"unlisted and newly discovered classes remain visible by default");
        showTriggers=false; gatherVisible(camera,filterVisible); expect(filterVisible.size()==2,"main Triggers switch takes priority over class preferences"); showTriggers=true;
        hiddenTriggerClasses.clear();
        liveWalls.meshes[0].triggerNameKnown=liveWalls.meshes[1].triggerNameKnown=liveWalls.meshes[2].triggerNameKnown=true;
        liveWalls.meshes[0].triggerPath="trigger/props/";
        liveWalls.meshes[1].entity.className="idTrigger"; liveWalls.meshes[1].triggerPath="trigger/interact/";
        liveWalls.meshes[2].triggerPath="trigger/props/";
        hiddenTriggerPaths={"idTrigger|trigger/props/"};
        gatherVisible(camera,filterVisible); expect(filterVisible.size()==4,"path filter hides props while retaining interact, other classes, walls and world collision");
        picked=pickInspectorVolume(camera,filterVisible,radius);
        expect(picked.mesh&&picked.mesh->triggerPath=="trigger/interact/","inspector cannot select a hidden name path");
        expect(collectVertices(camera,vertices)==12&&vertices.size()==20,"path filter removes both filled triangles and outlines");
        for(auto status:{EntityStatus::Disabled,EntityStatus::Removed,EntityStatus::Unavailable}) {
            liveWalls.meshes[0].volumeState=status; gatherVisible(camera,filterVisible);
            expect(filterVisible.size()==4,"path filter remains effective on disabled and historical snapshots");
        }
        liveWalls.meshes[0].volumeState=EntityStatus::Enabled;
        liveWalls.meshes[0].triggerPath="trigger/props_extra/"; expect(triggerClassShown(liveWalls.meshes[0]),"path matching respects folder boundaries");
        liveWalls.meshes[0].triggerPath="trigger/props/small/"; expect(!triggerClassShown(liveWalls.meshes[0]),"hidden folder covers nested paths");
        liveWalls.meshes[0].triggerNameKnown=false; expect(triggerClassShown(liveWalls.meshes[0]),"unavailable names stay visible by default");
        liveWalls.meshes[0].triggerDefinitionPath="trigger/props/weapons/";
        expect(!triggerClassShown(liveWalls.meshes[0]),"resource definition folders filter map-renamed triggers");
        liveWalls.meshes[0].triggerNameKnown=true; liveWalls.meshes[0].triggerPath="trigger/interact/";
        expect(!triggerClassShown(liveWalls.meshes[0]),"a hidden definition folder applies even with a different instance-name folder");
        liveWalls.meshes[0].triggerDefinitionPath="trigger/props_extra/";
        expect(triggerClassShown(liveWalls.meshes[0]),"definition folder matching respects boundaries");
        liveWalls.meshes[0].triggerDefinitionPath.clear(); liveWalls.meshes[0].triggerNameKnown=false;
        hiddenTriggerClasses={"idTrigger"}; expect(!triggerClassShown(liveWalls.meshes[0]),"class mask still overrides unavailable names");
        hiddenTriggerClasses.clear(); hiddenTriggerPaths.clear(); showDisabledVolumes=showVolumeHistory=false;
        meshes=std::move(filterSavedMeshes); liveWalls.meshes=std::move(filterSavedLive);
        spatialIndex=std::move(filterSavedIndex);
        auto discoveryFile=std::filesystem::path(settingsDirectory)/L"trigger-classes.txt";
        TriggerClassDiscovery discovery(discoveryFile);
        discovery.publish({"idTrigger_Teleporter","idTrigger_NewClass","not_a_class"},1000);
        std::ifstream report(discoveryFile); std::string data((std::istreambuf_iterator<char>(report)),{}); report.close();
        expect(data=="idTrigger_NewClass\nidTrigger_Teleporter\n","discovery publishes only validated sorted class names");
        discovery.publish({"idEncounterTrigger_Commit"},2000);
        report.open(discoveryFile); data.assign(std::istreambuf_iterator<char>(report),{}); report.close();
        expect(data.find("idTrigger_NewClass")!=std::string::npos&&data.find("idEncounterTrigger_Commit")!=std::string::npos,"class discovery accumulates across level scans");
    }
    {
        auto savedWorld=std::move(meshes); auto savedLive=std::move(liveWalls.meshes);
        auto historySavedIndex=std::move(spatialIndex);
        Mesh inactive=savedLive[0]; inactive.volumeState=EntityStatus::Disabled;
        liveWalls.meshes={inactive}; showDisabledVolumes=true;
        expect(collectVertices(camera,vertices)==0&&vertices.size()==2,"disabled geometry is outline-only even in filled mode");
        expect(vertices[0].color[3]==.4f,"disabled geometry uses a pale contour");
        showDisabledVolumes=false;
        expect(collectVertices(camera,vertices)==0&&vertices.empty(),"disabled toggle hides inactive geometry");
        liveWalls.meshes[0].volumeState=EntityStatus::Removed; liveWalls.meshes[0].historical=true; showVolumeHistory=true;
        expect(collectVertices(camera,vertices)==0&&vertices.size()==6,"removed snapshots are dashed and never filled");
        expect(volumeStyle(liveWalls.meshes[0],true,1000).filled==false,"selection never fills a removed snapshot");
        Mesh changed=inactive; changed.volumeState=EntityStatus::Enabled; changed.changedAt=1000;
        expect(volumeStyle(changed,false,1100).line[3]==1.f,"activation pulse keeps the configured color and strengthens the outline");
        expect(volumeStyle(changed,false,3100).line[3]==.9f,"activation outline pulse expires");
        showVolumeHistory=false; meshes=std::move(savedWorld); liveWalls.meshes=std::move(savedLive);
        spatialIndex=std::move(historySavedIndex);
    }
    // Exercise the same readers and filters with all audited retail layouts.
    for(const GameProfile* selected:kGameProfiles) {
    const GameProfile& profile=*selected;
    // The observed 2.x map has header fields before these pointers. Keep the
    // fixture positions independent of the profile so an eight-byte regression
    // cannot also move the test data and silently pass.
    const bool retail2x=selected==&kProfile20||selected==&kProfile21;
    const uintptr_t fixturePlayerOffset=retail2x?0x1ad8:profile.mapPlayerOffset;
    const uintptr_t fixtureEntitiesOffset=retail2x?0x61cb8:profile.mapEntitiesOffset;
    auto* base=static_cast<unsigned char*>(VirtualAlloc(nullptr,0x7000000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
    expect(base!=nullptr,"fixture allocation");
    std::vector<unsigned char> system(0x60),map(0x61d00),player(0x4c8a0),menu(0xc8),entity(0x240),physics(0x220),poly(0x200);
    uintptr_t b=reinterpret_cast<uintptr_t>(base),menuAddress=reinterpret_cast<uintptr_t>(menu.data());
    if(retail2x) {
        put(map.data(),0x1ad0,uintptr_t(0x50000));
        put(map.data(),0x61cb0,b+0x123000);
    }
    IMAGE_DOS_HEADER dos{}; dos.e_magic=IMAGE_DOS_SIGNATURE; dos.e_lfanew=0x80;
    IMAGE_NT_HEADERS64 nt{}; nt.Signature=IMAGE_NT_SIGNATURE; nt.FileHeader.Machine=IMAGE_FILE_MACHINE_AMD64;
    nt.FileHeader.TimeDateStamp=profile.timestamp; nt.OptionalHeader.Magic=IMAGE_NT_OPTIONAL_HDR64_MAGIC; nt.OptionalHeader.SizeOfImage=profile.imageSize;
    memcpy(base,&dos,sizeof(dos)); memcpy(base+dos.e_lfanew,&nt,sizeof(nt));
    memcpy(base+profile.fingerprintRva,kProfileCode,sizeof(kProfileCode));
    expect(detectGameProfile(WallMemory{},b)==selected,"profile selected from PE metadata and executable code");
    base[profile.fingerprintRva]^=1; expect(!detectGameProfile(WallMemory{},b),"mismatched code rejected"); base[profile.fingerprintRva]^=1;
    ++nt.FileHeader.TimeDateStamp; memcpy(base+dos.e_lfanew,&nt,sizeof(nt));
    expect(!detectGameProfile(WallMemory{},b),"unknown executable rejected"); --nt.FileHeader.TimeDateStamp; memcpy(base+dos.e_lfanew,&nt,sizeof(nt));
    std::vector<unsigned char> renderer(profile.viewsOffset+24),view(std::max(profile.viewMatrixOffset+64,profile.viewPositionOffset+12)+64);
    uintptr_t viewPointer=reinterpret_cast<uintptr_t>(view.data());
    put(base,profile.rendererRva,reinterpret_cast<uintptr_t>(renderer.data()));
    put(renderer.data(),profile.viewsOffset+8,int(1)); put(renderer.data(),profile.viewsOffset,reinterpret_cast<uintptr_t>(&viewPointer));
    GameCamera expectedCamera{}; expectedCamera.matrix[0]=expectedCamera.matrix[5]=expectedCamera.matrix[10]=expectedCamera.matrix[14]=1;
    expectedCamera.matrix[11]=-.05f; memcpy(view.data()+profile.viewMatrixOffset,expectedCamera.matrix,64);
    GameCamera observedCamera{};
    expect(readGameCamera(WallMemory{},b,profile,observedCamera),"camera uses selected renderer global");
    expect(!memcmp(observedCamera.matrix,expectedCamera.matrix,64),"camera matrix copied without changing projection");
    // The view position moved independently of the matrix between releases.
    // Use a translated camera so reading an unrelated zero field cannot pass.
    const float translatedPosition[]{10,20,30};
    memcpy(view.data()+profile.viewPositionOffset,translatedPosition,sizeof(translatedPosition));
    expectedCamera.matrix[15]=-30;
    memcpy(view.data()+profile.viewMatrixOffset,expectedCamera.matrix,64);
    expect(readGameCamera(WallMemory{},b,profile,observedCamera)&&!memcmp(observedCamera.position,translatedPosition,sizeof(translatedPosition)),"translated camera reads the selected position member");
    memset(view.data()+profile.viewPositionOffset,0,sizeof(translatedPosition));
    expectedCamera.matrix[15]=0;
    memcpy(view.data()+profile.viewMatrixOffset,expectedCamera.matrix,64);
    expect(readGameCamera(WallMemory{},b,profile,observedCamera),"origin camera restored");
    const float onScreen[]{-.1f,-.1f,1,.1f,.1f,2},offScreen[]{4,-.1f,1,5,.1f,2},behindCamera[]{-.1f,-.1f,-2,.1f,.1f,-1};
    expect(ViewFilter(observedCamera).inView(onScreen)&&!ViewFilter(observedCamera).inView(offScreen)&&!ViewFilter(observedCamera).inView(behindCamera),"off-screen and rear geometry rejected for both profiles");
    put(base,profile.gameSystemRva,reinterpret_cast<uintptr_t>(system.data())); put(system.data(),0x44,uint32_t(2));
    put(system.data(),0x50,reinterpret_cast<uintptr_t>(map.data())); put(map.data(),fixturePlayerOffset,reinterpret_cast<uintptr_t>(player.data()));
    put(player.data(),0,b+profile.playerVtableRva); put(player.data(),profile.playerHudOffset+profile.hudMenusOffset,reinterpret_cast<uintptr_t>(&menuAddress)); put(player.data(),profile.playerHudOffset+profile.hudMenusOffset+8,uint32_t(1));
    put(menu.data(),0x90,int(-1)); put(menu.data(),0x94,int(-1));
    WallMemory memory;
    std::vector<unsigned char> indirectConsole(profile.consoleIndirect?0x608120:0);
    unsigned char* consoleBase=profile.consoleIndirect?indirectConsole.data():base+profile.consoleRva;
    if(profile.consoleIndirect) put(base,profile.consoleRva,reinterpret_cast<uintptr_t>(consoleBase));
    put(consoleBase,0,b+profile.consoleVtableRva); put(consoleBase,0x6080fc,.5f);
    expect(readConsoleFraction(memory,b,profile)==.5f&&consoleClipTop(.5f,100)==52,"console fraction and border");
    consoleBase[0x608108]=1; expect(readConsoleFraction(memory,b,profile)==1,"forced full console"); consoleBase[0x608108]=0;
    put(consoleBase,0,b+profile.consoleVtableRva+8); expect(readConsoleFraction(memory,b,profile)==0,"incorrect console type rejected");
    put(consoleBase,0,b+profile.consoleVtableRva);
    if(profile.consoleIndirect) {
        put(base,profile.consoleRva,uintptr_t(0)); expect(readConsoleFraction(memory,b,profile)==0,"unavailable console pointer ignored");
        put(base,profile.consoleRva,reinterpret_cast<uintptr_t>(consoleBase));
    }
    expect(consoleClipTop(0,100)==0&&consoleClipTop(1,100)==100&&consoleClipTop(-1,100)==0&&consoleClipTop(.1f,100)==12,"console clipping bounds");
    expect(gameplayVisible(memory,b,profile),"gameplay visible");
    put(player.data(),0,b+0x123456); expect(!gameplayVisible(memory,b,profile),"incorrect player type hidden"); put(player.data(),0,b+profile.playerVtableRva);
    player[profile.playerHudOffset+profile.hudPausedOffset]=1; expect(!gameplayVisible(memory,b,profile),"pause hidden"); player[profile.playerHudOffset+profile.hudPausedOffset]=0;
    put(menu.data(),0x90,int(2)); expect(!gameplayVisible(memory,b,profile),"HUD menu hidden"); put(menu.data(),0x90,int(-1));
    put(menu.data(),0x94,int(2)); expect(!gameplayVisible(memory,b,profile),"menu transition hidden"); put(menu.data(),0x94,int(-1));
    put(menu.data(),0x80,int(1)); expect(!gameplayVisible(memory,b,profile),"popup hidden"); put(menu.data(),0x80,int(0));
    put(system.data(),0x44,uint32_t(0)); expect(!gameplayVisible(memory,b,profile),"main menu/loading hidden"); put(system.data(),0x44,uint32_t(2));
    put(map.data(),fixturePlayerOffset,uintptr_t(0)); expect(!gameplayVisible(memory,b,profile),"no level player hidden");
    // A live convex wall: activation, removal, respawn and movement use physics state.
    put(poly.data(),0x22,uint8_t(1));
    put(poly.data(),0x20,uint16_t(2));
    put(poly.data(),0x42,uint16_t(8)); put(poly.data(),0x44,uint16_t(0x70-0x42));
    put(poly.data(),0x54,uint16_t(6)); put(poly.data(),0x56,uint16_t(0xf0-0x54));
    put(poly.data(),0x58,uint16_t(24)); put(poly.data(),0x5a,uint16_t(0x108-0x58));
    for(unsigned i=0;i<8;++i) { float point[4]{i&1?1.f:-1.f,i&2?2.f:-2.f,i&4?3.f:-3.f,0}; memcpy(poly.data()+0x70+16*i,point,16); }
    const uint8_t corners[24]{0,1,3,2,4,6,7,5,0,4,5,1,2,3,7,6,0,2,6,4,1,5,7,3};
    memcpy(poly.data()+0x108,corners,24);
    for(unsigned i=0;i<6;++i) { put(poly.data(),0xf0+i*4,uint16_t(i*4)); poly[0xf0+i*4+2]=4; }
    uintptr_t root=reinterpret_cast<uintptr_t>(poly.data());
    put(entity.data(),0,b+profile.wallVtableRva); put(entity.data(),0x1d0,reinterpret_cast<uintptr_t>(physics.data()));
    put(physics.data(),0x14,uint32_t(2)); put(physics.data(),0x44,uint32_t(8)); put(physics.data(),0x88,uint32_t(1));
    put(physics.data(),0x1c0,reinterpret_cast<uintptr_t>(&root));
    float axis[9]{1,0,0,0,1,0,0,0,1},origin[3]{10,20,30}; memcpy(physics.data()+0x8c,axis,36); memcpy(physics.data()+0xb0,origin,12);
    uintptr_t row[4]{1,reinterpret_cast<uintptr_t>(entity.data()),0,0};
    put(map.data(),fixtureEntitiesOffset,reinterpret_cast<uintptr_t>(row)); put(map.data(),fixtureEntitiesOffset+8,uint32_t(1));
    LiveWalls walls; walls.refresh(b,profile);
    expect(walls.meshes.size()==1&&walls.meshes[0].geometry->triangles.size()==36&&walls.meshes[0].geometry->lines.size()==24,"exact live convex topology");
    expect(walls.meshes[0].bounds[0]==9&&walls.meshes[0].bounds[5]==33,"live world transform");
    const EntityReference wallRef=walls.meshes[0].entity;
    expect(wallRef.address==reinterpret_cast<uintptr_t>(entity.data())&&wallRef.id==1&&wallRef.generation==0&&
           wallRef.map==reinterpret_cast<uintptr_t>(map.data()),"render mesh retains its map-scoped entity identity");
    expect(readEntityStatus(memory,wallRef,b,profile)==EntityStatus::Enabled,"inspector validates live entity slot");
    put(row,4,uint32_t(7));
    expect(readEntityStatus(memory,wallRef,b,profile)==EntityStatus::Removed,"inspector rejects reused generations at the same address");
    put(row,4,uint32_t(0));
    put(physics.data(),0x44,uint32_t(0x40000000));
    expect(readEntityStatus(memory,wallRef,b,profile)==EntityStatus::Disabled,"inspector distinguishes disabled collision");
    put(physics.data(),0x44,uint32_t(8));
    put(physics.data(),0x44,uint32_t(0x40000000)); walls.refresh(b,profile); expect(walls.meshes.empty(),"disabled collision disappears");
    put(physics.data(),0x44,uint32_t(8)); entity[0xa4]=1; walls.refresh(b,profile); expect(walls.meshes.empty(),"deleted entity disappears"); entity[0xa4]=0;
    put(map.data(),fixtureEntitiesOffset+8,uint32_t(0)); walls.refresh(b,profile); expect(walls.meshes.empty(),"despawned slot disappears");
    put(map.data(),fixtureEntitiesOffset+8,uint32_t(1)); put(physics.data(),0xb0,12.f); walls.refresh(b,profile); expect(walls.meshes.size()==1&&walls.meshes[0].bounds[0]==11,"respawn/movement refreshed");
    put(physics.data(),0x14,uint32_t(7)); walls.refresh(b,profile); expect(walls.meshes.empty(),"rigid wall outside world hidden");
    physics[0x210]=1; walls.refresh(b,profile); expect(walls.meshes.size()==1,"rigid wall added to world");
    const uintptr_t triggerGetterOffset=profile.typeGetterLimitRva-16;
    const uintptr_t triggerVtable=b+0x200000,triggerGetter=b+triggerGetterOffset,triggerInfo=b+0x220000;
    put(base,0x200000+16,triggerGetter);
    const unsigned char getterCode[]{0x48,0x8d,0x05,0,0,0,0,0xc3};
    memcpy(base+triggerGetterOffset,getterCode,sizeof(getterCode));
    put(base,triggerGetterOffset+3,static_cast<int32_t>(triggerInfo-(triggerGetter+7)));
    const char triggerName[]="idTrigger_Test"; put(base,0x220000,reinterpret_cast<uintptr_t>(triggerName));
    put(entity.data(),0,triggerVtable); put(physics.data(),0x44,uint32_t(0x4000));
    LiveWalls triggers; triggers.refresh(b,profile,true);
    expect(triggers.triggers==1&&triggers.meshes.size()==1&&triggers.meshes[0].kind==0,"active trigger decoded in both profiles");
    expect(triggers.observedTriggerClasses.count("idTrigger_Test")==1,"scanner discovers concrete trigger classes on every profile");
    const char* instanceName="trigger/props/pickup_123";
    put(entity.data(),0x48,reinterpret_cast<uintptr_t>(instanceName));
    std::array<uintptr_t,2> definition{0,reinterpret_cast<uintptr_t>("trigger/ai/test")};
    put(entity.data(),0xa8,reinterpret_cast<uintptr_t>(definition.data()));
    const TriggerPathLayout pathLayout{0x48,0xa8,8};
    triggers.refresh(b,profile,true,true,true,1000,pathLayout);
    expect(triggers.meshes[0].triggerNameKnown&&triggers.meshes[0].triggerPath=="trigger/props/"&&
           triggers.observedTriggerPaths.count("idTrigger_Test|trigger/props/")==1,"scanner copies and discovers name folders on every profile");
    expect(triggers.meshes[0].triggerDefinitionPath=="trigger/ai/"&&triggers.observedTriggerPaths.count("idTrigger_Test|trigger/ai/")==1,"scanner copies and discovers definition paths on every profile");
    put(entity.data(),0x48,reinterpret_cast<uintptr_t>("flat_trigger_123"));
    triggers.refresh(b,profile,true,true,true,1050,pathLayout);
    expect(!triggers.meshes[0].triggerNameKnown&&triggers.meshes[0].triggerPath.empty()&&triggers.meshes[0].triggerDefinitionPath=="trigger/ai/","flat instance name has no artificial folder and keeps its resource subtype");
    put(entity.data(),0x48,reinterpret_cast<uintptr_t>(instanceName));
    triggers.refresh(b,profile,true,true,true,1075,pathLayout);
    put(physics.data(),0x1c0,uintptr_t(0)); triggers.refresh(b,profile,true,true,true,1100,pathLayout);
    expect(triggers.meshes[0].historical&&triggers.meshes[0].triggerPath=="trigger/props/","historical geometry retains its copied name folder");
    expect(triggers.meshes[0].triggerDefinitionPath=="trigger/ai/","historical geometry retains its copied resource folder");
    put(physics.data(),0x1c0,reinterpret_cast<uintptr_t>(&root));
    expect(triggers.meshes[0].entity.className=="idTrigger_Test","inspector retains the actual trigger class");
    put(physics.data(),0x44,uint32_t(0x40004000)); triggers.refresh(b,profile,true);
    expect(triggers.meshes.empty(),"disabled trigger filtered in both profiles");
    {
        LiveWalls audit;
        put(physics.data(),0x14,uint32_t(2)); put(physics.data(),0x44,uint32_t(0x4000));
        audit.refresh(b,profile,true,true,true,1000);
        expect(audit.meshes.size()==1&&audit.meshes[0].changedAt==0,"initial discovery is not an activation event");
        put(physics.data(),0x44,uint32_t(0x40000000)); audit.refresh(b,profile,true,true,true,1100);
        expect(audit.disabled==1&&audit.meshes[0].volumeState==EntityStatus::Disabled&&!audit.meshes[0].historical,"inactive trigger keeps its validated current shape");
        expect(audit.meshes[0].changedAt==1100,"activation state change is timestamped");
        put(physics.data(),0x1c0,uintptr_t(0)); audit.refresh(b,profile,true,true,true,1200);
        expect(audit.meshes.size()==1&&audit.meshes[0].historical&&audit.meshes[0].geometryAt==1100&&audit.meshes[0].volumeState==EntityStatus::Disabled,"disabled trigger with released shape uses an explicitly historical snapshot");
        put(physics.data(),0x1c0,reinterpret_cast<uintptr_t>(&root)); put(physics.data(),0x44,uint32_t(0x4000));
        audit.refresh(b,profile,true,true,true,1300);
        expect(audit.meshes[0].volumeState==EntityStatus::Enabled&&!audit.meshes[0].historical&&audit.meshes[0].changedAt==1300,"reactivation replaces snapshot with live geometry");
        put(entity.data(),0x1d0,uintptr_t(0)); audit.refresh(b,profile,true,true,true,1400);
        expect(audit.meshes[0].volumeState==EntityStatus::Unavailable&&audit.meshes[0].historical,"read failure is not reported as a disabled or removed object");
        put(entity.data(),0x1d0,reinterpret_cast<uintptr_t>(physics.data())); entity[0xa4]=1;
        audit.refresh(b,profile,true,true,true,1500);
        expect(audit.meshes[0].volumeState==EntityStatus::Removed,"deleted flag positively identifies a removed entity");
        entity[0xa4]=0; put(row,4,uint32_t(8)); audit.refresh(b,profile,true,true,true,1600);
        expect(audit.meshes.size()==2,"reused pointer keeps the old snapshot separate from the new generation");
        audit.refresh(b,profile,true,true,true,17000);
        expect(audit.meshes.size()==1&&audit.meshes[0].entity.generation==8,"old snapshots expire without removing live new generations");
        put(map.data(),fixtureEntitiesOffset+8,uint32_t(0)); audit.refresh(b,profile,true,true,true,17100);
        expect(audit.removed==1,"absence from a successfully read entity table identifies removal");
        audit.resetHistory(); put(map.data(),fixtureEntitiesOffset+8,uint32_t(1)); put(physics.data(),0x1c0,uintptr_t(0));
        audit.refresh(b,profile,true,true,true,17200);
        expect(audit.meshes.empty(),"level reset never replays an old shape when the current shape is unavailable");
        put(row,4,uint32_t(0)); put(physics.data(),0x1c0,reinterpret_cast<uintptr_t>(&root));
        put(entity.data(),0,b+profile.wallVtableRva); put(physics.data(),0x44,uint32_t(0x40000000));
        LiveWalls coldWall; coldWall.refresh(b,profile,true,true,true,18000);
        expect(coldWall.meshes.empty(),"unidentified NOCOLLISION props are not guessed to be invisible walls");
        put(physics.data(),0x44,uint32_t(0x40000008)); coldWall.refresh(b,profile,true,true,true,18100);
        expect(coldWall.disabled==1,"explicit playerclip contents identifies an initially disabled wall");
        put(physics.data(),0x44,uint32_t(0x40000000)); coldWall.refresh(b,profile,true,true,true,18200);
        expect(coldWall.disabled==1,"previously identified wall remains identifiable after contents are cleared");
        put(physics.data(),0x44,uint32_t(8));
    }
    put(entity.data(),0,b+profile.wallVtableRva); put(physics.data(),0x44,uint32_t(8));
    // Discover the map through the same live chain as production; no filename list.
    std::vector<unsigned char> havok(0x210c0);
    const std::string mapA="game/dlc2/e5m1_spear/e5m1_spear",mapB="game/dlc/e4m1_rig/e4m1_rig";
    put(map.data(),0x20,reinterpret_cast<uintptr_t>(mapA.c_str())); put(map.data(),0x28,uint32_t(mapA.size()));
    put(map.data(),fixturePlayerOffset,reinterpret_cast<uintptr_t>(player.data())); put(player.data(),0x1d0,reinterpret_cast<uintptr_t>(physics.data()));
    put(physics.data(),0x80,reinterpret_cast<uintptr_t>(havok.data())); put(havok.data(),0x210b0,reinterpret_cast<uintptr_t>(&root));
    LevelIdentity levelA=readLevelIdentity(memory,b,profile); expect(levelA.name==mapA&&levelA.world==root,"current map identity");
    RuntimeSceneBuilder builder; auto worldA=builder.build(levelA);
    expect(worldA&&worldA->meshes.size()==1&&worldA->triangles==12&&worldA->unsupported==0,"runtime world decoding and BVH");
    expect(!worldA->meshes[0].geometry->convexSolid,"legacy unknown-contents world geometry is visible but never used as a subtraction solid");
    // Static Havok leaves carry gameplay contents in a validated idHavokShape table.
    // Projectile/query-only leaves are skipped; solid and playerclip leaves remain.
    std::vector<unsigned char> contentsWrapper(0x58),contentsRows(0x58);
    uintptr_t wrapperAddress=reinterpret_cast<uintptr_t>(contentsWrapper.data());
    uintptr_t rowsAddress=reinterpret_cast<uintptr_t>(contentsRows.data());
    put(contentsWrapper.data(),0x08,rowsAddress); put(contentsWrapper.data(),0x10,uint32_t(1));
    put(contentsRows.data(),0x00,wrapperAddress); put(poly.data(),0x30,rowsAddress);
    put(contentsRows.data(),0x08,uint32_t(0x2));
    auto queryOnly=builder.build(levelA);
    expect(queryOnly&&queryOnly->meshes.empty()&&queryOnly->nonBlocking==1,"query-only world shape filtered");
    put(contentsRows.data(),0x08,uint32_t(0x40000001));
    queryOnly=builder.build(levelA);
    expect(queryOnly&&queryOnly->meshes.empty(),"disabled world collision filtered");
    put(contentsRows.data(),0x08,uint32_t(0x1));
    worldA=builder.build(levelA);
    expect(worldA&&worldA->meshes.size()==1&&worldA->nonBlocking==0,"player-solid world shape retained");
    expect(worldA->meshes[0].geometry->convexSolid,"verified SOLID native convex leaves may supply subtraction volumes");
    put(contentsRows.data(),0x08,uint32_t(0x8));
    worldA=builder.build(levelA);
    expect(worldA&&worldA->meshes.size()==1,"playerclip world shape retained");
    expect(worldA->meshes[0].geometry->convexSolid,"verified PLAYERCLIP native convex leaves may supply subtraction volumes");
    put(contentsRows.data(),0x08,uint32_t(0x80));
    auto shotOnly=builder.build(levelA);
    expect(shotOnly&&shotOnly->meshes.size()==1&&shotOnly->meshes[0].kind==3,"SHOTCLIP decoded as a separate world category");
    runtimeRendering=true;runtimeWorld=shotOnly;showCollision=true;showShotCollision=false;
    std::vector<Candidate> shotVisible;gatherVisible(camera,shotVisible);
    expect(shotVisible.empty(),"shot-only world geometry is opt-in");
    showCollision=false;showShotCollision=true;gatherVisible(camera,shotVisible);
    expect(shotVisible.size()==1,"shot toggle independent of ordinary world collision");
    collisionMode=1;std::vector<Vertex> shotVertices;
    const auto shotFill=collectVertices(camera,shotVertices);
    expect(shotFill==shotOnly->meshes[0].geometry->triangles.size()&&!shotVertices.empty(),"fourth category reaches fill and outline renderer");
    expect(shotVertices[0].color[2]==1.f&&shotVertices[0].color[0]==.8f,"rendered shot geometry uses purple");
    put(contentsRows.data(),0x08,uint32_t(0x40000088));
    auto disabledShared=builder.build(levelA);
    expect(disabledShared&&disabledShared->meshes.empty(),"disabled shared SHOTCLIP stays hidden");
    put(contentsRows.data(),0x08,uint32_t(0x88));
    auto shared=builder.build(levelA);
    expect(shared&&shared->meshes.size()==2&&shared->meshes[0].kind==1&&shared->meshes[1].kind==3&&
           shared->meshes[1].geometry->sharedProjectile,"combined PLAYERCLIP and SHOTCLIP reaches both categories");
    runtimeWorld=shared;
    gatherVisible(camera,shotVisible);
    expect(shotVisible.empty(),"legacy projectile mode excludes shared SHOTCLIP");
    showSharedShotCollision=true;
    expect(collectVertices(camera,shotVertices)==shared->meshes[1].geometry->triangles.size(),
           "All clips fills shared SHOTCLIP if World Collision is off");
    showCollision=true;
    const auto sharedFill=collectVertices(camera,shotVertices);
    const auto worldLines=shared->meshes[0].geometry->lines.size();
    expect(sharedFill==shared->meshes[0].geometry->triangles.size()&&shotVertices.size()>sharedFill+2*worldLines,
           "coincident fill is emitted once with multiple fine dashes per edge");
    expect(shotVertices[sharedFill+worldLines-1].color[0]!=.8f&&shotVertices[sharedFill+worldLines].color[0]==.8f,
           "projectile dashes are drawn after the world contours");
    const auto trim=buildProjectileTrim(*shared);
    expect(trim&&trim->replacement[1]==-1&&trim->reasons[1]==ProjectileTrim::NotProjectile,
           "trim preserves shared geometry");
    showShotCollision=false;
    expect(collectVertices(camera,shotVertices)==sharedFill&&shotVertices.size()==sharedFill+worldLines,
           "disabling Projectile Collision suppresses shared dashes");
    showSharedShotCollision=false;
    runtimeWorld.reset();runtimeRendering=false;

    // One compressed leaf can mix world-only, shot-only and shared primitives.
    std::array<unsigned char,112> compressedShape{};
    std::array<unsigned char,0xc0> compressedData{};
    std::array<unsigned char,96> section{};
    std::array<unsigned char,0x58*3> taggedRows{};
    const std::array<uint32_t,3> flags{0x8,0x80,0x88};
    for(unsigned i=0;i<flags.size();++i) {
        put(taggedRows.data(),0x58*i,wrapperAddress);
        put(taggedRows.data(),0x58*i+8,flags[i]);
    }
    put(contentsWrapper.data(),0x08,reinterpret_cast<uintptr_t>(taggedRows.data()));
    put(contentsWrapper.data(),0x10,uint32_t(flags.size()));
    compressedShape[0x22]=9;
    put(compressedShape.data(),0x30,reinterpret_cast<uintptr_t>(taggedRows.data()));
    put(compressedShape.data(),0x50,reinterpret_cast<uintptr_t>(compressedData.data()));
    const std::array<float,6> codec{0,0,1,1,1,1};
    put(section.data(),48,codec);
    section[88]=9;
    put(section.data(),80,uint32_t(3));
    put(section.data(),84,uint32_t(3));
    const std::array<uint32_t,9> packed{0,1,1<<11,2,3,2+(1<<11),4,5,4+(1<<11)};
    const unsigned char primitives[][4]{{0,1,2,2},{3,4,5,5},{6,7,8,8}};
    const unsigned char runs[][4]{{0,0,0,1},{1,0,1,1},{2,0,2,1}};
    auto array=[&](size_t offset,const void* data,uint32_t count) {
        put(compressedData.data(),0x20+offset,reinterpret_cast<uintptr_t>(data));
        put(compressedData.data(),0x20+offset+8,count);
    };
    array(64,section.data(),1); array(80,primitives,3); array(112,packed.data(),9); array(144,runs,3);
    LevelIdentity compressedLevel=levelA;
    compressedLevel.world=reinterpret_cast<uintptr_t>(compressedShape.data());
    auto tagged=builder.build(compressedLevel);
    expect(tagged&&tagged->meshes.size()==3&&tagged->meshes[0].geometry->triangles.size()==6&&
           tagged->meshes[1].geometry->triangles.size()==3&&tagged->meshes[1].bounds[0]==2&&
           tagged->meshes[2].geometry->triangles.size()==3&&tagged->meshes[2].bounds[0]==4&&
           tagged->meshes[2].geometry->sharedProjectile,"compressed primitives classified by their individual contents tags");
    put(contentsWrapper.data(),0x08,rowsAddress);
    put(contentsWrapper.data(),0x10,uint32_t(1));
    put(contentsRows.data(),0x08,uint32_t(0x8));
    builder.cancelled=[] { return true; }; expect(!builder.build(levelA),"obsolete build cancellation");
    RuntimeSceneManager manager; manager.request(levelA,b,profile);
    std::shared_ptr<const RuntimeScene> ready; std::shared_ptr<const RuntimeEntities> live;
    ULONGLONG deadline=GetTickCount64()+3000;
    do { manager.snapshot(levelA,ready,live); if(ready) break; Sleep(1); } while(GetTickCount64()<deadline);
    expect(ready&&ready->level==levelA,"background publication for current map");
    LevelIdentity levelB=levelA; levelB.name=mapB;
    manager.snapshot(levelB,ready,live); expect(!ready&&!live,"never return another map's snapshot");
    // Queue a new level while the old scene still exists; stale jobs cannot publish.
    manager.request(levelB,b,profile); manager.snapshot(levelA,ready,live); expect(!ready&&!live,"old map removed immediately on transition");
    manager.request(levelA,b,profile); deadline=GetTickCount64()+3000;
    do { manager.snapshot(levelA,ready,live); if(ready) break; Sleep(1); } while(GetTickCount64()<deadline);
    expect(ready&&ready->level==levelA,"rapid level switch resolves to latest request"); manager.stop();
    runtimeRendering=true; runtimeWorld.reset(); runtimeEntities.reset();
    std::vector<Candidate> visible; gatherVisible(camera,visible); expect(visible.empty(),"no legacy e1m1 fallback while a level loads");
    runtimeWorld=worldA; gatherVisible(camera,visible); expect(visible.size()==1,"runtime scene replaces legacy map");
    runtimeRendering=false; runtimeWorld.reset();
    put(map.data(),0x20,reinterpret_cast<uintptr_t>(mapB.c_str())); put(map.data(),0x28,uint32_t(mapB.size()));
    expect(readLevelIdentity(memory,b,profile)!=levelA,"map name detects transition even if pointers are reused");
    VirtualFree(base,0,MEM_RELEASE);
    printf("PASS: %s physical collision, level transitions, menus and console.\n",profile.name);
    }
    std::filesystem::remove_all(temporaryRoot);
    puts("PASS: live settings, modes/groups/opacity, disabled outlines, timed transitions/snapshots, deletion vs read failure, slot reuse, level history reset, UI/console clipping, world decoding/BVH, async cancellation and rapid switching.");
}
