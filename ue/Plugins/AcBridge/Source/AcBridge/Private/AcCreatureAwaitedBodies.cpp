#include "AcCreatureAwaitedBodies.h"

#include "AcObjectMirror.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"

void FAcCreatureAwaitedBodies::ShowAll(UAcObjectMirror* Mirror)
{
	LastTickSince.Reset();
	for (const TPair<uint32, FWait>& Entry : Waiting)
	{
		const FWait& Wait = Entry.Value;
		LastTickSince.Add(Entry.Key, Wait.SinceSeconds);
		if (USkeletalMeshComponent* Body = Wait.Body.Get())
		{
			Body->SetRenderInMainPass(Wait.bMainPass);
			Body->SetRenderInDepthPass(Wait.bDepthPass);
			Body->SetCastShadow(Wait.bShadow);
			Body->SetVisibleInRayTracing(Wait.bRayTracing);
		}
		if (Mirror)
		{
			for (const uint32 ItemId : Wait.HiddenItems)
			{
				Mirror->ShowMirroredActor(ItemId);
			}
		}
	}
	Waiting.Reset();
}

bool FAcCreatureAwaitedBodies::Wait(uint32 ObjectId, USkeletalMeshComponent& Body, bool bNew,
	TConstArrayView<uint32> HeldItems, UAcObjectMirror* Mirror, double NowSeconds)
{
	const double* Since = LastTickSince.Find(ObjectId);
	// A body another owner keeps out of the main pass is that owner's to show.
	if ((!Since && !bNew) || (Since && NowSeconds - *Since >= MaxWaitSeconds) || !Body.bRenderInMainPass)
	{
		return false;
	}
	FWait& Added = Waiting.Add(ObjectId);
	Added.Body = &Body;
	Added.SinceSeconds = Since ? *Since : NowSeconds;
	Added.bMainPass = Body.bRenderInMainPass;
	Added.bDepthPass = Body.bRenderInDepthPass;
	Added.bShadow = Body.CastShadow;
	Added.bRayTracing = Body.bVisibleInRayTracing;
	Body.SetRenderInMainPass(false);
	Body.SetRenderInDepthPass(false);
	Body.SetCastShadow(false);
	Body.SetVisibleInRayTracing(false);
	for (const uint32 ItemId : HeldItems)
	{
		// An actor something else hides stays that owner's to show.
		if (AActor* Item = Mirror ? Mirror->FindMirroredActor(ItemId) : nullptr; Item && !Item->IsHidden())
		{
			Item->SetActorHiddenInGame(true);
			Added.HiddenItems.Add(ItemId);
		}
	}
	return true;
}
