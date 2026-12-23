#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/UnrealString.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Templates/UniquePtr.h"

/**
 * Where an automation test writes its files. Not the engine's AutomationTransientDir: the engine deletes that whole folder
 * whenever any process of the checkout starts an automation run, under the tests of a run already going (#9339).
 *
 * Header-only, so a module's tests need its include path and no link dependency; each module gets a folder of its own.
 */
namespace AcTestScratch
{
	/** One run's folder, Base/<id>, beside Base/<id>.lock. The run holds the lock file open for writing, which Windows
	 *  grants to one handle and drops when the process ends however it ends: a lock that opens is a dead run's. */
	class FRun final
	{
	public:
		/** Clears the dead runs' folders under Base, then claims a new one. */
		explicit FRun(const FString& Base)
		{
			IPlatformFile& Platform = FPlatformFileManager::Get().GetPlatformFile();
			Platform.CreateDirectoryTree(*Base);
			TArray<FString> Locks;
			IFileManager::Get().FindFiles(Locks, *FPaths::Combine(Base, TEXT("*.lock")), true, false);
			for (const FString& Name : Locks)
			{
				FRun Dead;
				Dead.Directory = FPaths::Combine(Base, FPaths::GetBaseFilename(Name));
				Dead.Lock.Reset(Platform.OpenWrite(*Dead.LockPath(), /*bAppend*/ true));
				Dead.Remove();
			}
			// The id is short because some tests hand these paths to APIs that stop at MAX_PATH.
			for (int32 Attempt = 0; !Lock && Attempt < 8; ++Attempt)
			{
				Directory = FPaths::Combine(Base, FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8));
				Lock.Reset(Platform.OpenWrite(*LockPath()));
			}
			Platform.CreateDirectoryTree(*Directory);
		}

		const FString& GetDirectory() const { return Directory; }

		/** Deletes the folder, then its lock; does nothing without the lock. A folder that will not go keeps its lock file,
		 *  so a later run tries again. */
		void Remove()
		{
			if (!Lock) { return; }
			IFileManager::Get().DeleteDirectory(*Directory, false, true);
			Lock.Reset();
			if (!IFileManager::Get().DirectoryExists(*Directory))
			{
				IFileManager::Get().Delete(*LockPath(), false, true, true);
			}
		}

	private:
		FRun() = default;

		FString LockPath() const { return Directory + TEXT(".lock"); }

		FString Directory;
		TUniquePtr<IFileHandle> Lock;
	};

	/** This process's own scratch folder, deleted when it exits. */
	inline const FString& Dir()
	{
		static FRun Run(FPaths::Combine(FPaths::AutomationDir(), TEXT("Scratch")));
		static const FDelegateHandle Exit = FCoreDelegates::OnExit.AddLambda([]() { Run.Remove(); });
		// A headless run ends in a forced exit, which never reaches OnExit.
		static const FDelegateHandle Terminate =
			FCoreDelegates::GetApplicationWillTerminateDelegate().AddLambda([]() { Run.Remove(); });
		return Run.GetDirectory();
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
