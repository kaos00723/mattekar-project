#pragma once

#include "Containers/UnrealString.h"

/** The native session's side of FAcOperationHistory: which wire messages it keeps, and in what words. */
namespace AcNativeOperationText
{
	/** What one outbound message says, when it is a game action the history keeps; false for anything else. */
	bool DescribeGameAction(const uint8* Data, size_t Size, FString& OutText);
	/** What one inbound message says, when it is a game event the history keeps; false for anything else. */
	bool DescribeGameEvent(const uint8* Data, size_t Size, FString& OutText);
}
