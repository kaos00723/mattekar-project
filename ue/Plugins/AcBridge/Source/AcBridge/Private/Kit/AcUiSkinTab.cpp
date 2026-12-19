#include "Kit/AcUiSkinTab.h"

#include "AcUiSkin.h"

#include "Layout/Geometry.h"

namespace AcUiSkinTab
{
	const FName Ready(TEXT("ready"));
	const FName Hover(TEXT("hover"));
	const FName Held(TEXT("held"));
	const FName Selected(TEXT("selected"));

	static FName PartFamily(FName Family, const TCHAR* Part)
	{
		return FName(*FString::Printf(TEXT("%s_%s"), *Family.ToString(), Part));
	}

	TArray<FLayer, TInlineAllocator<2>> Plan(FName Family, FName State, bool bFilledFace)
	{
		TArray<FLayer, TInlineAllocator<2>> Layers;
		if (bFilledFace)
		{
			Layers.Add({Family, State, 1.0f});
			return Layers;
		}
		if (State != Selected)
		{
			Layers.Add(State == Hover ? FLayer{Family, State, FaceAlpha}
				: FLayer{PartFamily(Family, TEXT("face_mask")), State, FaceAlpha});
		}
		Layers.Add({PartFamily(Family, TEXT("frame")), State, 1.0f});
		return Layers;
	}

	bool IsShown(FName Family)
	{
		return AcUiSkin::Find(Family, Ready) && AcUiSkin::Find(PartFamily(Family, TEXT("frame")), Ready)
			&& AcUiSkin::Find(PartFamily(Family, TEXT("face_mask")), Ready);
	}

	int32 Paint(FName Family, FName State, bool bFilledFace, const FGeometry& Geometry,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FLinearColor& Tint)
	{
		int32 Layer = LayerId;
		FVector2f Size = FVector2f(Geometry.GetLocalSize());
		if (State == Selected)
		{
			// #8689: tab_selected is taller than tab_ready so its lower miter meets tab_line cleanly at the foot.
			const FName HeightFamily = bFilledFace ? Family : PartFamily(Family, TEXT("frame"));
			const AcUiSkin::FPiece* SelectedPiece = AcUiSkin::Find(HeightFamily, Selected);
			const AcUiSkin::FPiece* ReadyPiece = AcUiSkin::Find(HeightFamily, Ready);
			if (SelectedPiece && ReadyPiece)
			{
				const float ExtraY = FMath::Max(0.0f,
					static_cast<float>(SelectedPiece->GetBoxSize().Y - ReadyPiece->GetBoxSize().Y));
				Size.Y += ExtraY;
			}
		}
		for (const FLayer& Each : Plan(Family, State, bFilledFace))
		{
			if (const AcUiSkin::FPiece* Piece = AcUiSkin::Find(Each.Family, Each.State))
			{
				// Each picture on its own layer: Slate batches one layer by texture, which could put the face over the frame.
				AcUiSkin::Draw(*Piece, OutDrawElements, Layer++, Geometry, FVector2f::ZeroVector, Size,
					ESlateDrawEffect::None, Tint.CopyWithNewOpacity(Tint.A * Each.Alpha));
			}
		}
		return FMath::Max(LayerId, Layer - 1);
	}
}
