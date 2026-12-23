// The live console channel of tools/native_soak.py: a packaged game has no MCP server, and the soak decides its next
// step from what the last one answered. Runs the lines of <Saved>/Soak/in.txt and answers in out.txt. Not in Shipping,
// and idle without -MattekarSoak.
#if !UE_BUILD_SHIPPING
#include "DynamicRHI.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/StringOutputDevice.h"
#include "RenderTimer.h"
#include "UObject/UObjectArray.h"
#include "UObject/UObjectIterator.h"

namespace
{
struct FSoakFrame
{
	float Frame = 0.0f;
	float Game = 0.0f;
	float Render = 0.0f;
	float Gpu = 0.0f;
};
}

static TArray<FSoakFrame> SoakFrames;
static double SoakLastFrame = 0.0;
static double SoakLastPoll = 0.0;

static float SoakPercentile(float FSoakFrame::* Member, float Fraction)
{
	TArray<float> Values;
	Values.Reserve(SoakFrames.Num());
	for (const FSoakFrame& Frame : SoakFrames)
	{
		Values.Add(Frame.*Member);
	}
	Values.Sort();
	return Values.IsEmpty() ? 0.0f : Values[FMath::Clamp(FMath::FloorToInt32(Fraction * Values.Num()), 0, Values.Num() - 1)];
}

/** Frame times in ms since the last call, and the live UObject count, as JSON. */
static FString TakeSoakStats()
{
	int32 Over100 = 0;
	for (const FSoakFrame& Frame : SoakFrames)
	{
		Over100 += Frame.Frame > 100.0f ? 1 : 0;
	}
	const FString Result = FString::Printf(TEXT("{\"frames\":%d,\"frame50\":%.2f,\"frame99\":%.2f,\"frame_max\":%.1f,\"game50\":%.2f,\"game99\":%.2f,\"render50\":%.2f,\"gpu50\":%.2f,\"over100\":%d,\"uobjects\":%d}\n"),
		SoakFrames.Num(), SoakPercentile(&FSoakFrame::Frame, 0.5f), SoakPercentile(&FSoakFrame::Frame, 0.99f),
		SoakPercentile(&FSoakFrame::Frame, 1.0f), SoakPercentile(&FSoakFrame::Game, 0.5f), SoakPercentile(&FSoakFrame::Game, 0.99f),
		SoakPercentile(&FSoakFrame::Render, 0.5f), SoakPercentile(&FSoakFrame::Gpu, 0.5f), Over100,
		GUObjectArray.GetObjectArrayNumMinusAvailable());
	SoakFrames.Reset();
	return Result;
}

/** Live UObjects by class, most first. */
static FString SoakClasses()
{
	TMap<FName, int32> Counts;
	for (TObjectIterator<UObject> It; It; ++It)
	{
		Counts.FindOrAdd(It->GetClass()->GetFName())++;
	}
	Counts.ValueSort([](int32 Left, int32 Right) { return Left > Right; });
	FString Result;
	for (const TPair<FName, int32>& Count : Counts)
	{
		Result += FString::Printf(TEXT("%s %d\n"), *Count.Key.ToString(), Count.Value);
	}
	return Result;
}

static UWorld* FindSoakWorld()
{
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (Context.WorldType == EWorldType::Game)
		{
			return Context.World();
		}
	}
	return nullptr;
}

static void PumpSoak()
{
	const double Now = FPlatformTime::Seconds();
	if (SoakLastFrame > 0.0 && SoakFrames.Num() < 200000)
	{
		FSoakFrame& Frame = SoakFrames.AddDefaulted_GetRef();
		Frame.Frame = static_cast<float>((Now - SoakLastFrame) * 1000.0);
		Frame.Game = FPlatformTime::ToMilliseconds(GGameThreadTime);
		Frame.Render = FPlatformTime::ToMilliseconds(GRenderThreadTime);
		Frame.Gpu = FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
	}
	SoakLastFrame = Now;
	constexpr double PollSeconds = 0.1;
	if (Now - SoakLastPoll < PollSeconds || !GEngine)
	{
		return;
	}
	SoakLastPoll = Now;
	const FString Folder = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Soak"));
	const FString Request = Folder / TEXT("in.txt");
	TArray<FString> Lines;
	if (!IFileManager::Get().FileExists(*Request) || !FFileHelper::LoadFileToStringArray(Lines, *Request) ||
		!IFileManager::Get().Delete(*Request))
	{
		return;
	}
	FString Answers;
	for (const FString& Line : Lines)
	{
		if (Line == TEXT("soak.stats"))
		{
			Answers += TakeSoakStats();
		}
		else if (Line == TEXT("soak.classes"))
		{
			Answers += SoakClasses();
		}
		else
		{
			FStringOutputDevice Output;
			Output.SetAutoEmitLineTerminator(true);
			GEngine->Exec(FindSoakWorld(), *Line, Output);
			Answers += Output;
		}
		Answers += TEXT("\x1e");
	}
	// Written beside and moved, so the reader never sees half an answer.
	const FString Partial = Folder / TEXT("out.tmp");
	FFileHelper::SaveStringToFile(Answers, *Partial, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	IFileManager::Get().Move(*(Folder / TEXT("out.txt")), *Partial, true);
}

static FDelayedAutoRegisterHelper RegisterSoakMailbox(EDelayedRegisterRunPhase::EndOfEngineInit, []()
{
	if (FParse::Param(FCommandLine::Get(), TEXT("MattekarSoak")))
	{
		FCoreDelegates::OnEndFrame.AddStatic(&PumpSoak);
	}
});
#endif
