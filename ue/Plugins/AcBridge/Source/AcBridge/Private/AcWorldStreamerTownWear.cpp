#include "AcWorldStreamer.h"
#include "AcWorldStreamerState.h"
#include "AcWorldStreamerTurfDials.h"
#include "AcBiomeArtifactBinary.h"
#include "AcBridgeLog.h"
#include "AcWorldStreamerHelpers.h"
#include "AcWorldSet.h"
#include "MattekarMeshRepresentation.h"
#include "Materials/MaterialInstanceDynamic.h"

void UAcWorldStreamer::LoadTownWear()
{
	TownWearZeroTexture = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/Black.Black"));
	State().WorldTierRoot = AcWorldSet::GetTierRoot();
	MattekarMeshRepresentation::SetMeshRepresentationShippedCacheDirectoryOverride(
		State().WorldTierRoot.IsEmpty() ? FString() : State().WorldTierRoot / TEXT("MeshRepCache"));
	State().TownWearTextures.Reset();
	TownWearTextureRoots.Reset();
	if (State().WorldTierRoot.IsEmpty())
	{
		State().TownWear.Reset();
		return;
	}
	FString Error;
	State().TownWear = FAcTownWearArtifact::OpenFile(State().WorldTierRoot / TEXT("BiomeTownWear/acbw_0000_255.acbw"), Error);
	if (!State().TownWear)
	{
		UE_LOG(LogAcWorldStream, Warning, TEXT("[town wear] no BiomeTownWear tier; terrain and planting neutral: %s"),
			Error.IsEmpty() ? TEXT("not installed") : *Error);
		return;
	}
	UE_LOG(LogAcWorldStream, Display, TEXT("[town wear] accepted ACBW %s, %d towns, %d failed (neutral)"),
		*BytesToHex(State().TownWear->GetIdentity().Bytes.GetData(), 32).ToLower(), State().TownWear->Num(), State().TownWear->NumFailed());
}

float UAcWorldStreamer::SampleTownWear(uint32 Word, double Xcm, double Ycm) const
{
	return State().TownWear ? State().TownWear->Sample(Word, Xcm, Ycm) : 0;
}

FAcBiomeDigest UAcWorldStreamer::GetTownWearIdentity() const
{
	return State().TownWear ? State().TownWear->GetIdentity() : FAcBiomeDigest{};
}

void UAcWorldStreamer::BindTownWear(UMaterialInstanceDynamic* Material, uint32 Word)
{
	if (!Material) { return; }
	UTexture2D* Texture = State().TownWearTextures.FindRef(Word);
	const auto* Block = State().TownWear ? State().TownWear->Find(Word) : nullptr;
	if (!Texture && Block && !Block->Status && !Block->Pixels.IsEmpty())
	{
		Texture = AcWorldStreamerPrivate::MakeControlTexture(FAcTownWearArtifact::Side,
			Block->Pixels.GetData(), 1, false);
		if (Texture) { State().TownWearTextures.Add(Word, Texture); TownWearTextureRoots.Add(Texture); }
	}
	Material->SetTextureParameterValue(TEXT("TownWear"), Texture ? Texture : TownWearZeroTexture.Get());
	Material->SetScalarParameterValue(TEXT("TownWearStrength"), Texture ? AcWorldStreamerTurf::TrafficWear() : 0.0f);
	Material->SetVectorParameterValue(TEXT("TownWearScale"), FLinearColor(1.0f / 19200, -1.0f / 19200, 0, 0));
	Material->SetVectorParameterValue(TEXT("TownWearOffset"), FLinearColor(-float(Word >> 8), -float(Word & 255), 0, 0));
}

void UAcWorldStreamer::PruneTownWear(const TSet<uint32>& KeepWords)
{
	for (auto It = State().TownWearTextures.CreateIterator(); It; ++It)
	{
		if (!KeepWords.Contains(It.Key())) { It.RemoveCurrent(); }
	}
	TownWearTextureRoots.Reset();
	for (const auto& Pair : State().TownWearTextures) { TownWearTextureRoots.Add(Pair.Value); }
}
