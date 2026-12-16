"""VWorlds agent bridge: presence-shaped tools over the existing COM layer.

The session and tool semantics mirror OpenVChat's openvchat_mcp
(presence.py / tools.py): connect, look, say, whisper, walk, go_to,
portal, wait and leave, here named vworlds_*. The transport is not IRC:
an external 32-bit driver drives VWSYSTEM.Client.1 through IVWClient /
IWorld / IThing exactly the way scripts/create_world.vbs and
scripts/test_persistence.vbs already do. No engine code changes.

Backends:
- combackend.ComBackend: the real thing. Needs 32-bit Python, pywin32
  and a registered VWorlds build (install.bat as Administrator).
- fakeworld.FakeBackend: an in-memory world with the same verbs, for
  tests and MCP dry-runs on any machine. --fake / VWORLDS_AGENT_FAKE=1.
"""

__version__ = "0.1.0"
