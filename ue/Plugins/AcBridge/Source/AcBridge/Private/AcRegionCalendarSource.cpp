#include "AcRegionCalendarSource.h"

#include "AcBridgeLog.h"
#include "AcCore/AcDatContainer.h"
#include "AcCore/AcDatRegionCalendar.h"
#include "AcFrameContext.h"
#include "AcOriginalViewUiLayout.h"
#include "ac_bridge_protocol.h"
#include "Misc/Paths.h"
#include "Templates/SharedPointer.h"
#include <filesystem>

static TSharedPtr<const AcCore::FRegionCalendar> GRegionCalendar;
static bool GbRegionCalendarReadAttempted = false;

const AcCore::FRegionCalendar* AcRegionCalendarSource::Find()
{
	TSharedPtr<const AcCore::FRegionCalendar>& Calendar = GRegionCalendar;
	bool& bReadAttempted = GbRegionCalendarReadAttempted;
	if (!bReadAttempted)
	{
		bReadAttempted = true;
		const FString Directory = FindOriginalViewDatDirectory(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()));
		AcCore::FDatContainer Portal;
		const TSharedRef<AcCore::FRegionCalendar> Read = MakeShared<AcCore::FRegionCalendar>();
		if (!Directory.IsEmpty() && Portal.Open(std::filesystem::path(*Directory) / "client_portal.dat") &&
			AcCore::ReadDatRegionCalendar(Portal, *Read))
		{
			Calendar = Read;
		}
		else
		{
			UE_LOG(LogAcBridge, Warning, TEXT("No region calendar in the portal DAT in '%s'; no Dereth date."),
				*Directory);
		}
	}
	return Calendar.Get();
}

TOptional<double> AcRegionCalendarSource::ReadGameTime(const FAcFrameContextV2& Ctx)
{
	// The bridge publishes the client's Timer::cur_time, the clock its GameTime runs on (synchronized to the server's);
	// the native session publishes its own synchronized clock.
	const AcLighting* Lighting = Ctx.Frame ? &Ctx.Frame->header.lighting : nullptr;
	if (!Lighting || (Lighting->flags & AC_LIGHTING_STATE_VALID) == 0u || !FMath::IsFinite(Lighting->game_time))
	{
		return {};
	}
	return Lighting->game_time;
}

#if WITH_DEV_AUTOMATION_TESTS
void FAcRegionCalendarSourceTestAccess::Set(const TSharedPtr<const AcCore::FRegionCalendar>& Calendar)
{
	GRegionCalendar = Calendar;
	GbRegionCalendarReadAttempted = true;
}

void FAcRegionCalendarSourceTestAccess::Reset()
{
	GRegionCalendar.Reset();
	GbRegionCalendarReadAttempted = false;
}
#endif
