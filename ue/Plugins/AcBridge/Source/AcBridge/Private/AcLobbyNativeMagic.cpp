#include "AcLobbyNativeMagic.h"

#include "AcLobbyDomain.h"
#include "AcNativeSession.h"

namespace AcLobbyNativeMagic
{
	bool CopySpellbook(const UAcLobbyDomain& Lobby, uint32& InOutRevision, FAcNativeSpellbook& Out)
	{
		const FAcNativeSession* Session = Lobby.FindNativeInWorldSession();
		return Session && Session->CopySpellbook(InOutRevision, Out);
	}

	bool FindSpellDefinition(const UAcLobbyDomain& Lobby, uint32 SpellId, AcCore::FSpellBase& Out)
	{
		const FAcNativeSession* Session = Lobby.FindNativeInWorldSession();
		return Session && Session->FindSpellDefinition(SpellId, Out);
	}

	bool CopyComponents(const UAcLobbyDomain& Lobby, TArray<FAcNativeComponentDefinition>& Out)
	{
		const FAcNativeSession* Session = Lobby.FindNativeInWorldSession();
		return Session && Session->CopyComponents(Out);
	}
}
