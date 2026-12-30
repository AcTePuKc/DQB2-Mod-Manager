#pragma once
// MSVC may expand __FILE__ to the private checkout path even for relative includes.
// Retain the CRT failure handler, expression and line for JSON invariants.
#include <cassert>
#ifndef NDEBUG
#define DQB2_WIDEN_EXPR(s) L##s
#define JSON_ASSERT(x) ((x) ? (void)0 : _wassert(DQB2_WIDEN_EXPR(#x), L"json.hpp", __LINE__))
#else
#define JSON_ASSERT(x) ((void)0)
#endif
