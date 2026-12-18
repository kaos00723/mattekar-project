#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "HAL/CriticalSection.h"
#include "Misc/DateTime.h"

/**
 * The player's recent operations and what came of them (raises, trains, casts, uses, container opens and closes,
 * stance changes, and the server's WeenieError and UseDone codes), newest last, for a /bug report to attach
 * (operation-history.txt). The game log's tail is too short and too busy to hold them: a raise paused minutes before
 * a report had scrolled out of it (#8679). Bounded by count, not age, so a state stuck long before the report still
 * shows what led to it. Entries name only ids, codes and the game's own fixed words, never a name or a chat line;
 * a game-thread stall (#8694) adds the top of the game thread's stack as code module file names, offsets and function
 * symbols, never a path.
 */
class ACCLIENTNATIVE_API FAcOperationHistory final
{
public:
	static constexpr int32 DefaultCapacity = 200;

	explicit FAcOperationHistory(int32 InCapacity = DefaultCapacity);

	/** Adds Text stamped with When; past the capacity the oldest entry goes. Safe from any thread. */
	void Record(const FString& Text, const FDateTime& When);
	/** The entries, oldest first, each as "<UTC time> <text>". */
	TArray<FString> ReadLines() const;

	/** The process's history: what the native session and the character sheet record, and a report reads. */
	static FAcOperationHistory& Get();
	/** Records Text in the process's history now and writes it to the log (LogAcOperations). */
	static void Add(const FString& Text);

private:
	struct FEntry
	{
		FDateTime When{0};
		FString Text;
	};

	mutable FCriticalSection Mutex;
	int32 Capacity = DefaultCapacity;
	/** A ring once full: Next is the slot the next entry takes, which is the oldest. */
	TArray<FEntry> Entries;
	int32 Next = 0;
};
