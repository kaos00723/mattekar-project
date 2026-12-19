#pragma once

#include "CoreMinimal.h"
#include "Misc/Optional.h"
#include "AcCharacterSheetTypes.generated.h"

/**
 * The character pages. Summary is retail's Character Information page (Original View draws it); the native sheet
 * has no Summary tab (Summary maps to Attributes) and hosts retail's Character Information facts on the Information
 * tab after Property.
 */
UENUM(BlueprintType)
enum class EAcCharacterSheetTab : uint8
{
	Summary = 0,
	Attributes = 1,
	Skills = 2,
	Augmentations = 3,
	Titles = 4,
	Property = 5,
	Information = 6,
	Cantrips = 7,
	Luminance = 8,
};

UENUM()
enum class EAcCharacterSheetRowKind : uint8
{
	None = 0,
	Primary = 1,
	Vital = 2,
	Skill = 3,
	Augmentation = 4,
	Title = 8,
	Cantrip = 9,
	LuminanceAura = 10,
};

/** What the Character sheet's header says about the character (UAcCharacterDomain::GetSheetIdentity). */
struct FAcCharacterSheetIdentity
{
	/** The character's name; empty while the world has not named it. */
	FString Name;
	/** Its gender and heritage, then its title, as retail's header ("Male Undead Adventurer"); empty while unknown. */
	FText Description;
	/** "Non-Player Killer", "Player Killer" or "Player Killer Lite"; empty while unknown. */
	FText PlayerKillerStatus;
};

/**
 * Retail's Character Information facts extracted from player qualities and inventory burden, shared by
 * Original View (AcRetailCharacter::BuildInformation) and the native Character sheet's Information tab.
 */
struct FAcCharacterInformation
{
	/** Formatted local birth date/time (int 98), unset when absent. */
	TOptional<FString> BirthDate;
	/** Formatted time played (int 125), unset when absent. */
	TOptional<FString> TimePlayed;
	/** Total deaths (int 43, clamped >= 0). */
	int32 Deaths = 0;
	/** Enlightenment tiers (int 390, clamped >= 0). */
	int32 EnlightenmentTiers = 0;
	/** Natural resistance rating from Strength + Endurance (None..Indomitable). */
	FString ResistanceRank;
	/** Natural regeneration rating from Strength + 2 * Endurance (None..Indomitable). */
	FString RegenerationRank;
	/** Innate starting attribute values. */
	int32 InnateStrength = 0;
	int32 InnateEndurance = 0;
	int32 InnateCoordination = 0;
	int32 InnateQuickness = 0;
	int32 InnateFocus = 0;
	int32 InnateSelf = 0;
	/** Chess rating (int 181, default 1400). */
	int32 ChessRating = 1400;
	/** Fishing skill (int 192). */
	int32 FishingSkill = 0;
	/** Weapon, ranged/magic and summoning masteries (ints 354, 355, 362); empty when unset. */
	FString MeleeMastery;
	FString RangedMastery;
	FString SummoningMastery;
	/** Current carried weight, maximum unburdened capacity, retail burden penalty % and burden augmentations (int 230). */
	int32 BurdenWeight = 0;
	int32 BurdenCapacity = 0;
	int32 BurdenPenalty = 0;
	int32 BurdenAugmentations = 0;
};
