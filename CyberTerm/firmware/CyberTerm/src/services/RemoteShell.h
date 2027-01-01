#pragma once
#include "RemoteSession.h"

namespace CT::RemoteShell {

// Execute a single line submitted by a remote SSH session under Origin::Remote.
// Enforces strict read-only command allowlist, argument validation, no redirects,
// sanitized status output, and RemoteShare isolation.
void execute(RemoteTerm::SessionContext &ctx, const char *line, void *user = nullptr);

} // namespace CT::RemoteShell
