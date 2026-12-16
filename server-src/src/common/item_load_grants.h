#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace item_load_grants
{
	// Only the versioned DG load variants append [count x uint32_t]
	// after the original packed rows. The trailer may be unaligned.
	inline uint32_t Read(const char* trailer, size_t index)
	{
		uint32_t value = 0;
		if (trailer)
			std::memcpy(&value, trailer + index * sizeof(value), sizeof(value));
		return value;
	}

	inline bool Fits(size_t bytes, size_t prefix, size_t count, size_t rowSize, bool grants)
	{
		const size_t stride = rowSize + (grants ? sizeof(uint32_t) : 0);
		return bytes >= prefix && stride >= rowSize && stride &&
			count <= (bytes - prefix) / stride && bytes - prefix == count * stride;
	}
}
