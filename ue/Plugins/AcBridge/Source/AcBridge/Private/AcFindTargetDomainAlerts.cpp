// #8743: Find Target's alert sound and world marks (find_target.md "Alerts", "Options and saved state"), the same
// UAcFindTargetDomain members as AcFindTargetDomain.cpp, kept in a file of their own.

#include "AcFindTargetDomain.h"

#include "AcAudioDomain.h"
#include "AcBridgeLog.h"
#include "AcBridgeSubsystem.h"
#include "AcCinematicCameraDomain.h"
#include "AcFindTargetSound.h"
#include "AcLegacyViewDomain.h"
#include "AcObjectMirror.h"
#include "AcRuntimeSound.h"
#include "AcUiPresentation.h"
#include "AcUiTheme.h"
#include "AcUiZBands.h"
#include "Util/AcAtomicFile.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/MeshComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SLeafWidget.h"

#define LOCTEXT_NAMESPACE "MattekarFindTarget"

/** A mark is drawn at least this many units across, so a far one still shows. */
static constexpr float GAcWorldMarkMinHalfWidth = 3.0f;

/** The world marks: a camera-facing diamond over each mark the domain placed, projected as it paints. */
class SAcFindTargetMarks final : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SAcFindTargetMarks) {}
		SLATE_ARGUMENT(TWeakObjectPtr<const UAcFindTargetDomain>, Owner)
		SLATE_ARGUMENT(TWeakObjectPtr<UWorld>, World)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args)
	{
		Owner = Args._Owner;
		World = Args._World;
		SetVisibility(EVisibility::HitTestInvisible);
		ForceVolatile(true); // the camera moves every frame; never cache the paint
	}

	FVector2D ComputeDesiredSize(float) const override
	{
		return FVector2D::ZeroVector;
	}

	int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override
	{
		const UAcFindTargetDomain* Domain = Owner.Get();
		UWorld* PaintWorld = World.Get();
		APlayerController* Controller = PaintWorld ? PaintWorld->GetFirstPlayerController() : nullptr;
		UGameViewportClient* Viewport = PaintWorld ? PaintWorld->GetGameViewport() : nullptr;
		if (!Domain || Domain->GetWorldMarks().IsEmpty() || !Controller || !Controller->PlayerCameraManager ||
			!Viewport || !FSlateApplication::IsInitialized())
		{
			return LayerId;
		}
		FVector2D PixelSize = FVector2D::ZeroVector;
		Viewport->GetViewportSize(PixelSize);
		const FVector2f LocalSize = UE::Slate::CastToVector2f(AllottedGeometry.GetLocalSize());
		if (PixelSize.X <= 0.0 || PixelSize.Y <= 0.0 || LocalSize.X <= 0.0f)
		{
			return LayerId;
		}
		const float PixelToLocal = LocalSize.X / static_cast<float>(PixelSize.X);
		const FMinimalViewInfo& View = Controller->PlayerCameraManager->GetCameraCacheView();
		const FRotationMatrix Axes(View.Rotation);
		const FVector Forward = Axes.GetScaledAxis(EAxis::X);
		const FVector Right = Axes.GetScaledAxis(EAxis::Y);
		const FVector Up = Axes.GetScaledAxis(EAxis::Z);
		FLinearColor Fill = AcUiTheme::GetShared()->Get(TEXT("color.positive"), AcUiPresentation::IsHighContrast());
		Fill.A *= InWidgetStyle.GetColorAndOpacityTint().A;
		const FColor Packed = Fill.ToFColor(true);
		const FSlateRenderTransform& Transform = AllottedGeometry.GetAccumulatedRenderTransform();
		TArray<FSlateVertex> Vertices;
		TArray<SlateIndex> Indices;
		TArray<TArray<FVector2f>> Outlines;
		for (const FVector& Mark : Domain->GetWorldMarks())
		{
			// Only what is in front of the camera; a mark behind it would project mirrored.
			if (FVector::DotProduct(Mark - View.Location, Forward) <= 10.0)
			{
				continue;
			}
			FVector2D Center = FVector2D::ZeroVector;
			FVector2D Side = FVector2D::ZeroVector;
			FVector2D Top = FVector2D::ZeroVector;
			if (!Controller->ProjectWorldLocationToScreen(Mark, Center) ||
				!Controller->ProjectWorldLocationToScreen(Mark + Right * (AcFindTarget::WorldMarkWidthCm * 0.5), Side) ||
				!Controller->ProjectWorldLocationToScreen(Mark + Up * (AcFindTarget::WorldMarkHeightCm * 0.5), Top))
			{
				continue;
			}
			const FVector2f Middle = UE::Slate::CastToVector2f(Center) * PixelToLocal;
			const float Scale = FMath::Max(1.0f, GAcWorldMarkMinHalfWidth /
				FMath::Max(KINDA_SMALL_NUMBER, static_cast<float>(FVector2D::Distance(Center, Side)) * PixelToLocal));
			const float HalfWidth = static_cast<float>(FVector2D::Distance(Center, Side)) * PixelToLocal * Scale;
			const float HalfHeight = static_cast<float>(FVector2D::Distance(Center, Top)) * PixelToLocal * Scale;
			if (Middle.X + HalfWidth < 0.0f || Middle.X - HalfWidth > LocalSize.X || Middle.Y + HalfHeight < 0.0f ||
				Middle.Y - HalfHeight > LocalSize.Y)
			{
				continue;
			}
			const FVector2f Points[4] = {Middle + FVector2f(0.0f, -HalfHeight), Middle + FVector2f(HalfWidth, 0.0f),
				Middle + FVector2f(0.0f, HalfHeight), Middle + FVector2f(-HalfWidth, 0.0f)};
			const SlateIndex First = static_cast<SlateIndex>(Vertices.Num());
			for (const FVector2f& Point : Points)
			{
				Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Transform, Point, FVector2f::ZeroVector,
					Packed));
			}
			Indices.Append({First, static_cast<SlateIndex>(First + 1), static_cast<SlateIndex>(First + 2), First,
				static_cast<SlateIndex>(First + 2), static_cast<SlateIndex>(First + 3)});
			Outlines.Add({Points[0], Points[1], Points[2], Points[3], Points[0]});
		}
		if (Vertices.IsEmpty())
		{
			return LayerId;
		}
		const FSlateResourceHandle Handle =
			FSlateApplication::Get().GetRenderer()->GetResourceHandle(*FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")));
		FSlateDrawElement::MakeCustomVerts(OutDrawElements, LayerId, Handle, Vertices, Indices, nullptr, 0, 0);
		// A thin dark rim keeps the diamond readable on grass and sky.
		const FLinearColor Rim(0.0f, 0.0f, 0.0f, 0.55f * Fill.A);
		for (TArray<FVector2f>& Outline : Outlines)
		{
			FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, AllottedGeometry.ToPaintGeometry(),
				MoveTemp(Outline), ESlateDrawEffect::None, Rim, true, 1.0f);
		}
		return LayerId + 1;
	}

private:
	TWeakObjectPtr<const UAcFindTargetDomain> Owner;
	TWeakObjectPtr<UWorld> World;
};

//~ The alert sound

bool UAcFindTargetDomain::PlayAlertSound()
{
	++AlertSounds;
	// A chosen sound whose copy can no longer be read plays nothing (find_target.md "Edge cases").
	if (!Options.SoundName.IsEmpty() && !AlertWave)
	{
		return false;
	}
	UAcAudioDomain* Audio = Subsystem ? Subsystem->GetDomain<UAcAudioDomain>() : nullptr;
	return Audio && Audio->PlayInterfaceAlert(AlertWave,
		static_cast<float>(AcFindTarget::ClampAlertVolume(Options.AlertVolume)) / AcFindTarget::MaxAlertVolume);
}

bool UAcFindTargetDomain::TestSound()
{
	return PlayAlertSound();
}

bool UAcFindTargetDomain::ChooseSound()
{
	if (bChoosingSound)
	{
		return false;
	}
	const TWeakObjectPtr<UAcFindTargetDomain> Weak(this);
	const int32 Request = ++SoundRequest;
	if (!AcFindTargetSound::ChooseWaveFile([Weak, Request](const FString& Chosen)
	{
		if (UAcFindTargetDomain* Domain = Weak.Get())
		{
			Domain->FinishChoosingSound(Request, Chosen);
		}
	}))
	{
		SoundMessage = LOCTEXT("NoFileDialog", "Choosing a sound isn't available on this computer.");
		Changed();
		return false;
	}
	bChoosingSound = true;
	SoundMessage = FText::GetEmpty();
	Changed();
	return true;
}

void UAcFindTargetDomain::FinishChoosingSound(const int32 Request, const FString& Path)
{
	// Chosen for another character, or before the session ended: that sound is not this list's.
	if (Request != SoundRequest)
	{
		return;
	}
	bChoosingSound = false;
	Changed();
	// A cancel changes nothing.
	if (!Path.IsEmpty())
	{
		UseSoundFile(Path);
	}
}

FString UAcFindTargetDomain::GetSoundCopyPath() const
{
	return StorePath.IsEmpty() ? FString() : FPaths::ChangeExtension(StorePath, TEXT("wav"));
}

bool UAcFindTargetDomain::UseSoundFile(const FString& Path)
{
	FAcRuntimeSoundData Data;
	TArray<uint8> Bytes;
	const AcFindTargetSound::EWaveResult Result = AcFindTargetSound::ReadWaveFile(Path, Data, Bytes);
	if (Result != AcFindTargetSound::EWaveResult::Usable)
	{
		SoundMessage = AcFindTargetSound::DescribeRefusal(Result);
		Changed();
		return false;
	}
	SoundMessage = FText::GetEmpty();
	// The client keeps its own copy, so the original may move or go.
	const FString CopyPath = GetSoundCopyPath();
	if (!CopyPath.IsEmpty() && !IsWriteBlocked() &&
		AcUtil::AcWriteFileAtomically(CopyPath, Bytes) != AcUtil::EAcAtomicWriteResult::Written)
	{
		UE_LOG(LogAcUi, Warning, TEXT("Find Target: the sound's copy %s could not be written"), *CopyPath);
		SoundMessage = LOCTEXT("SoundNotKept", "The sound plays this session, but it couldn't be kept for next time.");
	}
	UAcRuntimeSoundWave* Wave = NewObject<UAcRuntimeSoundWave>(this);
	Wave->InitializeFromRuntimeData(Data, EAcRuntimeSoundPlayback::OneShot);
	AlertWave = Wave;
	Options.SoundName = FPaths::GetCleanFilename(Path).Left(AcFindTarget::MaxSoundNameLength);
	Save();
	Changed();
	return true;
}

void UAcFindTargetDomain::UseDefaultSound()
{
	SoundMessage = FText::GetEmpty();
	if (Options.SoundName.IsEmpty() && !AlertWave)
	{
		Changed();
		return;
	}
	Options.SoundName.Reset();
	AlertWave = nullptr;
	const FString CopyPath = GetSoundCopyPath();
	if (!CopyPath.IsEmpty() && !IsWriteBlocked() && FPaths::FileExists(CopyPath))
	{
		IFileManager::Get().Delete(*CopyPath, false, false, true);
	}
	Save();
	Changed();
}

void UAcFindTargetDomain::LoadSoundCopy()
{
	AlertWave = nullptr;
	const FString CopyPath = GetSoundCopyPath();
	if (Options.SoundName.IsEmpty() || CopyPath.IsEmpty())
	{
		return;
	}
	FAcRuntimeSoundData Data;
	TArray<uint8> Bytes;
	if (AcFindTargetSound::ReadWaveFile(CopyPath, Data, Bytes) != AcFindTargetSound::EWaveResult::Usable)
	{
		UE_LOG(LogAcUi, Warning, TEXT("Find Target: the sound %s can no longer be read; the alert plays nothing"),
			*CopyPath);
		return;
	}
	UAcRuntimeSoundWave* Wave = NewObject<UAcRuntimeSoundWave>(this);
	Wave->InitializeFromRuntimeData(Data, EAcRuntimeSoundPlayback::OneShot);
	AlertWave = Wave;
}

//~ The world marks

void UAcFindTargetDomain::UpdateWorldMarks(const double Now, const bool bShown)
{
	if (!bShown)
	{
		WorldMarks.Reset();
		HideWorldMarks();
		return;
	}
	if (Now >= NextWorldMarksSeconds)
	{
		NextWorldMarksSeconds = Now + AcFindTarget::WorldMarkIntervalSeconds;
		WorldMarks.Reset();
		const UAcObjectMirror* Mirror = Subsystem ? Subsystem->GetDomain<UAcObjectMirror>() : nullptr;
		for (const AcFindTarget::FTarget& Target : Watch.GetTargets())
		{
			if (WorldMarks.Num() >= AcFindTarget::MaxCompassMarks)
			{
				break;
			}
			// A target the world does not draw has nowhere to hang a mark.
			const AActor* Actor = Mirror ? Mirror->FindMirroredActor(static_cast<uint32>(Target.ObjectIid)) : nullptr;
			if (!Actor)
			{
				continue;
			}
			FBox Bounds(ForceInit);
			Actor->ForEachComponent<UMeshComponent>(true, [&Bounds](const UMeshComponent* Mesh)
			{
				if (Mesh->IsRegistered() && Mesh->IsVisible())
				{
					Bounds += Mesh->Bounds.GetBox();
				}
			});
			WorldMarks.Add(AcFindTarget::PlaceWorldMark(Bounds.IsValid != 0, Bounds.Min, Bounds.Max,
				Actor->GetActorLocation()));
		}
	}
	// Hidden by the clean feed (the HUD hidden for a capture) and in Original View, which draws the client's own
	// world; the watch and its lines go on.
	const UAcLegacyViewDomain* View = Subsystem ? Subsystem->GetDomain<UAcLegacyViewDomain>() : nullptr;
	const UAcCinematicCameraDomain* Cinematic = Subsystem ? Subsystem->GetDomain<UAcCinematicCameraDomain>() : nullptr;
	if (WorldMarks.IsEmpty() || (View && View->GetHudPresentationMode() == EAcLegacyViewMode::Original) ||
		(Cinematic && Cinematic->IsCleanFeedActive()))
	{
		HideWorldMarks();
		return;
	}
	UWorld* World = Subsystem ? Subsystem->GetWorld() : nullptr;
	UGameViewportClient* Viewport = World ? World->GetGameViewport() : nullptr;
	if (MarksOverlay.IsValid() && MarksViewport.IsValid() && MarksViewport.Get() == Viewport)
	{
		return;
	}
	HideWorldMarks();
	if (!Viewport)
	{
		return;
	}
	MarksOverlay = SNew(SAcFindTargetMarks).Owner(this).World(World);
	Viewport->AddViewportWidgetContent(MarksOverlay.ToSharedRef(), AcUiZBands::SelectionIndicator);
	MarksViewport = Viewport;
}

void UAcFindTargetDomain::HideWorldMarks()
{
	if (MarksOverlay.IsValid())
	{
		if (UGameViewportClient* Viewport = MarksViewport.Get())
		{
			Viewport->RemoveViewportWidgetContent(MarksOverlay.ToSharedRef());
		}
	}
	MarksOverlay.Reset();
	MarksViewport.Reset();
}

#undef LOCTEXT_NAMESPACE
