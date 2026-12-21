#pragma once

#include "Components/ActorComponent.h"
#include "Math/Vector2D.h"
#include "AcEarthPillars.generated.h"

class UMeshComponent;
struct FAcEnvCell;
struct FAcScenePlacement;
struct FProcMeshSection;
namespace AcDungeonGeneration { class FKeyWriter; }

namespace AcEarthPillars
{
	struct FSupport
	{
		FVector2D Center = FVector2D::ZeroVector;
		double Radius = 0.;
	};

	TOptional<FSupport> Fit(const FAcEnvCell& Cell, const FAcScenePlacement& Placement);
	TArray<FSupport> Collect(const FAcEnvCell& Cell, AcDungeonGeneration::FKeyWriter& Writer);
	TArray<FProcMeshSection> Build(TConstArrayView<FSupport> Supports);
}

/** The passage mesh and its placed statics may stream in either order. */
UCLASS(Transient)
class UAcEarthPillarBinding final : public UActorComponent
{
	GENERATED_BODY()

public:
	static void Bind(const UMeshComponent& Shell, UMeshComponent& Prop);
	static void Installed(UMeshComponent& Shell);

private:
	TArray<TWeakObjectPtr<UMeshComponent>> Pending;
};
