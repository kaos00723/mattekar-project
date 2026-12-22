#pragma once

#include "CoreMinimal.h"

// Stateless atomic file publication shared by the account-scoped stores (journal, map markers,
// user POIs): free functions only. Callers bound and validate their bytes first.
namespace AcUtil
{
	// Which step failed, so each store can keep its own diagnostic wording.
	enum class EAcAtomicWriteResult : uint8
	{
		Written,
		DirectoryFailed, // the parent directory tree could not be created
		WriteFailed,     // the temporary could not be opened, written or flushed to disk
		PublishFailed,   // the flushed temporary could not replace Path
	};

	// Writes Bytes to a unique temporary beside Path (AcUniqueTemporaryPath), flushes it to disk, then
	// replaces Path in one rename (MoveFileExW REPLACE_EXISTING | WRITE_THROUGH on Windows), retrying a
	// moment while antivirus holds Path. On any failure the temporary is removed and an existing Path is
	// left untouched.
	EAcAtomicWriteResult AcWriteFileAtomically(const FString& Path, TArrayView<const uint8> Bytes);

	// Path + ".<pid>.<guid>.tmp": a temporary no other process or earlier run can hold.
	FString AcUniqueTemporaryPath(const FString& Destination);

	// Reads Path whole into OutBytes, retrying a moment while another process (antivirus, backup) holds it.
	// False when Path is missing, larger than MaximumBytes, or still unreadable: a caller that finds the file
	// exists after a false must treat its contents as unknown, never as empty, and must not save over it.
	bool AcReadFileWithRetry(const FString& Path, TArray<uint8>& OutBytes, int64 MaximumBytes);
}
