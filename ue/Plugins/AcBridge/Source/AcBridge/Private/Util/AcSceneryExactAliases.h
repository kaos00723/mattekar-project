#pragma once

#include "HAL/Platform.h"

// Retail scenery models whose drawn faces, UVs and surfaces equal a remastered model's under other part DIDs (the
// scenery audit's same-geometry-same-texture fits, docs/scenery-audit.md). The catalog records their presentation
// donors (the EXACT_ALIASES / ALIASES tables in tools/world_art/temperate_tree_catalog.py,
// volcanic_pillar_catalog.py and cloud_scenery_catalog.py, which this table mirrors), and the per-model
// presentation checks key on the donor through AcDarkDestinyScenery::PresentationSetup, so an alias takes its
// donor's season, wind and fern treatment even with a dedicated mesh (the giant fern). Collision, scale, scripts
// and vanish permission stay the alias's own.
namespace AcSceneryExactAliases
{
	/** The bound model whose presentation ModelId (a 0x01 GfxObj or 0x02 Setup) shares, or 0. */
	inline uint32 FindDonor(uint32 ModelId)
	{
		switch (ModelId)
		{
		case 0x020007D9: return 0x020003EB; // small bent evergreen
		case 0x02001067: return 0x02001064; // world fern
		case 0x02001C36: return 0x020002F2; // open broadleaf
		case 0x02001C34: return 0x020002F1; // upright broadleaf
		case 0x02001C31: return 0x02000240; // woodland broadleaf
		case 0x02001003: return 0x020002F5; // round broadleaf
		case 0x010031AF: return 0x02001065; // fern stones
		case 0x01000B78: return 0x02000254; // low open fern
		case 0x01000B74: return 0x02000253; // upright fern
		case 0x0100113A: return 0x020003F8; // yellow wildflower
		case 0x010032C9: return 0x020010C4; // dry cattail
		case 0x020003BF: return 0x02000D66; // short volcanic glass pillar
		case 0x020003C0: return 0x02000D67; // medium volcanic glass pillar
		case 0x02001A22: return 0x020003E3; // dark mound
		case 0x01001085: return 0x020003E3; // dark mound
		case 0x02000ACA: return 0x02000B2E; // purple Moss bloom
		case 0x02000ACB: return 0x02000B2D; // pink Moss bloom
		case 0x02000ACC: return 0x02000B2F; // vermilion Moss bloom
		case 0x010032CD: return 0x020010CC; // crimson marsh rush
		default: return 0;
		}
	}
}
