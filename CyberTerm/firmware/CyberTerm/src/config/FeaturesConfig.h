#pragma once

// Build-time static feature configuration.
// Official builds resolve Features.h against Features.h.example into FeatureResolved.h
// via CyberTerm/tools/features.py (invoked automatically by rlcd.ps1).
#ifdef CT_USE_RESOLVED_FEATURES
#include "FeatureResolved.h"
#endif

// Fallback defaults when compiled directly (e.g., host tests or IDE without resolver).
#ifndef CT_FEATURE_PING
#define CT_FEATURE_PING 1
#endif

#ifndef CT_FEATURE_SCP
#define CT_FEATURE_SCP 0
#endif

#ifndef CT_FEATURE_SSHD
#define CT_FEATURE_SSHD 0
#endif

#ifndef CT_FEATURE_TUNNEL
#define CT_FEATURE_TUNNEL 0
#endif

#if (CT_FEATURE_PING != 0) && (CT_FEATURE_PING != 1)
#error "CT_FEATURE_PING must be 0 or 1"
#endif

#if (CT_FEATURE_SCP != 0) && (CT_FEATURE_SCP != 1)
#error "CT_FEATURE_SCP must be 0 or 1"
#endif

#if (CT_FEATURE_SSHD != 0) && (CT_FEATURE_SSHD != 1)
#error "CT_FEATURE_SSHD must be 0 or 1"
#endif

#if (CT_FEATURE_TUNNEL != 0) && (CT_FEATURE_TUNNEL != 1)
#error "CT_FEATURE_TUNNEL must be 0 or 1"
#endif

#if CT_FEATURE_TUNNEL && !CT_FEATURE_SSHD
#error "CT_FEATURE_TUNNEL requires CT_FEATURE_SSHD=1"
#endif
