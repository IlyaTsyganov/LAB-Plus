#include "../src/level_identity.h"
#include "../src/vulkan_layer.cpp"
#include "../src/player_state_animation.h"
#include "../src/player_state_event_reader.h"
#include "../src/player_state_serializer.h"
#include "../src/player_state_action_reader.h"
#include "../src/player_state_model_clocks.h"
#include "../src/player_state_perks.h"

// Optional integration audit of user-supplied EXEs. They are mapped as data,
// never loaded/executed and never bundled with the source or test suite.
static void requirePort(bool value,const char* why) { if(!value) throw std::runtime_error(why); }
template<class T> static void portPut(uintptr_t at,T value) { memcpy(reinterpret_cast<void*>(at),&value,sizeof(value)); }
#include "praetor_port_audit.h"

static void holdInputChecks() {
    using namespace player11;
    InputFrame frame;
    frame.processed.tick = frame.raw.tick = 20;
    frame.processed.buttons = frame.raw.buttons = HeldActions::forward | HeldActions::mod | (1ull << 22);
    frame.raw.forward = 127;
    requirePort(frame.capture() && frame.capture()->buttons == HeldActions::mod, "filtered movement or dash saved");
    frame.processed.forward = 127;
    const auto actions = frame.capture();
    requirePort(actions && actions->buttons == (HeldActions::mod | HeldActions::forward), "action capture failed");
    frame.raw.inhibited = 1;
    requirePort(!frame.capture(), "inhibited input captured");
    frame.raw.inhibited = 0;
    ++frame.raw.tick;
    requirePort(!frame.capture(), "different input ticks combined");
    InputSample commands[3]{};
    for (auto& command : commands) {
        command.tick = 80;
        command.buttons = 0x80;
        command.right = -39;
    }
    auto read = [&](unsigned i, InputSample& old) { old = commands[i]; return true; };
    int fail = 2;
    auto replace = [&](unsigned i, uint64_t before, uint64_t after) {
        if (int(i) == fail || commands[i].buttons != before) return false;
        commands[i].buttons = after;
        return true;
    };
    requirePort(!continueButtons(*actions, read, replace) && commands[0].buttons == 0x80 &&
        commands[1].buttons == 0x80, "failed edge guard was not rolled back");
    fail = -1;
    commands[1].inhibited = 1;
    requirePort(!continueButtons(*actions, read, replace) && commands[0].buttons == 0x80, "inhibited edge guard");
    commands[1].inhibited = 0;
    requirePort(continueButtons(*actions, read, replace), "fresh command edge guard");
    std::vector<uint64_t> controller(0x9000 / 8);
    const auto at = reinterpret_cast<uintptr_t>(controller.data());
    for (auto off : {0x4188, 0x6680, 0x8b78}) portPut(at + off, int64_t{80});
    std::array<unsigned char, 152> local{};
    local[0x1c] = 123;
    local[16] = 0x80;
    const auto initial = local;
    auto first = overlayCommand(WallMemory{}, at, local.data(), *actions, true);
    auto expected = initial;
    const uint64_t bits = actions->buttons | 0x80;
    memcpy(expected.data() + 16, &bits, sizeof(bits));
    expected[24] = 127;
    requirePort(!first.reason && first.remaining.buttons == actions->buttons && local == expected,
        "new game command, wrong buttons/axes or unowned bytes");
    for (auto off : {0x4188, 0x6680, 0x8b78})
        requirePort(controller[(off + 16) / 8] == actions->buttons, "missing held edge guard");
    local = initial;
    local[16] |= 4;
    auto takeover = overlayCommand(WallMemory{}, at, local.data(), first.remaining, false);
    requirePort(takeover.remaining.buttons == HeldActions::forward && local == expected, "mod take-over");
    local = initial;
    local[9] = 1;
    const auto inhibited = local;
    auto stopped = overlayCommand(WallMemory{}, at, local.data(), takeover.remaining, false);
    requirePort(stopped.reason && !stopped.remaining.buttons && local == inhibited, "inhibited command changed");
    for (const auto& c : commands)
        requirePort(c.buttons == (0x80 | actions->buttons) && c.right == -39 && c.tick == 80, "unrelated input changed");
}

static void abilityBindingChecks(const WallMemory& memory) {
    using namespace player11;
    std::vector<unsigned char> bytes(0x3b468);
    std::array<unsigned char, 0x200> dashItem{}, punchItem{}, swordItem{};
    std::array<unsigned char, 96> handles{};
    LiveResources live;
    auto& player = live.player;
    player = reinterpret_cast<uintptr_t>(bytes.data());
    portPut(player + dashboard + 16, player);
    auto grant = [&](auto& data, size_t index, uint32_t token) {
        const auto address = reinterpret_cast<uintptr_t>(data.data());
        const auto slot = reinterpret_cast<uintptr_t>(handles.data() + index * 32);
        const auto decl = uintptr_t{1000} + index;
        portPut(slot, token);
        portPut(slot + 8, address);
        portPut(address + 0x38, decl);
        portPut(address + 0x40, 1);
        portPut(address + 0x47, uint8_t{1});
        portPut(address + 0xb0, player);
        return TimerInventoryItem{address, decl, player, slot, token, 1, true};
    };
    live.dash = grant(dashItem, 0, 7);
    live.punch = grant(punchItem, 1, 8);
    live.crucible = grant(swordItem, 2, 9);
    portPut(player + dashDecl, live.dash.decl);
    portPut(live.dash.address + 0x1f8, live.dash.decl);
    portPut(player + gkUpgrades + 0xf8, uintptr_t{123});
    portPut(player + 0x3b2c0, live.crucible.decl);
    for (auto meter : {dashMeter, judgement}) {
        portPut(player + meter + 0x88, player);
        portPut(player + meter + 0x78, uint8_t{1});
        portPut(player + meter + 16, meter == dashMeter ? 100.f : 3.f);
        portPut(player + meter + 0x24, meter == dashMeter ? 2 : 3);
    }
    PlayerAbilities granted;
    granted.dash = DashSnapshot{7, 2, 100, 100, 100};
    granted.punch = BloodPunchSnapshot{8, .5f, false, 0};
    granted.crucible = CrucibleSnapshot{9, 2, 3, 3, 3};
    requirePort(live.abilitiesBound(memory, granted), "Valid grants rejected");
    auto rejectChange = [&](uintptr_t at, auto replacement) {
        decltype(replacement) previous{};
        requirePort(memory.get(at, previous), "Ability fixture read failed");
        portPut(at, replacement);
        requirePort(!live.abilitiesBound(memory, granted), "Changed ability grant accepted");
        portPut(at, previous);
    };
    rejectChange(live.dash.address + 0x118, uint8_t{1});
    portPut(live.dash.address + 0x118, uint8_t{1});
    requirePort(live.abilitiesBound(memory, granted, true), "Active dash preflight rejected");
    portPut(live.dash.address + 0x1c1, uint8_t{1});
    requirePort(!live.abilitiesBound(memory, granted, true), "Queued melee accepted");
    portPut(live.dash.address + 0x1c1, uint8_t{0});
    portPut(live.dash.address + 0x118, uint8_t{0});
    rejectChange(live.dash.slot, uint32_t{77});
    rejectChange(live.dash.address + 0x1f8, uintptr_t{0});
    rejectChange(player + dashMeter + 0x88, uintptr_t{0});
    rejectChange(player + gkUpgrades + 0x100, uintptr_t{124});
    rejectChange(live.punch.address + 0x47, uint8_t{0});
    rejectChange(live.crucible.address + 0xb0, uintptr_t{0});
    rejectChange(live.crucible.slot + 8, live.punch.address);
    rejectChange(player + judgement + 0x15c, uint8_t{1});
    rejectChange(player + judgement + 16, 1.f);
    requirePort(live.abilitiesBound(memory, granted), "Failed to reset fixture grants");
}

static void dashExitChecks(const WallMemory& memory, uintptr_t base) {
    using namespace player11;
    alignas(8) std::array<unsigned char, 0x200> item{};
    alignas(8) std::array<unsigned char, 96> fsm{};
    std::array<uintptr_t, 3> state{0, base + dashService, base + dashExit};
    std::array<uint32_t, 16> transitions{};
    transitions[2] = 0x02020001;
    const auto machine = reinterpret_cast<uintptr_t>(fsm.data());
    const auto ability = reinterpret_cast<uintptr_t>(item.data());
    portPut(ability + 0x118, uint8_t{1});
    portPut(ability + 0x110, machine);
    portPut(machine + 88, ability);
    portPut(machine + 8, 2);
    portPut(machine + 12, 2);
    portPut(machine + 20, -1);
    portPut(machine + 40, reinterpret_cast<uintptr_t>(state.data()));
    portPut(machine + 64, reinterpret_cast<uintptr_t>(transitions.data()));
    portPut(machine + 72, 10);
    portPut(machine + 76, 16);
    const auto original = fsm;
    auto refuse = [&](uintptr_t at, auto change) {
        decltype(change) before{};
        requirePort(memory.get(at, before), "dash fixture");
        portPut(at, change);
        const auto snapshot = fsm;
        requirePort(!requestDashExit(memory, base, ability) && fsm == snapshot, "invalid dash exit accepted");
        portPut(at, before);
    };
    refuse(machine + 20, 6);
    refuse(machine + 12, 1);
    refuse(machine + 8, 3);
    refuse(machine + 88, uintptr_t{0});
    refuse(machine, uint8_t{1});
    refuse(machine + 72, 1);
    refuse(ability + 0x118, uint8_t{0});
    refuse(reinterpret_cast<uintptr_t>(&state[2]), base + dashService);
    refuse(reinterpret_cast<uintptr_t>(&transitions[2]), uint32_t{0x02020003});
    requirePort(requestDashExit(memory, base, ability) && requestDashExit(memory, base, ability),
        "dash exit not requested or not idempotent");
    int requested = 0;
    requirePort(memory.get(machine + 20, requested) && requested == 2, "wrong dash transition");
    portPut(machine + 20, -1);
    requirePort(fsm == original && item[0x118] == 1, "engine-owned dash fields changed");
}

// Exercise the live adapter against private fixture buffers. The starting map
// has a populated Crucible maximum even when the sword is not in inventory.
static void playerMeterPortChecks(const WallMemory& memory) {
    using namespace player11;
    std::vector<unsigned char> playerStorage(0x3b468);
    std::array<unsigned char, 0x930> definitionStorage{};
    std::array<unsigned char, 0x200> displayStorage{};
    std::array<unsigned char, 0x570> ammoStorage{};
    std::array<unsigned char, 0x118> poolStorage{};
    std::array<unsigned char, 32> selectionStorage{};
    const auto player = reinterpret_cast<uintptr_t>(playerStorage.data());
    const auto definition = reinterpret_cast<uintptr_t>(definitionStorage.data());
    const auto display = reinterpret_cast<uintptr_t>(displayStorage.data());
    const auto decl = reinterpret_cast<uintptr_t>(ammoStorage.data());
    const auto pool = reinterpret_cast<uintptr_t>(poolStorage.data());
    const auto selection = reinterpret_cast<uintptr_t>(selectionStorage.data());
    const uintptr_t sword = 1001, ice = 1002, frag = 1003;
    portPut(player + 0x2d308, definition);
    portPut(player + 0x3b2c0, sword);
    portPut(display + 0x160, 3);
    portPut(display + 0x164, 3);
    portPut(decl + 0x3e4, -1);
    portPut(pool + 0x40, 1);
    PlayerState target;
    target.ammo.push_back({"crucible", 300u, 1, 0, 1});
    target.abilities.emplace();
    target.tick = 10000000;
    LiveResources live;
    live.player = player;
    live.pools.push_back({pool, decl, player, 0, 300u, 1, true});
    TimerInventorySnapshot inventory;
    inventory.known = true;
    HudMeters meters;
    auto collect = [&] {
        meters = {};
        return collectMeters(memory, target, live, inventory, display, meters);
    };
    requirePort(collect() && !meters.mask, "Unowned Crucible received a HUD update");
    target.abilities->crucible = CrucibleSnapshot{301u, 0, 1, 3, 3};
    requirePort(collect() && meters.mask == 8 && meters.count == 1 && meters.changes[0].offset == 0x160 &&
        meters.changes[0].from == 3 && !meters.changes[0].to, "Empty Crucible did not clear the charge count");
    portPut(display + 0x160, 0);
    target.abilities->crucible->current = 3;
    requirePort(!collect() && !meters.mask, "Unconfirmed Crucible charges were displayed");
    portPut(player + judgement + 8, 3.f);
    requirePort(collect() && meters.mask == 8 && meters.changes[0].to == 3, "Full Crucible was not restored");
    portPut(display + 0x164, 1);
    requirePort(!collect() && !meters.mask, "Placeholder maximum accepted instead of judgement meter");
    portPut(display + 0x164, 3);

    // Reversed list order prevents assuming currentIndex is the type ID.
    portPut(definition + 0x838, selection);
    portPut(definition + 0x840, 2);
    portPut(definition + 0x844, 2);
    portPut(selection, ice);
    portPut(selection + 12, 1);
    portPut(selection + 16, frag);
    portPut(selection + 28, 0);
    portPut(display + 0x168, ice);
    portPut(display + 0x184, 1);
    portPut(display + 0x1a4, 1);
    portPut(definition + 0x82c, 5000);
    target.equipment[0] = {true, 1, 0, 0, 0, 0};
    target.equipment[1] = {true, 0, 8000000, 4000000, 12000000, 0};
    target.equipment[2] = {true, 1, 0, 0, 0, 13000000};
    requirePort(collect() && meters.mask == 11 && meters.changes[1].to == 12000000 &&
        meters.changes[4].to == 13000000, "Ice, flame and Crucible do not refresh independently");
    portPut(player + equipment, 1);
    requirePort(!collect() && meters.mask == 10, "A pending grenade switch overwrote the other timer");
    portPut(display + 0x168, frag);
    requirePort(collect() && meters.mask == 11 && !meters.changes[1].to && meters.changes[2].to == 1,
        "Ready frag did not clear the shared timer");
}

int wmain(int argc,wchar_t** argv) {
    const bool finisherOnly=argc==4&&std::wstring(argv[3])==L"--finisher-only";
    const bool cvarsOnly=argc==4&&std::wstring(argv[3])==L"--cvars-only";
    const bool playerStatesOnly = argc == 4 && std::wstring(argv[3]) == L"--player-states-only";
    if(argc!=3&&!finisherOnly&&!cvarsOnly&&!playerStatesOnly) { puts("Usage: PatchPortTests retail-exe metadata-rvas.tsv [--finisher-only] OR retail-exe cvar-vtable-rva --cvars-only");return 2; }
    unsigned char* image=nullptr;
    try {
        std::ifstream input(std::filesystem::path(argv[1]),std::ios::binary);
        std::vector<unsigned char> file((std::istreambuf_iterator<char>(input)),{});
        requirePort(file.size()>4096,"EXE missing");
        const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(file.data());
        requirePort(dos->e_magic==IMAGE_DOS_SIGNATURE&&dos->e_lfanew>0&&size_t(dos->e_lfanew)+sizeof(IMAGE_NT_HEADERS64)<file.size(),"Invalid PE");
        const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(file.data()+dos->e_lfanew);
        requirePort(nt->Signature==IMAGE_NT_SIGNATURE&&nt->OptionalHeader.SizeOfImage<0x30000000,"Invalid image");
        image=static_cast<unsigned char*>(VirtualAlloc(nullptr,nt->OptionalHeader.SizeOfImage,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
        requirePort(image!=nullptr,"Cannot allocate data image");const uintptr_t base=reinterpret_cast<uintptr_t>(image);
        memcpy(image,file.data(),nt->OptionalHeader.SizeOfHeaders);
        auto* section=IMAGE_FIRST_SECTION(nt);
        for(unsigned n=0;n<nt->FileHeader.NumberOfSections;++n) {
            requirePort(uint64_t(section[n].VirtualAddress)+section[n].SizeOfRawData<=nt->OptionalHeader.SizeOfImage&&
                uint64_t(section[n].PointerToRawData)+section[n].SizeOfRawData<=file.size(),"Invalid section bounds");
            memcpy(image+section[n].VirtualAddress,file.data()+section[n].PointerToRawData,section[n].SizeOfRawData);
        }
        const auto& reloc=nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];
        const uint64_t delta=base-nt->OptionalHeader.ImageBase;
        for(uint32_t pos=0;pos<reloc.Size;) {
            auto* block=reinterpret_cast<IMAGE_BASE_RELOCATION*>(image+reloc.VirtualAddress+pos);
            requirePort(block->SizeOfBlock>=8&&block->SizeOfBlock<=reloc.Size-pos,"Invalid relocation");
            auto* values=reinterpret_cast<uint16_t*>(block+1);
            for(unsigned i=0;i<(block->SizeOfBlock-8)/2;++i) if(values[i]>>12==IMAGE_REL_BASED_DIR64) {
                const uint64_t offset=uint64_t(block->VirtualAddress)+(values[i]&4095);
                requirePort(offset+8<=nt->OptionalHeader.SizeOfImage,"Relocation outside image");
                *reinterpret_cast<uint64_t*>(image+offset)+=delta;
            }
            pos+=block->SizeOfBlock;
        }
        WallMemory memory{};const auto* profile=detectGameProfile(memory,base);requirePort(profile,"Profile identity failed");
        if(cvarsOnly) {
            const auto* abi=labCvarAbiProfile(*profile);requirePort(abi!=nullptr,"No audited native cvar profile");
            const auto table=base+std::stoull(argv[2],nullptr,0);
            uintptr_t object=table,find=0;requirePort(memory.get(table+32,find),"Missing cvar find method");
            DWORD old=0;
            for(uintptr_t method:{base+abi->construct,base+abi->registerVariable,base+abi->setString,find})
                requirePort(VirtualProtect(reinterpret_cast<void*>(method&~uintptr_t(4095)),4096,PAGE_EXECUTE_READWRITE,&old)!=0,"Cannot mark private code fixture pages");
            const auto slot=base+profile->imageSize-256;portPut(slot-8,reinterpret_cast<uintptr_t>(&object));
            LabCommandSystem command{};command.slot=slot;
            auto system=resolveLabCvarSystem(memory,command,base,*profile);requirePort(bool(system),"Retail cvar RTTI/find ABI failed");
            requirePort(bool(resolveLabCvarFactory(memory,system,base,*profile)),"Retail constructor/register/set signatures failed");
            image[abi->construct]^=1;requirePort(!resolveLabCvarFactory(memory,system,base,*profile),"Changed retail constructor accepted");image[abi->construct]^=1;
            printf("PASS %s: native cvar RTTI, find, constructor, registration, setter and corruption guards; EXE mapped as data only.\n",profile->name);
            VirtualFree(image,0,MEM_RELEASE);return 0;
        }
        std::ifstream metadata{std::filesystem::path(argv[2])};std::string line;
        std::unordered_map<std::string,uintptr_t> addresses;
        while(std::getline(metadata,line)) {auto tab=line.find('\t');if(tab!=std::string::npos)addresses[line.substr(0,tab)]=base+std::stoull(line.substr(tab+1),nullptr,0);}
        std::unordered_map<std::string,GraphType> schemas;
        GraphLookup lookup=[&](const std::string& type)->const GraphType& {
            auto found=schemas.find(type);if(found!=schemas.end())return found->second;
            auto address=addresses.find(type);if(address==addresses.end()) {printf("Missing type: %s\n",type.c_str());static const GraphType empty;return empty;}
            return schemas.emplace(type,readGraphType(memory,address->second,type)).first->second;
        };
        if (playerStatesOnly) {
            requirePort(profile == &kProfile11, "Player states require retail 1.1");
            requirePort(player11::layoutMatches(lookup), "Player state fields differ");
            requirePort(player11::inputLayoutMatches(lookup), "Player input fields differ");
            requirePort(player11::inputCodeMatches(memory, base), "Player input services differ");
            requirePort(player11::handPhaseLayoutMatches(lookup), "Unexpected hands animation layout");
            requirePort(player11::clipLayoutMatches(lookup), "Unexpected hands clip layout");
            requirePort(player11::graphRouteLayoutMatches(lookup), "Unexpected graph route layout");
            requirePort(player11::handSubwebLayoutMatches(lookup), "Unexpected hands subweb layout");
            requirePort(player11::eventLayoutMatches(lookup), "Unexpected world event layout");
            requirePort(player11::serializerLayoutMatches(lookup), "Unexpected save serializer layout");
            std::unordered_multimap<std::string, std::string> children;
            for (const auto& entry : addresses) {
                uintptr_t name = 0;
                if (memory.get(entry.second + 8, name) && name)
                    children.emplace(readEntityText(memory, name, 96), entry.first);
            }
            std::vector<std::string> hierarchy{"idWeapon"};
            for (size_t i = 0; i < hierarchy.size(); ++i) {
                const auto range = children.equal_range(hierarchy[i]);
                for (auto it = range.first; it != range.second; ++it) {
                    requirePort(comboChainWeaponClass(it->second, lookup), "Invalid inventory subclass");
                    hierarchy.push_back(it->second);
                }
            }
            const auto descendants = unsigned(hierarchy.size() - 1);
            requirePort(descendants == 14, "Incomplete 1.1 weapon hierarchy");
            printf("PASS: base and %u inventory weapon subclasses.\n", descendants);
            requirePort(player11::perkLayoutMatches(lookup), "Unexpected perk layout");
            requirePort(player11::perkCodeMatches(memory, base), "Unexpected perk service");
            auto& activation = *reinterpret_cast<unsigned char*>(base + 0x137e590);
            activation ^= 1;
            requirePort(!player11::perkCodeMatches(memory, base), "Modified activation service accepted");
            activation ^= 1;
            for (auto& f : schemas.at("idDeclPerk").fields) {
                if (f.name != "disablePerkWhenActivated") continue;
                ++f.offset;
                requirePort(!player11::perkLayoutMatches(lookup), "Changed mutual exclusion accepted");
                --f.offset;
            }
            requirePort(player11::modelClockLayoutMatches(lookup), "Unexpected module clock layout");
            requirePort(player11::actionLayoutMatches(lookup), "Unexpected action clock layout");
            requirePort(player11::windupLayoutMatches(lookup), "Unexpected charge event layout");
            requirePort(player11::playerCodeMatches(memory, base + 0x5eed00, 256, 0x3a5099cf42ccc96full) &&
                player11::playerCodeMatches(memory, base + 0x5ef840, 256, 0xa38ba4ddaefc6280ull) &&
                player11::playerCodeMatches(memory, base + 0x199d7e0, 128, 0x2d87b41fbd2e0626ull), "Charge services changed");
            requirePort(player11::bladeLayoutMatches(lookup), "Unexpected Ballista charge layout");
            requirePort(player11::idleLayoutMatches(lookup), "Unexpected animation seek layout");
            for (auto& f : schemas.at("idWeapon::chargeParms_t").fields) {
                if (f.name != "chargeDuration") continue;
                ++f.offset;
                requirePort(!player11::bladeLayoutMatches(lookup), "Moved charge clock accepted");
                --f.offset;
            }
            requirePort(player11::actorAnimationLayoutMatches(lookup), "Unexpected AI animation layout");
            requirePort(player11::playerCodeMatches(memory, base + player11::aiWebGetter, 27, 0x266d8b28039b7ad5ull),
                "Unexpected AI graph binding");
            for (auto& f : schemas.at("idMD6LeafPlay").fields) {
                if (f.name == "syncDataIndex") {
                    ++f.offset;
                    requirePort(!player11::actorAnimationLayoutMatches(lookup), "Moved animation channel accepted");
                    --f.offset;
                }
                if (f.name != "lastEventFrame") continue;
                ++f.offset;
                requirePort(!player11::clipLayoutMatches(lookup), "Moved clip event frame accepted");
                --f.offset;
            }
            for (auto& f : schemas.at("idAnimEventHandler").fields) {
                if (f.name != "nextEventToFetch") continue;
                ++f.offset;
                requirePort(!player11::handPhaseLayoutMatches(lookup), "Moved animation cursor accepted");
                --f.offset;
            }
            requirePort(player11::resetLayoutMatches(lookup), "Unexpected hands reset parameters");
            requirePort(player11::resetCodeMatches(memory, base), "Unexpected hands reset service");
            for (auto rva : {player11::setQuickSlot, player11::resetHands, player11::resetHands + 1450,
                    player11::resetHands + 2200, player11::dispatchHandsReset}) {
                image[rva] ^= 1;
                requirePort(!player11::resetCodeMatches(memory, base), "Changed reset code accepted");
                image[rva] ^= 1;
            }
            requirePort(player11::actorLayoutMatches(lookup), "Unexpected AI health layout");
            for (auto& f : schemas.at("idAI2").fields) {
                if (f.name != "aiHealth") continue;
                ++f.offset;
                requirePort(!player11::actorLayoutMatches(lookup), "Moved AI health field accepted");
                --f.offset;
            }
            requirePort(player11::actorMotionLayoutMatches(lookup), "Unexpected AI motion layout");
            requirePort(player11::actorMotionCodeMatches(memory, base), "Unexpected AI movement service");
            for (auto rva : {player11::aiSetVelocity, player11::aiSetOrigin, player11::aiRefresh,
                player11::aiEntityTable + 0x448, player11::aiPhysicsTable + 0x40, 0xa485b0u, 0xd41ee0u,
                player11::jobSystemTable + 0x108, player11::getWorker, player11::aiPlaceBody, 0x21aaab0u, 0xbcc0e0u,
                player11::aiPhysicsTable + 0x6f0, 0xa3afd0u, 0x4d5630u, 0xa3a300u}) {
                image[rva] ^= 1;
                requirePort(!player11::actorMotionCodeMatches(memory, base), "Changed AI movement service accepted");
                image[rva] ^= 1;
            }
            requirePort(player11::worldLayoutMatches(lookup), "Unexpected world layout");
            for (auto& f : schemas.at("idBloatedEntity").fields) {
                if (f.name != "poolState") continue;
                ++f.offset;
                requirePort(!player11::worldLayoutMatches(lookup), "Moved entity pool field accepted");
                --f.offset;
            }
            requirePort(player11::selectionLayoutMatches(lookup), "Unexpected weapon selection layout");
            requirePort(player11::selectionCodeMatches(memory, base), "Unexpected weapon selection service");
            for (auto rva : {player11::replacePrimary, 0x1739fcau, 0x19866a0u, 0x173c440u, 0x1656cc0u}) {
                image[rva] ^= 1;
                requirePort(!player11::selectionCodeMatches(memory, base), "Changed selection code accepted");
                image[rva] ^= 1;
            }
            for (auto& f : schemas.at("idInventoryItem").fields) {
                if (f.name != "quickSlot") continue;
                ++f.offset;
                requirePort(!player11::selectionLayoutMatches(lookup), "Moved quick slot accepted");
                --f.offset;
            }
            {
                const auto player = base + profile->imageSize - 0x8000;
                const auto at = player + 0x6488;
                portPut(at, int64_t{-1});
                requirePort(!player11::markInstantSelection(memory, player), "No slot consumed");
                portPut(at, int64_t{1});
                requirePort(!player11::markInstantSelection(memory, player), "Other slot consumed");
                portPut(at, int64_t{0});
                int slot = -1, instant = 0;
                requirePort(player11::markInstantSelection(memory, player) &&
                    memory.get(at, slot) && !slot && memory.get(at + 4, instant) && instant == 1 &&
                    !player11::markInstantSelection(memory, player), "Instant selection was not exclusive");
            }
            playerMeterPortChecks(memory);
            holdInputChecks();
            abilityBindingChecks(memory);
            requirePort(player11::dashExitLayoutMatches(lookup), "Unexpected dash transition layout");
            requirePort(player11::dashExitCodeMatches(memory, base), "Unexpected dash exit branch");
            dashExitChecks(memory, base);
            for (auto rva : {player11::dashService, player11::dashEndBranch, player11::dashExit}) {
                image[rva] ^= 1;
                requirePort(!player11::dashExitCodeMatches(memory, base), "Changed dash code accepted");
                image[rva] ^= 1;
            }
            for (auto& f : schemas.at(player11::dashMachine).fields) {
                if (f.name != "activeTransitionId") continue;
                ++f.offset;
                requirePort(!player11::dashExitLayoutMatches(lookup), "Moved dash request field accepted");
                --f.offset;
            }
            requirePort(player11::abilityHudMatches(memory, base, lookup), "Unexpected ability HUD");
            image[player11::bloodPunchRedraw] ^= 1;
            requirePort(!player11::abilityHudMatches(memory, base, lookup), "Changed Blood Punch redraw accepted");
            image[player11::bloodPunchRedraw] ^= 1;
            for (const char* type : {"idAbility_Dash", "idGK_UpgradeHandler", "idDashMeter", "idPlayerDashboard"}) {
                for (auto& f : schemas.at(type).fields) {
                    if (f.name != "minNextUseTime" && f.name != "bloodPunchChargePercent" &&
                        f.name != "remainingPauseTime" && f.name != "judgementMeter") continue;
                    ++f.offset;
                    requirePort(!player11::layoutMatches(lookup), "Changed ability field accepted");
                    --f.offset;
                }
            }
            requirePort(player11::placementCodeMatches(memory, base), "Unexpected setviewpos code");
            requirePort(player11::hudLayoutMatches(lookup), "Unexpected HUD fields");
            requirePort(player11::hudCodeMatches(memory, base), "Unexpected HUD redraw code");
            requirePort(player11::meterCodeMatches(memory, base), "Unexpected equipment HUD update code");
            for (auto rva : {0x12d8d24, 0x12d8dab, 0x12d8bf2, 0x12d8c6c, 0x12da0c4}) {
                image[rva] ^= 1;
                requirePort(!player11::meterCodeMatches(memory, base), "Changed meter update accepted");
                image[rva] ^= 1;
            }
            for (auto& f : schemas.at("idHUD_WeaponInfo").fields) {
                if (f.name != "equipmentNumUses" && f.name != "flameBelchCooldownEndTime" &&
                    f.name != "crucibleCharge" && f.name != "chainsawAmmo" && f.name != "updateFlags") continue;
                ++f.offset;
                requirePort(!player11::hudLayoutMatches(lookup), "Changed equipment HUD field accepted");
                --f.offset;
            }
            requirePort(player11::vitalLayoutMatches(lookup), "Unexpected HP/armor fields");
            requirePort(player11::vitalCodeMatches(memory, base), "Unexpected HP/armor redraw code");
            for (auto rva : {player11::barsRedraw, player11::warningRedraw, 0x12bc8b0u}) {
                image[rva] ^= 1;
                requirePort(!player11::vitalCodeMatches(memory, base), "Changed health redraw accepted");
                image[rva] ^= 1;
            }
            for (auto& f : schemas.at("idHUD_HealthInfo::ComponentDescriptor").fields) {
                if (f.name != "currentValue") continue;
                ++f.offset;
                requirePort(!player11::vitalLayoutMatches(lookup), "Changed health field accepted");
                --f.offset;
            }
            image[player11::ammoRedraw + 1200] ^= 1;
            requirePort(!player11::hudCodeMatches(memory, base), "Modified HUD redraw accepted");
            for (auto& f : schemas.at("idHUD_WeaponInfo").fields) {
                if (f.name == "currentAmmoCount") ++f.offset;
            }
            requirePort(!player11::hudLayoutMatches(lookup), "Modified HUD counter accepted");
            image[0x12927f0] ^= 1;
            requirePort(!player11::placementCodeMatches(memory, base), "Changed placement code accepted");
            for (auto& f : schemas.at("idHavokPhysics_Player").fields) {
                if (f.name != "lastOnGroundPosition") continue;
                ++f.offset;
                requirePort(!player11::layoutMatches(lookup), "Changed ledge layout accepted");
                --f.offset;
            }
            requirePort(player11::layoutMatches(lookup), "Failed to restore fixture field");
            auto& field = schemas.at("idPlayer").fields;
            for (auto& f : field) {
                if (f.name == "playerHealth") ++f.offset;
            }
            requirePort(!player11::layoutMatches(lookup), "Changed player layout accepted");
            puts("PASS: 1.1 player fields, equipment and Crucible bindings, placement handler and changed-code/layout rejection (data only).");
            VirtualFree(image, 0, MEM_RELEASE);
            return 0;
        }
        if(finisherOnly) {
            requirePort(syncPreviewProfile(*profile),"Finisher layout unavailable for this EXE");
            const SyncPatchScope scope(*profile);
            requirePort(syncPreviewCode(memory,base)&&syncNearestChoiceProfile(memory,base),"Finisher selector or code guard failed");
            requirePort(syncPreviewLayouts(lookup),"Finisher reflection guard failed");
            requirePort(syncAuthoredNodeLayouts(lookup),"Finisher animation web layout failed");
            if(syncPatch().modern) {
                unsigned char empty=1;
                requirePort(memory.get(base+syncPatch().emptyEquipment,empty)&&empty==0,"Finisher empty equipment reference failed");
                auto& codeByte=image[syncPatch().code[0].rva];
                codeByte^=1;
                requirePort(!syncPreviewCode(memory,base),"Modified instruction passed the finisher guard");
                codeByte^=1;
            }
            printf("PASS: %s finisher code, selection and reflected layouts.\n",profile->name);
            VirtualFree(image,0,MEM_RELEASE);
            return 0;
        }
        const auto* code=observationCodeProfile(*profile);requirePort(code,"Observation profile missing");
        requirePort(auditSyncReleaseRegistration(memory,base,*profile),"Retail release-event registration/signature differs from fixture");
        requirePort(comboChainWeaponClass("idWeapon",lookup),"CSC base weapon metadata failed");
        unsigned cscSubclasses=0;
        for(const char* type:{"idPlasmaRifleCharged","idChaingun","idDoubleBarrelShotgun","idBFG","idChainsaw"}) {
            if(!addresses.count(type)){printf("CSC optional type not indexed: %s\n",type);continue;}
            if(!comboChainWeaponClass(type,lookup))printf("CSC rejected reflected weapon subclass: %s\n",type);
            requirePort(comboChainWeaponClass(type,lookup),"CSC weapon inheritance failed");++cscSubclasses;
        }
        for(const char* property:{"modChangeAnimPlaying","isFireAnimPlaying","isWeaponFiring","weaponWillFire","weaponWillDryfire","weaponFireAborted"})
            requirePort(bool(resolveTechBoolProperty(memory,base,*profile,lookup,"idHands::handsFlags_t",property)),"CSC animation property getter failed");
        const auto* flameConfig=timerField(lookup,"idDeclPlayerProps","flameBelchCooldownTimeMS");
        const bool flameMaximum=flameConfig&&flameConfig->ops.empty()&&flameConfig->size==4&&
            (flameConfig->type=="int"||flameConfig->type=="idTypesafeTime < int , millisecondUnique_t , 1000 >");
        printf("CSC: base and %u reflected subclasses verified; six animation getters verified. Flame maximum fallback metadata: %s.\n",cscSubclasses,flameMaximum?"available":"unavailable (runtime duration may still supply maximum)");
        auto layout=resolveEnemyTelemetryLayout(lookup);
        if(!layout.valid) {
            printf("Health layout: pending=%d think=%x name=%x health=%x lists=%zu\n",layout.pending,layout.think,layout.name,layout.health,layout.lists.size());
            for(const auto& entry:schemas) {
                printf("Schema %s complete=%d size=%u parent=%s fields=%zu\n",entry.first.c_str(),entry.second.complete,entry.second.size,entry.second.parent.c_str(),entry.second.fields.size());
                if(entry.first=="idAIHealth"||entry.first.find("idShieldHealthT")==0||entry.first.find("idHealthT")==0)
                    for(const auto& field:entry.second.fields) printf("  %s %s %s off=%x size=%u\n",field.name.c_str(),field.type.c_str(),field.ops.c_str(),field.offset,field.size);
            }
        }
        requirePort(layout.valid,"Retail health reflection failed");
        uint32_t pain=~0u;requirePort(resolveEnemyStaggerPointer(memory,base,*profile,layout,pain),"Stagger getters failed");
        const auto* bats=configuredBatsCode(*profile);requirePort(bats&&configuredBatsFingerprint(memory,base,*profile,*bats),"BATS fingerprints/constants failed");
        uint32_t native=0;
        auto desired=techField(lookup,"idDeclWeapon","desiredBringupDurationMS"),ms=techField(lookup,"milliToGameTime_t","milliseconds"),
            mods=techField(lookup,"idWeapon","weaponModOverrides"),scale=techField(lookup,"idWeapon::weaponModOverrides_t","bringUpRateScale");
        requirePort(desired&&ms&&mods&&scale&&memory.get(base+bats->calculation+bats->desiredOperand,native)&&native==desired->offset+ms->offset&&
            memory.get(base+bats->calculation+bats->scaleOperand,native)&&native==mods->offset+scale->offset,"BATS code/reflection mismatch");
        // Mutate ONLY our private data copy. The actual retail file/game is
        // untouched. Dependency corruption must fail closed.
        image[bats->calculation+32]^=1;requirePort(!configuredBatsFingerprint(memory,base,*profile,*bats),"Changed BATS calculation accepted");image[bats->calculation+32]^=1;
        image[code->finish+10]^=4;requirePort(!resolveEnemyStaggerPointer(memory,base,*profile,layout,pain),"Changed stagger displacement accepted");image[code->finish+10]^=4;
        int32_t relative=0;uint32_t manager=0;uintptr_t getter=0;
        memory.get(base+code->clock+3,relative);const auto mapGlobal=base+code->clock+7+relative;
        memory.get(base+code->clock+22,manager);memory.get(base+code->clock+33,relative);getter=base+code->clock+37+relative;
        memory.get(getter+3,relative);const auto flagGlobal=getter+7+relative;
        std::vector<unsigned char> map(manager+32),flag(32),ticks(192);
        portPut(mapGlobal,reinterpret_cast<uintptr_t>(map.data()));portPut(flagGlobal,reinterpret_cast<uintptr_t>(flag.data()));
        portPut(reinterpret_cast<uintptr_t>(map.data())+manager+16,reinterpret_cast<uintptr_t>(ticks.data()));
        portPut(reinterpret_cast<uintptr_t>(ticks.data())+24,int64_t(9999600));portPut(reinterpret_cast<uintptr_t>(ticks.data())+96,int64_t(4999800));
        auto flame=timerField(lookup,"idPlayer","flameBelchNextUseTime");requirePort(timerTimeField(flame),"Flame timer type mismatch");
        LevelIdentity level{reinterpret_cast<uintptr_t>(map.data()),1,"fixture"};
        auto clock=readGameTimerClock(memory,base,*profile,level,flame->offset);requirePort(clock.valid&&clock.ticks==9999600,"Unscaled clock path failed");
        portPut(reinterpret_cast<uintptr_t>(flag.data())+8,int32_t(1));clock=readGameTimerClock(memory,base,*profile,level,flame->offset);
        requirePort(clock.valid&&clock.ticks==4999800,"Scaled clock domain1 path failed");
        requirePort(!readGameTimerClock(memory,base,*profile,level,flame->offset+8).valid,"Foreign flame offset accepted");
        image[code->clock+28]^=1;requirePort(!readGameTimerClock(memory,base,*profile,level,flame->offset).valid,"Wrong clock domain accepted");image[code->clock+28]^=1;
        memory.get(base+code->powerup+3,relative);const auto overrideGlobal=base+code->powerup+7+relative;
        std::array<unsigned char,24> override{};portPut(overrideGlobal,reinterpret_cast<uintptr_t>(override.data()));portPut(reinterpret_cast<uintptr_t>(override.data())+12,30.f);
        double seconds=0;requirePort(readPowerupLifetimeOverride(memory,base,*profile,seconds)&&seconds==30,"Powerup override decoder failed");
        // Check event getter and reflected ownership even when no live event
        // table or sync exists in this offline image.
        auto participant=timerField(lookup,"idSyncEntity","syncPlayer"),working=timerField(lookup,"idSyncEntity","isCurrentlyWorking");
        requirePort(timerInline(participant,"idManagedClassPtr < idPlayer >",lookup)&&timerBoolField(working)&&
            timerPointer(timerField(lookup,participant->type,"ptr"),"idPlayer"),"Sync ownership schema failed");
        auto eventName=timerField(lookup,"idEventDef","name"),eventNumber=timerField(lookup,"idEventDef","eventnum"),
            eventKind=timerField(lookup,"idEventDef","type"),eventArgs=timerField(lookup,"idEventDef","numargs");
        requirePort(eventName&&eventNumber&&eventKind&&eventArgs,"Event definition metadata failed");
        memory.get(base+code->event+18,relative);const auto eventTable=base+code->event+22+relative;
        const auto eventDefinition=base+profile->imageSize-4096;
        memset(reinterpret_cast<void*>(eventTable),0,4096*8);portPut(eventTable,eventDefinition);
        portPut(eventDefinition+eventName->offset,reinterpret_cast<uintptr_t>("ae_releasePlayerFromSync"));
        portPut(eventDefinition+eventNumber->offset,int32_t(0));portPut(eventDefinition+eventKind->offset,int32_t(2));portPut(eventDefinition+eventArgs->offset,int32_t(1));
        portPut(eventDefinition+timerField(lookup,"idEventDef","formatspec")->offset,reinterpret_cast<uintptr_t>("4"));
        portPut(eventDefinition+timerField(lookup,"idEventDef","argTypes")->offset,reinterpret_cast<uintptr_t>("idMD6Anim*;"));
        portPut(eventDefinition+timerField(lookup,"idEventDef","argNames")->offset,reinterpret_cast<uintptr_t>("anim;"));
        requirePort(syncReleaseEventNumber(memory,base,*profile,lookup)==0,"Retail event getter/schema failed");
        portPut(eventDefinition+eventKind->offset,int32_t(0));requirePort(syncReleaseEventNumber(memory,base,*profile,lookup)<0,"Foreign event kind accepted");
        portPut(eventDefinition+eventKind->offset,int32_t(2));
        auditPraetorPort(memory,base,*profile,lookup,0);
        printf("PASS %s: health stride=%u/max=0x%x; stagger; BATS code/dependencies; clock branches/domain guards; powerup; sync ownership\n",profile->name,layout.componentSize,layout.maximum);
        VirtualFree(image,0,MEM_RELEASE);return 0;
    } catch(const std::exception& error) {fprintf(stderr,"FAIL: %s\n",error.what());if(image)VirtualFree(image,0,MEM_RELEASE);return 1;}
}
