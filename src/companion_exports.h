#pragma once
// Internal same-SDK C++ companion ABI. The public C host ABI is unchanged.
#if defined(DQB2_COMPANION_HOST)
#define DQB2_COMPANION_API __declspec(dllexport)
#elif defined(DQB2_COMPANION_PLUGIN)
#define DQB2_COMPANION_API __declspec(dllimport)
#else
#define DQB2_COMPANION_API
#endif
