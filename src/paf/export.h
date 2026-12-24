#pragma once

#if defined(_WIN32)
#if defined(PAF_BUILD)
#define PAF_API __declspec(dllexport)
#else
#define PAF_API __declspec(dllimport)
#endif
#define PRX_EXPORT extern "C" __declspec(dllexport)
#else
#define PAF_API __attribute__((visibility("default")))
#define PRX_EXPORT extern "C" __attribute__((visibility("default")))
#endif
