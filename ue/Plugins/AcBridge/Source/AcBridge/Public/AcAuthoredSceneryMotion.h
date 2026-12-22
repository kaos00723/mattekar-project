#pragma once

#include "Engine/AssetUserData.h"
#include "AcAuthoredSceneryMotion.generated.h"

/** This complete replacement supplies its own motion instead of the Setup's default animation. */
UCLASS(BlueprintType)
class ACBRIDGE_API UAcAuthoredSceneryMotion final : public UAssetUserData
{
	GENERATED_BODY()
};
