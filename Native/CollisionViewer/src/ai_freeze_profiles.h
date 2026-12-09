#pragma once

#include <cstdint>
#include <cstddef>

// Exact retail image/consumer evidence: docs/validation/ai-freeze-patch-matrix.json.
// Generated from read-only executable audits; no engine code is executed.
struct AiFreezeCodeGuard { uintptr_t rva; size_t length; uint64_t hash; bool release; };
struct AiFreezeNativeProfile {
    uint32_t timestamp, imageSize;
    uintptr_t thinkCvar, physicsCvar, cvarVtable, find, set;
    const AiFreezeCodeGuard* guards;
    size_t guardCount;
};

// 1.0
static constexpr AiFreezeCodeGuard aiFreezeGuards5e794131[]{
    {0x3358e0, 109, 0x3f7e6f3b7b971e03ull, true}, // cvarStaticConstructorWrapper
    {0x335d90, 314, 0x61017db34343dde9ull, true}, // cvarDataConstructor
    {0x336490, 5, 0x854808ed4651ececull, true}, // cvarForcedThunk
    {0x336210, 340, 0x8dac3e0e5de56dcfull, true}, // cvarForcedStringSetter
    {0x413650, 233, 0x6303e1edcce423faull, true}, // cvarFind
    {0x4149d0, 48, 0x78880d52e6f55e21ull, true}, // cvarSystemSetString
    {0x1e9f50, 73, 0x2ea16c9ab30b3de4ull, true}, // ai_enableConstructor
    {0xbbf090, 2472, 0x42a1e54fe35ed788ull, false}, // ai_enableConsumer0
    {0x1ea1d0, 73, 0x75c8e79d46a1d209ull, true}, // ai_enablePhysicsConstructor
    {0xbba660, 427, 0x45da427a02f9c64eull, false}, // ai_enablePhysicsConsumer0
    {0xc64ea0, 818, 0x5892f8d8ddf9770aull, false}, // ai_enablePhysicsConsumer1
};

// 1.1
static constexpr AiFreezeCodeGuard aiFreezeGuards5ec7deca[]{
    {0x3391d0, 109, 0x8ec7bfd0974fd8fbull, true}, // cvarStaticConstructorWrapper
    {0x339660, 314, 0x7077b37cdeba36b6ull, true}, // cvarDataConstructor
    {0x339d90, 5, 0x854808ed4651ececull, true}, // cvarForcedThunk
    {0x339b10, 340, 0xb135f93e8511c630ull, true}, // cvarForcedStringSetter
    {0x417e50, 233, 0x7ecb72600f532611ull, true}, // cvarFind
    {0x4191d0, 48, 0xc447919fd90e5904ull, true}, // cvarSystemSetString
    {0x1ea220, 73, 0x20ab126f8df6b9dcull, true}, // ai_enableConstructor
    {0xbcc310, 2472, 0x296386e58f3410c6ull, false}, // ai_enableConsumer0
    {0x1ea4a0, 73, 0xc5ad5866bd0cfd49ull, true}, // ai_enablePhysicsConstructor
    {0xbc77a0, 427, 0xc02d4a525f63fc52ull, false}, // ai_enablePhysicsConsumer0
    {0xc72800, 818, 0x111aaf5d7687040bull, false}, // ai_enablePhysicsConsumer1
};

// 2.0
static constexpr AiFreezeCodeGuard aiFreezeGuards5eeb0267[]{
    {0x33fe90, 109, 0x92d9a06fe3da97efull, true}, // cvarStaticConstructorWrapper
    {0x340340, 369, 0xd52840503ebf1444ull, true}, // cvarDataConstructor
    {0x340a90, 5, 0x854808ed4651ececull, true}, // cvarForcedThunk
    {0x340810, 340, 0x3ec02044f88f42dbull, true}, // cvarForcedStringSetter
    {0x41e850, 233, 0xe7637834e6ca81f1ull, true}, // cvarFind
    {0x41fbd0, 48, 0x0c28c1da9a5ad09dull, true}, // cvarSystemSetString
    {0x1eb8d0, 73, 0x7b8c565ff908443bull, true}, // ai_enableConstructor
    {0xbe7a00, 2379, 0x709296165c66bbd4ull, false}, // ai_enableConsumer0
    {0x1ebb50, 73, 0xcc0a8e77bbb9a04dull, true}, // ai_enablePhysicsConstructor
    {0xbe3020, 427, 0x3aa2b2c7513bcf79ull, false}, // ai_enablePhysicsConsumer0
    {0xc8de90, 821, 0x2e16d8985731fe89ull, false}, // ai_enablePhysicsConsumer1
};

// 2.1
static constexpr AiFreezeCodeGuard aiFreezeGuards5f203d59[]{
    {0x340960, 109, 0xf582ac3d49b4d7d3ull, true}, // cvarStaticConstructorWrapper
    {0x340df0, 369, 0xda44a64157fb91f0ull, true}, // cvarDataConstructor
    {0x341550, 5, 0x854808ed4651ececull, true}, // cvarForcedThunk
    {0x3412d0, 340, 0x41c22e3463260910ull, true}, // cvarForcedStringSetter
    {0x41ee90, 233, 0x4560af4a7de519beull, true}, // cvarFind
    {0x420210, 48, 0x35c561a0ca5482acull, true}, // cvarSystemSetString
    {0x1eb830, 73, 0x798c6e050b197a2dull, true}, // ai_enableConstructor
    {0xbe7530, 2379, 0xa72c58ad5201709full, false}, // ai_enableConsumer0
    {0x1ebab0, 73, 0xc9be576b2158c1adull, true}, // ai_enablePhysicsConstructor
    {0xbe2250, 427, 0x7acccce9f185b2feull, false}, // ai_enablePhysicsConsumer0
    {0xc8deb0, 821, 0xf75d89ec85a4a8c8ull, false}, // ai_enablePhysicsConsumer1
};

// 3.0
static constexpr AiFreezeCodeGuard aiFreezeGuards5f8065da[]{
    {0x352200, 109, 0x9ab97bbb9b16c771ull, true}, // cvarStaticConstructorWrapper
    {0x3526b0, 369, 0x9177959d77817210ull, true}, // cvarDataConstructor
    {0x352e00, 5, 0x854808ed4651ececull, true}, // cvarForcedThunk
    {0x352b80, 340, 0xa6743c9344644d38ull, true}, // cvarForcedStringSetter
    {0x430cb0, 233, 0x99820bd73a4691e1ull, true}, // cvarFind
    {0x432030, 48, 0x05134864b4879f46ull, true}, // cvarSystemSetString
    {0x1efed0, 73, 0xfd436409ba9d3630ull, true}, // ai_enableConstructor
    {0xc61ce0, 2379, 0x5fbd9be13b19af78ull, false}, // ai_enableConsumer0
    {0x1f0150, 73, 0x5962cd98ecceba49ull, true}, // ai_enablePhysicsConstructor
    {0xc5cc40, 427, 0x1d4345464620bc89ull, false}, // ai_enablePhysicsConsumer0
    {0xd0bfc0, 1081, 0x816ce5e75f41b65full, false}, // ai_enablePhysicsConsumer1
};

// 3.1
static constexpr AiFreezeCodeGuard aiFreezeGuards5f90c129[]{
    {0x352440, 109, 0xc3f87a5982c5d463ull, true}, // cvarStaticConstructorWrapper
    {0x3528d0, 369, 0xfc7bc80856340adeull, true}, // cvarDataConstructor
    {0x353030, 5, 0x854808ed4651ececull, true}, // cvarForcedThunk
    {0x352db0, 340, 0xf3777d78e8208bfeull, true}, // cvarForcedStringSetter
    {0x430d10, 233, 0xf49fea18d0f7e122ull, true}, // cvarFind
    {0x432090, 48, 0x2f6180b1125b60e0ull, true}, // cvarSystemSetString
    {0x1efed0, 73, 0xcabc1b66e3eca40dull, true}, // ai_enableConstructor
    {0xc61a40, 2379, 0x038c23b4147b015cull, false}, // ai_enableConsumer0
    {0x1f0150, 73, 0xa4cc09a1190d2898ull, true}, // ai_enablePhysicsConstructor
    {0xc5c9a0, 427, 0x2528f7c4b7779bafull, false}, // ai_enablePhysicsConsumer0
    {0xd0c3f0, 1081, 0x3a6aead8665ba6eaull, false}, // ai_enablePhysicsConsumer1
};

// 4.0
static constexpr AiFreezeCodeGuard aiFreezeGuards5fb68f01[]{
    {0x353400, 109, 0x424ea0ab0d146b29ull, true}, // cvarStaticConstructorWrapper
    {0x3538b0, 369, 0xa84c50082e0faafeull, true}, // cvarDataConstructor
    {0x354000, 5, 0x854808ed4651ececull, true}, // cvarForcedThunk
    {0x353d80, 340, 0x6b2a98ab7eb27aacull, true}, // cvarForcedStringSetter
    {0x432890, 233, 0x6c439048cf21edb7ull, true}, // cvarFind
    {0x433c10, 48, 0x8218a4413763042cull, true}, // cvarSystemSetString
    {0x1f0320, 73, 0x5e7ac511c52eaabeull, true}, // ai_enableConstructor
    {0xc68020, 2379, 0xfd5ea539ef742424ull, false}, // ai_enableConsumer0
    {0x1f05a0, 73, 0x04f84153a364eb50ull, true}, // ai_enablePhysicsConstructor
    {0xc62fc0, 427, 0x464ea1849e953831ull, false}, // ai_enablePhysicsConsumer0
    {0xd12d10, 1081, 0x31ad4a54fbb90512ull, false}, // ai_enablePhysicsConsumer1
};

// 4.1
static constexpr AiFreezeCodeGuard aiFreezeGuards5fc9da94[]{
    {0x3536c0, 109, 0x685d7ddb0f953411ull, true}, // cvarStaticConstructorWrapper
    {0x353b50, 369, 0xb7642c3cf416290dull, true}, // cvarDataConstructor
    {0x3542b0, 5, 0x854808ed4651ececull, true}, // cvarForcedThunk
    {0x354030, 340, 0x4f1aaf683a8ea013ull, true}, // cvarForcedStringSetter
    {0x432d50, 233, 0xb9170a55664eabf7ull, true}, // cvarFind
    {0x4340d0, 48, 0x834eb31a72d09692ull, true}, // cvarSystemSetString
    {0x1f03c0, 73, 0x4d98656e3bf4e300ull, true}, // ai_enableConstructor
    {0xc69de0, 2379, 0x45f5e625a800137bull, false}, // ai_enableConsumer0
    {0x1f0640, 73, 0xc921dbac6d93551dull, true}, // ai_enablePhysicsConstructor
    {0xc64cd0, 427, 0xaaa111d3d7f665edull, false}, // ai_enablePhysicsConsumer0
    {0xd14510, 1081, 0xaf8cae5429f70a97ull, false}, // ai_enablePhysicsConsumer1
};

// 5.0
static constexpr AiFreezeCodeGuard aiFreezeGuards603896f3[]{
    {0x35bf60, 109, 0x3c1867dd9967b62full, true}, // cvarStaticConstructorWrapper
    {0x35c3f0, 369, 0x7b085e069d5a2c0dull, true}, // cvarDataConstructor
    {0x35cb60, 5, 0x854808ed4651ececull, true}, // cvarForcedThunk
    {0x35c8e0, 340, 0x71f146e0cce5e398ull, true}, // cvarForcedStringSetter
    {0x43b230, 233, 0x287dc6048a0c0350ull, true}, // cvarFind
    {0x43c5b0, 48, 0xca52bfee4bc791beull, true}, // cvarSystemSetString
    {0x1f16c0, 73, 0x9a885c6bef7c487cull, true}, // ai_enableConstructor
    {0xc96190, 2395, 0x84f9e7f7ac5d3ce0ull, false}, // ai_enableConsumer0
    {0x1f1940, 73, 0xe17a99aeca29d14full, true}, // ai_enablePhysicsConstructor
    {0xc91930, 449, 0xe3d4335254bb136dull, false}, // ai_enablePhysicsConsumer0
    {0xd44500, 1081, 0xac72d55c285196f5ull, false}, // ai_enablePhysicsConsumer1
};

// 5.1
static constexpr AiFreezeCodeGuard aiFreezeGuards607e69b0[]{
    {0x35bfb0, 109, 0xe7f77ab918e5b521ull, true}, // cvarStaticConstructorWrapper
    {0x35c440, 369, 0x97c455e2f22521bdull, true}, // cvarDataConstructor
    {0x35cbb0, 5, 0x854808ed4651ececull, true}, // cvarForcedThunk
    {0x35c930, 340, 0x00631f54db67e8a8ull, true}, // cvarForcedStringSetter
    {0x43b770, 233, 0xfa862a2c6c6def56ull, true}, // cvarFind
    {0x43caf0, 48, 0x19e5617801d4e6a7ull, true}, // cvarSystemSetString
    {0x1f16c0, 73, 0x80577378c089357full, true}, // ai_enableConstructor
    {0xc95400, 2395, 0x43980b8de38aa436ull, false}, // ai_enableConsumer0
    {0x1f1940, 73, 0x1d2d5ea2b4ec4530ull, true}, // ai_enablePhysicsConstructor
    {0xc90c00, 449, 0xb2be048d358145ffull, false}, // ai_enablePhysicsConsumer0
    {0xd42a60, 1081, 0xf94d8f9cbd76340aull, false}, // ai_enablePhysicsConsumer1
};

// 6.0
static constexpr AiFreezeCodeGuard aiFreezeGuards60c98dd6[]{
    {0x35e990, 109, 0x90a945ae400e1068ull, true}, // cvarStaticConstructorWrapper
    {0x35ef40, 363, 0x11dcbee427178f3eull, true}, // cvarDataConstructor
    {0x35f560, 5, 0x16740a81b995edbcull, true}, // cvarForcedThunk
    {0x35f2f0, 333, 0xfb6fad1f37bb1ebeull, true}, // cvarForcedStringSetter
    {0x44c030, 262, 0x9d7102b2bad47e11ull, true}, // cvarFind
    {0x44d7b0, 48, 0x309d3399dd919f57ull, true}, // cvarSystemSetString
    {0x1ee300, 73, 0xf6750b030df9e07dull, true}, // ai_enableConstructor
    {0xd14b50, 3299, 0xd6f2393fa20ee6c0ull, false}, // ai_enableConsumer0
    {0x1ee580, 73, 0x8d267137828aae0eull, true}, // ai_enablePhysicsConstructor
    {0xd0fee0, 447, 0x5cfae059c85eda44ull, false}, // ai_enablePhysicsConsumer0
    {0xdc5940, 1083, 0xa4f109e8f1cb9dbbull, false}, // ai_enablePhysicsConsumer1
};

// 6.1
static constexpr AiFreezeCodeGuard aiFreezeGuards60dff532[]{
    {0x35e990, 109, 0x90a945ae400e1068ull, true}, // cvarStaticConstructorWrapper
    {0x35ef40, 363, 0xb446783bc1a136deull, true}, // cvarDataConstructor
    {0x35f560, 5, 0x16740a81b995edbcull, true}, // cvarForcedThunk
    {0x35f2f0, 333, 0xfb6fad1f37bb1ebeull, true}, // cvarForcedStringSetter
    {0x44c030, 262, 0x9d7102b2bad47e11ull, true}, // cvarFind
    {0x44d7b0, 48, 0x309d3399dd919f57ull, true}, // cvarSystemSetString
    {0x1ee300, 73, 0x06a90698ed300f3dull, true}, // ai_enableConstructor
    {0xd14b50, 3299, 0x01761f453b62e130ull, false}, // ai_enableConsumer0
    {0x1ee580, 73, 0xa4a91b6c343f670eull, true}, // ai_enablePhysicsConstructor
    {0xd0fee0, 447, 0x5cfae059c85eda44ull, false}, // ai_enablePhysicsConsumer0
    {0xdc5940, 1083, 0x2d31db1f825aaadbull, false}, // ai_enablePhysicsConsumer1
};

// 6.2
static constexpr AiFreezeCodeGuard aiFreezeGuards60f26b2f[]{
    {0x35e990, 109, 0x90a945ae400e1068ull, true}, // cvarStaticConstructorWrapper
    {0x35ef40, 363, 0xaa8d356e6c98f26dull, true}, // cvarDataConstructor
    {0x35f560, 5, 0x16740a81b995edbcull, true}, // cvarForcedThunk
    {0x35f2f0, 333, 0x96984eb714011aefull, true}, // cvarForcedStringSetter
    {0x44c030, 262, 0x18ad916432bbcb1dull, true}, // cvarFind
    {0x44d7b0, 48, 0x309d3399dd919f57ull, true}, // cvarSystemSetString
    {0x1ee300, 73, 0x1cdbda12f15a512cull, true}, // ai_enableConstructor
    {0xd14e20, 3299, 0x3feb3e97d8527693ull, false}, // ai_enableConsumer0
    {0x1ee580, 73, 0xda41783a6b36fe32ull, true}, // ai_enablePhysicsConstructor
    {0xd101b0, 447, 0xc98a6328cba86171ull, false}, // ai_enablePhysicsConsumer0
    {0xdc5c10, 1083, 0x6cb1d33b7855c52cull, false}, // ai_enablePhysicsConsumer1
};

// 6.3
static constexpr AiFreezeCodeGuard aiFreezeGuards6116d6b5[]{
    {0x35e990, 109, 0x90a945ae400e1068ull, true}, // cvarStaticConstructorWrapper
    {0x35ef40, 363, 0x4099236a8c0885daull, true}, // cvarDataConstructor
    {0x35f560, 5, 0x16740a81b995edbcull, true}, // cvarForcedThunk
    {0x35f2f0, 333, 0x96984eb714011aefull, true}, // cvarForcedStringSetter
    {0x44c030, 262, 0x18ad916432bbcb1dull, true}, // cvarFind
    {0x44d7b0, 48, 0x309d3399dd919f57ull, true}, // cvarSystemSetString
    {0x1ee300, 73, 0xc6c65a00345914b9ull, true}, // ai_enableConstructor
    {0xd14dd0, 3299, 0xad63aadcb25955faull, false}, // ai_enableConsumer0
    {0x1ee580, 73, 0xa63ee4199e276552ull, true}, // ai_enablePhysicsConstructor
    {0xd10160, 447, 0x6d32806d6b945b8full, false}, // ai_enablePhysicsConsumer0
    {0xdc5bc0, 1083, 0xccd622bd941fa779ull, false}, // ai_enablePhysicsConsumer1
};

// 6.4
static constexpr AiFreezeCodeGuard aiFreezeGuards61202c76[]{
    {0x35e990, 109, 0x90a945ae400e1068ull, true}, // cvarStaticConstructorWrapper
    {0x35ef40, 363, 0x472ca6f9468bbf9aull, true}, // cvarDataConstructor
    {0x35f560, 5, 0x16740a81b995edbcull, true}, // cvarForcedThunk
    {0x35f2f0, 333, 0x96984eb714011aefull, true}, // cvarForcedStringSetter
    {0x44c030, 262, 0x18ad916432bbcb1dull, true}, // cvarFind
    {0x44d7b0, 48, 0x309d3399dd919f57ull, true}, // cvarSystemSetString
    {0x1ee300, 73, 0xcc802d5957c7cf19ull, true}, // ai_enableConstructor
    {0xd14dd0, 3299, 0xfcd04d6d50a7dcb6ull, false}, // ai_enableConsumer0
    {0x1ee580, 73, 0x32e13b5870f03ed2ull, true}, // ai_enablePhysicsConstructor
    {0xd10160, 447, 0x481f53eb79d40b9full, false}, // ai_enablePhysicsConsumer0
    {0xdc5bc0, 1083, 0x4b9119dbc7fd1626ull, false}, // ai_enablePhysicsConsumer1
};

// 6.66
static constexpr AiFreezeCodeGuard aiFreezeGuards61692c83[]{
    {0x36f3a0, 109, 0x3695dbedfc13e9a4ull, true}, // cvarStaticConstructorWrapper
    {0x36f9b0, 363, 0xfcf248c4b7880337ull, true}, // cvarDataConstructor
    {0x36ffd0, 5, 0x16740a81b995edbcull, true}, // cvarForcedThunk
    {0x36fd60, 333, 0x6fac826d8be2f714ull, true}, // cvarForcedStringSetter
    {0x45d320, 262, 0x42bfe96bfd6dd549ull, true}, // cvarFind
    {0x45eaa0, 48, 0x93a106962035d38full, true}, // cvarSystemSetString
    {0x1ef340, 73, 0xb855b31ae0fc7c78ull, true}, // ai_enableConstructor
    {0xd68060, 3299, 0x6f5a95e9321aeac0ull, false}, // ai_enableConsumer0
    {0x1ef5c0, 73, 0x1cbe20a715fd4c28ull, true}, // ai_enablePhysicsConstructor
    {0xd633d0, 447, 0xc5c1ab23aac5e3d9ull, false}, // ai_enablePhysicsConsumer0
    {0xe14950, 1083, 0x0199cbde794618f3ull, false}, // ai_enablePhysicsConsumer1
};

// 6.66 Rev 1
static constexpr AiFreezeCodeGuard aiFreezeGuards618dfc01[]{
    {0x36f460, 109, 0xaa90890e1240a57aull, true}, // cvarStaticConstructorWrapper
    {0x36fa70, 363, 0x33e84a75ec7aad1cull, true}, // cvarDataConstructor
    {0x370090, 5, 0x16740a81b995edbcull, true}, // cvarForcedThunk
    {0x36fe20, 333, 0x83ad906a250a3182ull, true}, // cvarForcedStringSetter
    {0x45d3e0, 262, 0xfab3f224d08417bdull, true}, // cvarFind
    {0x45eb60, 48, 0x93a106962035d38full, true}, // cvarSystemSetString
    {0x1ef390, 73, 0x158c1a353e69dea9ull, true}, // ai_enableConstructor
    {0xd684c0, 3299, 0x7aed3de7e3b907f1ull, false}, // ai_enableConsumer0
    {0x1ef610, 73, 0xec87071c332a63e1ull, true}, // ai_enablePhysicsConstructor
    {0xd63830, 447, 0xab65df8776bbaefcull, false}, // ai_enablePhysicsConsumer0
    {0xe195c0, 1083, 0xf1619ee2669fd54dull, false}, // ai_enablePhysicsConsumer1
};

// 6.66 Rev 1.1
static constexpr AiFreezeCodeGuard aiFreezeGuards61d7704e[]{
    {0x36f650, 109, 0x851c0693e5b73feeull, true}, // cvarStaticConstructorWrapper
    {0x36fc60, 363, 0x61ce728b62b3c4e2ull, true}, // cvarDataConstructor
    {0x370280, 5, 0x16740a81b995edbcull, true}, // cvarForcedThunk
    {0x370010, 333, 0xacb1594e3e3fd79dull, true}, // cvarForcedStringSetter
    {0x45d5d0, 262, 0x551f3e2ee5461a75ull, true}, // cvarFind
    {0x45ed50, 48, 0x93a106962035d38full, true}, // cvarSystemSetString
    {0x1ef390, 73, 0x27149042dbb5d9daull, true}, // ai_enableConstructor
    {0xd686b0, 3299, 0x1ea70f22d3b9c750ull, false}, // ai_enableConsumer0
    {0x1ef610, 73, 0x06a06182219b4393ull, true}, // ai_enablePhysicsConstructor
    {0xd63a20, 447, 0xb1789e44389edd9full, false}, // ai_enablePhysicsConsumer0
    {0xe197b0, 1083, 0x4beb87fe341a5082ull, false}, // ai_enablePhysicsConsumer1
};

// 6.66 Rev 2
static constexpr AiFreezeCodeGuard aiFreezeGuards6256614c[]{
    {0x3717e0, 109, 0xf061ef87ec624fd8ull, true}, // cvarStaticConstructorWrapper
    {0x371df0, 363, 0xf67c45e4c6e29009ull, true}, // cvarDataConstructor
    {0x372410, 5, 0x16740a81b995edbcull, true}, // cvarForcedThunk
    {0x3721a0, 333, 0x2a44f224dd7a0e82ull, true}, // cvarForcedStringSetter
    {0x45efb0, 262, 0x90697cc581994ae5ull, true}, // cvarFind
    {0x460730, 48, 0xbdf8db2f84f03eaaull, true}, // cvarSystemSetString
    {0x1ef450, 73, 0x02f9bede1134c96cull, true}, // ai_enableConstructor
    {0xd81950, 3299, 0x1fedd107328b05b5ull, false}, // ai_enableConsumer0
    {0x1ef6d0, 73, 0x2d413a320fe0b362ull, true}, // ai_enablePhysicsConstructor
    {0xd7ccc0, 447, 0x8e23bb79e7c48085ull, false}, // ai_enablePhysicsConsumer0
    {0xe32a50, 1083, 0x39fd9448c70daaa6ull, false}, // ai_enablePhysicsConsumer1
};

// 6.66 Rev 2.2
static constexpr AiFreezeCodeGuard aiFreezeGuards64cc8a9b[]{
    {0x371310, 109, 0xb8800356fca8694eull, true}, // cvarStaticConstructorWrapper
    {0x371920, 363, 0x836be3002ea531b2ull, true}, // cvarDataConstructor
    {0x371f40, 5, 0x16740a81b995edbcull, true}, // cvarForcedThunk
    {0x371cd0, 333, 0x262ad507fe9e6892ull, true}, // cvarForcedStringSetter
    {0x45eaf0, 262, 0x0d1d55898be778b1ull, true}, // cvarFind
    {0x460270, 48, 0xa8d22d33f345b71aull, true}, // cvarSystemSetString
    {0x1ef4a0, 73, 0xc2de4cd4d2e75f6dull, true}, // ai_enableConstructor
    {0xd81420, 3299, 0x9b5f1ee3734248abull, false}, // ai_enableConsumer0
    {0x1ef720, 73, 0x49f215d646f7dff6ull, true}, // ai_enablePhysicsConstructor
    {0xd7c790, 447, 0x95e3eb26b1b2c730ull, false}, // ai_enablePhysicsConsumer0
    {0xe32520, 1083, 0xc93c799dcb62eee2ull, false}, // ai_enablePhysicsConsumer1
};

// 6.66 Rev 3
static constexpr AiFreezeCodeGuard aiFreezeGuards669f0dcf[]{
    {0x370af0, 109, 0xe62917ab8a50ad68ull, true}, // cvarStaticConstructorWrapper
    {0x371100, 363, 0x66a497fe99297073ull, true}, // cvarDataConstructor
    {0x371720, 5, 0x16740a81b995edbcull, true}, // cvarForcedThunk
    {0x3714b0, 333, 0x8755796c7369cf9aull, true}, // cvarForcedStringSetter
    {0x178e160, 262, 0x86a67e1060916025ull, true}, // cvarFind
    {0x178f8e0, 48, 0xad3a702e21e98a58ull, true}, // cvarSystemSetString
    {0x1978b0, 73, 0x4e20051972e235eaull, true}, // ai_enableConstructor
    {0x6f85c0, 3299, 0xeff8c82c0b60e110ull, false}, // ai_enableConsumer0
    {0x197b30, 73, 0x2e419e40572ae20eull, true}, // ai_enablePhysicsConstructor
    {0x6f3930, 447, 0x4cbf73dbb3e88ea9ull, false}, // ai_enablePhysicsConsumer0
    {0x7a9b30, 1083, 0x0091ab30af091fbcull, false}, // ai_enablePhysicsConsumer1
};

// 6.66 Rev 3.2
static constexpr AiFreezeCodeGuard aiFreezeGuards6a7b9b8c[]{
    {0x375660, 109, 0x19f125d9521a4348ull, true}, // cvarStaticConstructorWrapper
    {0x375c70, 363, 0x5f2eefcc4ac76c30ull, true}, // cvarDataConstructor
    {0x3762b0, 5, 0x426c0970d02881dcull, true}, // cvarForcedThunk
    {0x376020, 366, 0xddaea30024804548ull, true}, // cvarForcedStringSetter
    {0x1799c90, 262, 0xb2d969d07e00250aull, true}, // cvarFind
    {0x179b450, 48, 0x9d8cb9ced8abaeddull, true}, // cvarSystemSetString
    {0x19a920, 73, 0x4a8d2e0830a6c47full, true}, // ai_enableConstructor
    {0x6fd1a0, 3299, 0xa0cbe0c690c7d53cull, false}, // ai_enableConsumer0
    {0x19aba0, 73, 0x1f7a0df85facce2dull, true}, // ai_enablePhysicsConstructor
    {0x6f8510, 447, 0x4d8aab44113c089aull, false}, // ai_enablePhysicsConsumer0
    {0x7ae710, 1083, 0x31a1cbe6eb343d6aull, false}, // ai_enablePhysicsConsumer1
};

static constexpr AiFreezeNativeProfile aiFreezeNativeProfiles[]{
    {0x5e794131, 0x1e706000, 0x613d750, 0x613d7d0, 0x25ac5f0, 0x413650, 0x4149d0, aiFreezeGuards5e794131, sizeof(aiFreezeGuards5e794131) / sizeof(aiFreezeGuards5e794131[0])}, // 1.0
    {0x5ec7deca, 0x1d551000, 0x612f450, 0x612f4d0, 0x25ffdd0, 0x417e50, 0x4191d0, aiFreezeGuards5ec7deca, sizeof(aiFreezeGuards5ec7deca) / sizeof(aiFreezeGuards5ec7deca[0])}, // 1.1
    {0x5eeb0267, 0x1d396000, 0x64af690, 0x64af710, 0x2650990, 0x41e850, 0x41fbd0, aiFreezeGuards5eeb0267, sizeof(aiFreezeGuards5eeb0267) / sizeof(aiFreezeGuards5eeb0267[0])}, // 2.0
    {0x5f203d59, 0x1e1ef000, 0x64b24f0, 0x64b2570, 0x2651a50, 0x41ee90, 0x420210, aiFreezeGuards5f203d59, sizeof(aiFreezeGuards5f203d59) / sizeof(aiFreezeGuards5f203d59[0])}, // 2.1
    {0x5f8065da, 0x1c587000, 0x6783c80, 0x6783d00, 0x27afaf0, 0x430cb0, 0x432030, aiFreezeGuards5f8065da, sizeof(aiFreezeGuards5f8065da) / sizeof(aiFreezeGuards5f8065da[0])}, // 3.0
    {0x5f90c129, 0x1e0c1000, 0x6783d00, 0x6783d80, 0x27afaf0, 0x430d10, 0x432090, aiFreezeGuards5f90c129, sizeof(aiFreezeGuards5f90c129) / sizeof(aiFreezeGuards5f90c129[0])}, // 3.1
    {0x5fb68f01, 0x1c7e9000, 0x679edc0, 0x679ee40, 0x27470a0, 0x432890, 0x433c10, aiFreezeGuards5fb68f01, sizeof(aiFreezeGuards5fb68f01) / sizeof(aiFreezeGuards5fb68f01[0])}, // 4.0
    {0x5fc9da94, 0x1c2eb000, 0x679f9c0, 0x679fa40, 0x27470a0, 0x432d50, 0x4340d0, aiFreezeGuards5fc9da94, sizeof(aiFreezeGuards5fc9da94) / sizeof(aiFreezeGuards5fc9da94[0])}, // 4.1
    {0x603896f3, 0x1c5bf000, 0x6591c20, 0x6591ca0, 0x2808ce0, 0x43b230, 0x43c5b0, aiFreezeGuards603896f3, sizeof(aiFreezeGuards603896f3) / sizeof(aiFreezeGuards603896f3[0])}, // 5.0
    {0x607e69b0, 0x1b5dd000, 0x6591c20, 0x6591ca0, 0x2808ce0, 0x43b770, 0x43caf0, aiFreezeGuards607e69b0, sizeof(aiFreezeGuards607e69b0) / sizeof(aiFreezeGuards607e69b0[0])}, // 5.1
    {0x60c98dd6, 0x1cb22000, 0x696f010, 0x696f090, 0x29611f0, 0x44c030, 0x44d7b0, aiFreezeGuards60c98dd6, sizeof(aiFreezeGuards60c98dd6) / sizeof(aiFreezeGuards60c98dd6[0])}, // 6.0
    {0x60dff532, 0x1bc55000, 0x696f010, 0x696f090, 0x29611f0, 0x44c030, 0x44d7b0, aiFreezeGuards60dff532, sizeof(aiFreezeGuards60dff532) / sizeof(aiFreezeGuards60dff532[0])}, // 6.1
    {0x60f26b2f, 0x1bb06000, 0x6971590, 0x6971610, 0x29611f0, 0x44c030, 0x44d7b0, aiFreezeGuards60f26b2f, sizeof(aiFreezeGuards60f26b2f) / sizeof(aiFreezeGuards60f26b2f[0])}, // 6.2
    {0x6116d6b5, 0x1cd60000, 0x6971590, 0x6971610, 0x29611f0, 0x44c030, 0x44d7b0, aiFreezeGuards6116d6b5, sizeof(aiFreezeGuards6116d6b5) / sizeof(aiFreezeGuards6116d6b5[0])}, // 6.3
    {0x61202c76, 0x1d77e000, 0x6971590, 0x6971610, 0x29611f0, 0x44c030, 0x44d7b0, aiFreezeGuards61202c76, sizeof(aiFreezeGuards61202c76) / sizeof(aiFreezeGuards61202c76[0])}, // 6.4
    {0x61692c83, 0x1e4cd000, 0x6ae8450, 0x6ae84d0, 0x2a3a440, 0x45d320, 0x45eaa0, aiFreezeGuards61692c83, sizeof(aiFreezeGuards61692c83) / sizeof(aiFreezeGuards61692c83[0])}, // 6.66
    {0x618dfc01, 0x1c835000, 0x6b0bb50, 0x6b0bbd0, 0x2a55440, 0x45d3e0, 0x45eb60, aiFreezeGuards618dfc01, sizeof(aiFreezeGuards618dfc01) / sizeof(aiFreezeGuards618dfc01[0])}, // 6.66 Rev 1
    {0x61d7704e, 0x1c58a000, 0x6b0cf50, 0x6b0cfd0, 0x2a56480, 0x45d5d0, 0x45ed50, aiFreezeGuards61d7704e, sizeof(aiFreezeGuards61d7704e) / sizeof(aiFreezeGuards61d7704e[0])}, // 6.66 Rev 1.1
    {0x6256614c, 0x1e69d000, 0x6b47fe0, 0x6b48060, 0x2a83170, 0x45efb0, 0x460730, aiFreezeGuards6256614c, sizeof(aiFreezeGuards6256614c) / sizeof(aiFreezeGuards6256614c[0])}, // 6.66 Rev 2
    {0x64cc8a9b, 0x7421000, 0x6b1bf60, 0x6b1bfe0, 0x2a61140, 0x45eaf0, 0x460270, aiFreezeGuards64cc8a9b, sizeof(aiFreezeGuards64cc8a9b) / sizeof(aiFreezeGuards64cc8a9b[0])}, // 6.66 Rev 2.2
    {0x669f0dcf, 0x744d000, 0x45ec570, 0x45ec5f0, 0x2e34b38, 0x178e160, 0x178f8e0, aiFreezeGuards669f0dcf, sizeof(aiFreezeGuards669f0dcf) / sizeof(aiFreezeGuards669f0dcf[0])}, // 6.66 Rev 3
    {0x6a7b9b8c, 0x7431000, 0x45fe9a0, 0x45fea20, 0x2e44a68, 0x1799c90, 0x179b450, aiFreezeGuards6a7b9b8c, sizeof(aiFreezeGuards6a7b9b8c) / sizeof(aiFreezeGuards6a7b9b8c[0])}, // 6.66 Rev 3.2
};

static const AiFreezeNativeProfile* aiFreezeNativeProfile(uint32_t timestamp, uint32_t imageSize) {
    for (const auto& profile : aiFreezeNativeProfiles) {
        if (profile.timestamp == timestamp && profile.imageSize == imageSize) return &profile;
    }
    return nullptr;
}
