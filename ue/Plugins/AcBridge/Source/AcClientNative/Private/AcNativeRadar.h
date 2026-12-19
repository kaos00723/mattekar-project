#pragma once

#include "HAL/Platform.h"
#include "Math/Color.h"
#include "Math/Quat.h"

namespace AcCore
{
	struct FPublicWeenieDesc;
	struct FShadowFellowship;
}
struct AcObject;
struct AcRadarFrame;
struct FAcNativeRadarOptions;

/** gmRadarUI::GetBlipColor for any object, radar-listed or not: the radar pip's color. */
FLinearColor AcNativeRadarBlipColor(const AcCore::FPublicWeenieDesc& Description, bool bFellow);

class FAcNativeRadarProjection final
{
public:
	FAcNativeRadarProjection(const AcObject& InPlayer, const AcCore::FPublicWeenieDesc& InPlayerDescription,
		const AcCore::FShadowFellowship& InFellowship, FAcNativeRadarOptions Options, AcRadarFrame& OutRadar);

	void AddContact(const AcObject& Object, const AcCore::FPublicWeenieDesc& Description) const;
	/** Put the Compass's far contacts after the in-range ones; call once, after the last AddContact. */
	void Finish() const;

private:
	const AcObject& Player;
	const AcCore::FPublicWeenieDesc& PlayerDescription;
	const AcCore::FShadowFellowship& Fellowship;
	AcRadarFrame& Radar;
	FQuat4f PlayerRotation = FQuat4f::Identity;
	float VisibleRangeSquared = 0.0f;
	float CompassRangeSquared = 0.0f;
	/** Far contacts held at the back of the list until Finish (the last slot first). */
	mutable uint32 FarCount = 0;
	uint32 SelectedObjectId = 0;
};
