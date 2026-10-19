#pragma once

// Frame checks on the game -> db stream (A-50, RB-30). Pure decisions, tested as is by tools/db/test-gd-frame.cpp.
//
// db framed every game connection by the size in each 10-byte header only. After a db restart a game core put frame
// headers without their bodies (written while it was not connected) in front of its SETUP; db took SETUP and the frames
// after it as the body of the first header, wrote what that body held as quest rows, then waited for a 36882-byte frame
// built from the middle of later packets. Every frame is now checked as soon as its header is in: a known header, the size
// its senders use (the exact struct, a whole number of elements, or the SETUP layout), at most MAX_VARIABLE_BODY, and
// BOOT/SETUP before anything else on the connection. A frame that fails is not processed and the connection is closed;
// the game connects again with an empty buffer and sends SETUP first.

#include <cstdint>

namespace gd_frame
{
	enum EKind : uint8_t
	{
		KIND_EXACT,		// body is exactly uiSize bytes (0 for frames without body)
		KIND_MULTIPLE,	// body is a whole number (>= 1) of uiSize-byte elements
		KIND_SETUP,		// SETUP: uiSize fixed bytes, then uiElement bytes per login (checked again once the body is in)
		KIND_ANY,		// no size rule, capped only (no header of db/GDFrameRules.h uses it)
	};

	struct Rule
	{
		EKind eKind;
		uint32_t uiSize;
		uint32_t uiElement;
	};

	enum EVerdict : uint8_t
	{
		VERDICT_OK,
		VERDICT_UNKNOWN_HEADER,		// not a header db handles
		VERDICT_BEFORE_SETUP,		// only BOOT and SETUP may come before SETUP
		VERDICT_AFTER_SETUP,		// BOOT or SETUP again after SETUP
		VERDICT_SIZE,				// not the size the senders of this header use
		VERDICT_TOO_LARGE,			// more than MAX_VARIABLE_BODY
		VERDICT_SETUP_BODY,			// SETUP body does not match its own login count
	};

	// db reserves 2 MiB of input per peer (PeerBase.h MAX_INPUT_LEN); no game frame comes near it
	constexpr uint32_t MAX_VARIABLE_BODY = 2 * 1024 * 1024;

	// pRule: the header's rule, nullptr when db does not handle the header. bSetupDone: this connection's SETUP was
	// processed. bBoot/bSetup: the header is BOOT/SETUP.
	inline EVerdict CheckHeader(const Rule * pRule, bool bBoot, bool bSetup, bool bSetupDone, uint32_t uiLength)
	{
		if (!pRule)
			return VERDICT_UNKNOWN_HEADER;

		if (!bSetupDone && !bBoot && !bSetup)
			return VERDICT_BEFORE_SETUP;

		if (bSetupDone && (bBoot || bSetup))
			return VERDICT_AFTER_SETUP;

		switch (pRule->eKind)
		{
			case KIND_EXACT:
				return uiLength == pRule->uiSize ? VERDICT_OK : VERDICT_SIZE;

			case KIND_MULTIPLE:
				if (uiLength > MAX_VARIABLE_BODY)
					return VERDICT_TOO_LARGE;
				return (pRule->uiSize && uiLength >= pRule->uiSize && uiLength % pRule->uiSize == 0) ? VERDICT_OK : VERDICT_SIZE;

			case KIND_SETUP:
				if (uiLength > MAX_VARIABLE_BODY)
					return VERDICT_TOO_LARGE;
				return (pRule->uiElement && uiLength >= pRule->uiSize && (uiLength - pRule->uiSize) % pRule->uiElement == 0)
					? VERDICT_OK : VERDICT_SIZE;

			case KIND_ANY:
				return uiLength > MAX_VARIABLE_BODY ? VERDICT_TOO_LARGE : VERDICT_OK;
		}

		return VERDICT_SIZE;
	}

	// SETUP once its body is in: an auth server sends the fixed part only, a game core one login entry per login count
	inline EVerdict CheckSetupBody(const Rule & rule, uint32_t uiLength, bool bAuthServer, uint32_t uiLoginCount)
	{
		if (rule.eKind != KIND_SETUP || uiLength < rule.uiSize)
			return VERDICT_SETUP_BODY;

		if (bAuthServer)
			return uiLength == rule.uiSize ? VERDICT_OK : VERDICT_SETUP_BODY;

		const uint64_t ullExpected = static_cast<uint64_t>(rule.uiSize) + static_cast<uint64_t>(rule.uiElement) * uiLoginCount;
		return ullExpected == uiLength ? VERDICT_OK : VERDICT_SETUP_BODY;
	}

	inline const char * VerdictName(EVerdict eVerdict)
	{
		switch (eVerdict)
		{
			case VERDICT_OK: return "ok";
			case VERDICT_UNKNOWN_HEADER: return "unknown header";
			case VERDICT_BEFORE_SETUP: return "before SETUP";
			case VERDICT_AFTER_SETUP: return "BOOT/SETUP after SETUP";
			case VERDICT_SIZE: return "size";
			case VERDICT_TOO_LARGE: return "too large";
			case VERDICT_SETUP_BODY: return "SETUP body";
		}
		return "?";
	}
}
