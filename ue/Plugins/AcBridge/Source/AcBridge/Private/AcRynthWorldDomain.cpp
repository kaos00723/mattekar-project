#include "AcRynthWorldDomain.h"

#include "AcBridgeSubsystem.h"
#include "AcLobbyDomain.h"
#include "AcNativeSession.h"
#include "AcPresentationFrame.h"
#include "AcRynthWorldGeometry.h"
#include "Components/LineBatchComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "SceneManagement.h"
#include "SceneView.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogAcRynthWorld, Log, All);

static TAutoConsoleVariable<bool> CVarRynthShapes(
	TEXT("ac.Rynth.Shapes"),
	true,
	TEXT("Draw Rynth's shapes in the world (RynthLink's \"draw3d\": route lines and rings, RynthVision's overlay).\n")
	TEXT("Native backend with ac.Native.RynthLink."),
	ECVF_Default);

void UAcRynthWorldDomain::Initialize(UAcBridgeSubsystem& Owner)
{
	Lobby = Owner.GetDomain<UAcLobbyDomain>();
}

void UAcRynthWorldDomain::Deinitialize()
{
	ClearShapes();
	if (Batcher)
	{
		Batcher->UnregisterComponent();
		Batcher = nullptr;
	}
	Shapes.Reset();
	Lobby = nullptr;
}

void UAcRynthWorldDomain::OnBridgeLost()
{
	// Out of the world: nothing is drawn. The last set stays, as Rynth sends shapes only when they change.
	ClearShapes();
}

void UAcRynthWorldDomain::TickDomain(const FAcFrameContextV2& Context, float)
{
	FAcNativeSession* Session = Lobby && Context.bInWorld ? Lobby->FindNativeInWorldSession() : nullptr;
	if (!Session || !Context.World)
	{
		OnBridgeLost();
		return;
	}
	if (Lobby->GetNativeSessionEpoch() != SessionEpoch)
	{
		SessionEpoch = Lobby->GetNativeSessionEpoch();
		Revision = MAX_uint32;
	}
	bool bChanged = Session->TakeRynthShapes(Revision, Shapes);
	const bool bShow = CVarRynthShapes.GetValueOnGameThread() && Shapes && !Shapes->Shapes.empty();
	bChanged |= bShow != bDrawn || (bShow && Context.World->OriginLocation != DrawnOrigin)
		|| (Batcher && Batcher->GetWorld() != Context.World);
	if (bChanged)
	{
		if (bShow)
		{
			Redraw(*Context.World);
		}
		else
		{
			ClearShapes();
		}
	}
	// Only a connected Rynth gets the camera: with RynthLink off nothing is sampled.
	if (Session->IsRynthUiReady())
	{
		SendCamera(*Session, *Context.World);
	}
}

void UAcRynthWorldDomain::Redraw(UWorld& World)
{
	if (Batcher && Batcher->GetWorld() != &World)
	{
		Batcher->UnregisterComponent();
		Batcher = nullptr;
	}
	if (!Batcher)
	{
		Batcher = NewObject<ULineBatchComponent>(&World, NAME_None, RF_Transient);
		Batcher->bCalculateAccurateBounds = false;
		Batcher->RegisterComponentWithWorld(&World);
	}
	Batcher->Flush();
	const TArray<AcRynthWorld::FMesh> Meshes = AcRynthWorld::BuildMeshes(*Shapes, World.OriginLocation);
	for (const AcRynthWorld::FMesh& Mesh : Meshes)
	{
		// No lifetime: kept until the next set replaces it.
		Batcher->DrawMesh(Mesh.Vertices, Mesh.Indices, Mesh.Color, SDPG_World, 0.0f);
	}
	UE_LOG(LogAcRynthWorld, Verbose, TEXT("Rynth shapes: %d in landblock 0x%08X as %d meshes, first vertex %s."),
		static_cast<int32>(Shapes->Shapes.size()), Shapes->Landblock, Meshes.Num(),
		Meshes.Num() > 0 && Meshes[0].Vertices.Num() > 0 ? *Meshes[0].Vertices[0].ToString() : TEXT("none"));
	DrawnOrigin = World.OriginLocation;
	bDrawn = true;
}

void UAcRynthWorldDomain::ClearShapes()
{
	if (bDrawn && Batcher)
	{
		Batcher->Flush();
	}
	bDrawn = false;
}

void UAcRynthWorldDomain::SendCamera(FAcNativeSession& Session, UWorld& World)
{
	ULocalPlayer* Player = World.GetFirstLocalPlayerFromController();
	FViewport* Viewport = Player && Player->ViewportClient ? Player->ViewportClient->Viewport : nullptr;
	FSceneViewProjectionData Projection;
	if (!Viewport || !Player->GetProjectionData(Viewport, Projection))
	{
		return;
	}
	const FIntRect View = Projection.GetConstrainedViewRect();
	if (View.Width() <= 0 || View.Height() <= 0)
	{
		return;
	}
	Session.SetRynthCamera(AcRynthWorld::MakeCamera(Projection.ComputeViewProjectionMatrix(), Projection.ViewOrigin,
		World.OriginLocation, static_cast<float>(View.Width()), static_cast<float>(View.Height())));
}
