// Port of go/art/palette.go: plum shadows, honey highlights, soft mid-tones so the land feels warm and quiet.
#include "art_internal.h"

static const Color grass_[] = {ART_RGB(0x3e3448), ART_RGB(0x4f5048), ART_RGB(0x62704a), ART_RGB(0x7c8f50),
                               ART_RGB(0x9bab5a), ART_RGB(0xbcc56c), ART_RGB(0xdcd88e), ART_RGB(0xf0e8b4)};
const ArtRamp art_Grass = ART_RAMP_OF(grass_);
static const Color goldGrass_[] = {ART_RGB(0x4a3a48), ART_RGB(0x6a5a4e), ART_RGB(0x8c7a54), ART_RGB(0xae9a5c),
                                   ART_RGB(0xccb66a), ART_RGB(0xe2cc80), ART_RGB(0xf2e0a4), ART_RGB(0xfaf0cc)};
const ArtRamp art_GoldGrass = ART_RAMP_OF(goldGrass_);
static const Color leaf_[] = {ART_RGB(0x3a2e44), ART_RGB(0x45484a), ART_RGB(0x52664c), ART_RGB(0x6c8650),
                              ART_RGB(0x8ea45a), ART_RGB(0xb2bf6c), ART_RGB(0xd6d690)};
const ArtRamp art_Leaf = ART_RAMP_OF(leaf_);
static const Color autumn_[] = {ART_RGB(0x4a2a3e), ART_RGB(0x7a3a3e), ART_RGB(0xb0583e),
                                ART_RGB(0xd8823e), ART_RGB(0xeeb058), ART_RGB(0xf8d88a)};
const ArtRamp art_Autumn = ART_RAMP_OF(autumn_);
static const Color cottonwood_[] = {ART_RGB(0x2e3a34), ART_RGB(0x46583a), ART_RGB(0x667a40),
                                    ART_RGB(0x8ea04c), ART_RGB(0xb4c060), ART_RGB(0xd8dc8a)};
const ArtRamp art_Cottonwood = ART_RAMP_OF(cottonwood_); // paler and yellower than an oak: a desert tree's leaves
static const Color cottonwoodGold_[] = {ART_RGB(0x4a3a2e), ART_RGB(0x8a6a2e), ART_RGB(0xc09a2e),
                                        ART_RGB(0xe0c040), ART_RGB(0xf2dc68), ART_RGB(0xfaf0a8)};
const ArtRamp art_Cottonwood_Gold = ART_RAMP_OF(cottonwoodGold_);
static const Color pine_[] = {ART_RGB(0x332c44), ART_RGB(0x3c4248), ART_RGB(0x48594e),
                              ART_RGB(0x5c7454), ART_RGB(0x7a9060), ART_RGB(0xa2ae74)};
const ArtRamp art_Pine = ART_RAMP_OF(pine_);
static const Color bark_[] = {ART_RGB(0x3e2c3a), ART_RGB(0x5c4044), ART_RGB(0x7c5a4c), ART_RGB(0x9c7a5c),
                              ART_RGB(0xb89a72)};
const ArtRamp art_Bark = ART_RAMP_OF(bark_);
static const Color dirt_[] = {ART_RGB(0x4a3040), ART_RGB(0x64424a), ART_RGB(0x845a52),
                              ART_RGB(0xa4785e), ART_RGB(0xc09870), ART_RGB(0xd8b888)};
const ArtRamp art_Dirt = ART_RAMP_OF(dirt_);
static const Color stone_[] = {ART_RGB(0x4a4458), ART_RGB(0x63607a), ART_RGB(0x84828e),
                               ART_RGB(0xa8a6ac), ART_RGB(0xccc8c2), ART_RGB(0xe8e2d4)};
const ArtRamp art_Stone = ART_RAMP_OF(stone_);
static const Color sand_[] = {ART_RGB(0x8e7068), ART_RGB(0xb4947c), ART_RGB(0xd4b68e), ART_RGB(0xead4a8),
                              ART_RGB(0xf8ecca)};
const ArtRamp art_Sand = ART_RAMP_OF(sand_);
static const Color redSand_[] = {ART_RGB(0x4e2a3a), ART_RGB(0x74343a), ART_RGB(0x9a4a3c), ART_RGB(0xbc6440),
                                 ART_RGB(0xd2824e), ART_RGB(0xe2a468), ART_RGB(0xf0c890)};
const ArtRamp art_RedSand = ART_RAMP_OF(redSand_);
static const Color slick_[] = {ART_RGB(0x5a3446), ART_RGB(0x864a4c), ART_RGB(0xae6a56), ART_RGB(0xcc8e68),
                               ART_RGB(0xe0b082), ART_RGB(0xeecca0), ART_RGB(0xf8e4c0)};
const ArtRamp art_Slick = ART_RAMP_OF(slick_);
static const Color water_[] = {ART_RGB(0x3e4a78), ART_RGB(0x48628e), ART_RGB(0x5a80a8), ART_RGB(0x70a0c0),
                               ART_RGB(0x92c0d0), ART_RGB(0xc2e0de), ART_RGB(0xf2f6ea)};
const ArtRamp art_Water = ART_RAMP_OF(water_);
static const Color snow_[] = {ART_RGB(0x7a6a8e), ART_RGB(0xa89cb8), ART_RGB(0xccc4d4),
                              ART_RGB(0xe6e0e2), ART_RGB(0xf6f0ea), ART_RGB(0xfffaf0)};
const ArtRamp art_Snow = ART_RAMP_OF(snow_);
static const Color ice_[] = {ART_RGB(0x6e7894), ART_RGB(0x8e9cb4), ART_RGB(0xb2bed0), ART_RGB(0xd2dce2),
                             ART_RGB(0xeef2ee)};
const ArtRamp art_Ice = ART_RAMP_OF(ice_);
const char *const art_Petals[art_Petals_len][2] = {
    {"c8566a", "f49a94"}, {"d8a03a", "f8de7a"}, {"a49ab8", "f4f0f4"}, {"8a5ab0", "c4a0e6"}, {"c86a94", "f6b8cc"}};
